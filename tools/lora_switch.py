"""Switch an explicitly listed USB bench between LR, MR and SR in one boot.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import argparse
from contextlib import contextmanager, ExitStack
import fcntl
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import termios
import time
import zlib

ROOT = Path(__file__).resolve().parents[1]
sys.path[:0] = [str(ROOT/'firmware/ht1/tools'), str(ROOT/'firmware/w12/tools')]
from control import connect
sys.path.insert(0, str(ROOT/'firmware/t096/tools'))
from fixed500 import RX_DEFAULTS
from framed_console import fields, fresh_nonce, mutation_command, status_command

PROFILES = {'lr': (12, 8, 30, 180), 'mr': (9, 10, 15, 360), 'sr': (10, 8, 5, 180)}
NORDIC = ('t096', 'ht1')
LR62_IMAGES = {f'0.15.{n}' for n in (524, 525, 526, 528, 529, 530, 531, 532, 533, 534, 535, 536)}



def require(test, message):
    if not test:
        raise ValueError(message)


def wait_for(read, condition, seconds=45):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        state = read()
        if condition(state):
            return state
        time.sleep(.2)
    raise TimeoutError('Radio did not acknowledge the requested state')


class Nordic:
    def __init__(self, device, console):
        self.device, self.console = device, console
        self.tx = device['role'] == 'tx'
        self.delay = None
        status = self.query('status')
        self.version = status['version']
        require(status['platform_ready'] and not status['dirty'] and
                (self.version in LR62_IMAGES or self.version in ('0.15.478', '0.15.479', '0.15.480', '0.15.481', '0.15.482', '0.15.483', '0.15.484', '0.15.485', '0.15.486', '0.15.487', '0.15.488', '0.15.489', '0.15.490', '0.15.491', '0.15.492', '0.15.493', '0.15.495', '0.15.498', '0.15.499', '0.15.500', '0.15.501', '0.15.502', '0.15.504', '0.15.505', '0.15.506', '0.15.507', '0.15.508', '0.15.509')), 'Expected a supported clean Nordic image')

    def query(self, op):
        if op.startswith('lora '):
            self.console.owner()
        data = self.console.query(op)
        require(data['boot'] == self.device['boot'] and not data['result'], 'Boot changed or request refused')
        return data

    def read(self):
        p = self.query('lora-diag')
        require(p['transmitter'] == self.tx and not (p['fault'] or p['error']),
                'Unexpected Nordic role or radio fault')
        return p

    def prepare(self, name, raw):
        self.delay = None
        if name == 'lr':
            require(self.version in LR62_IMAGES, 'LR requires schedule 12 firmware')
        elif not self.tx:
            self.delay = 0 if raw else self.device.get('delay_ns', {}).get(name)
            if self.delay is None and (self.version in LR62_IMAGES or self.version in ('0.15.484', '0.15.485', '0.15.486', '0.15.487', '0.15.488', '0.15.489', '0.15.490', '0.15.491', '0.15.492', '0.15.493', '0.15.495', '0.15.498', '0.15.499', '0.15.500', '0.15.501', '0.15.502', '0.15.504', '0.15.505', '0.15.506', '0.15.507', '0.15.508', '0.15.509')):
                self.delay = RX_DEFAULTS[self.device['target']][name]
            require(type(self.delay) is int and int(not raw) <= self.delay <= 1000000000,
                    'Supply a receiver delay or explicitly select raw calibration')
        self.read()

    def stop(self):
        if self.tx:
            wait_for(self.read, lambda p: not p['pending'], 40)
        self.query('lora 00')
        wait_for(lambda: self.query('lora'), lambda p: p['closed'] and not p['active'])
        wait_for(self.read, lambda p: not p['requested'] and not p['active'])

    def select(self, name):
        schedule, sf, beat, meta = PROFILES[name]
        self.query('lora ' + name + (f' {self.delay:08x}' if self.delay else ''))
        wait_for(self.read, lambda p: not p['active'] and not p['requested'] and
                 (p['schedule'], p['precision_sf'], p['beat_us'], p['meta_us']) ==
                 (schedule, sf, beat*1000000, meta*1000000) and
                 (name != 'lr' or (p['coding_rate_denominator'] == 5 and p['event_delay_ns'] == 0)) and
                 (self.delay is None or p['event_delay_ns'] == self.delay))

    def start(self, name):
        prior = self.read()
        self.query('lora 01')
        p = wait_for(self.read, lambda r: r['requested'] and r['active'] and
                     (not self.tx or (r['stream'] > prior['stream'] and r['sent'][1] > prior['sent'][1]
                                      and r['sent'][3] > prior['sent'][3] and r['train_active'])), 90)
        require(p['schedule'] == PROFILES[name][0], 'Unexpected Nordic profile')
        return p


def parse_frame(raw, nonce):
    body, end = raw[raw.index(b'\nW12_V12_BEGIN '):].split(b'W12_V12_END ', 1)
    end = b'W12_V12_END ' + end.split(b'\n', 1)[0]
    e = fields(end.decode())
    require(int(e['crc32'], 16) == zlib.crc32(body) and
            int(e['end_crc32'], 16) == zlib.crc32(body + end.rsplit(b' end_crc32=', 1)[0]),
            'ESP response CRC mismatch')
    lines = body.decode().splitlines()
    b = fields(lines[1])
    require(b['nonce'] == nonce == e['nonce'] and b['ticket'] == e['ticket'] and
            int(b['request_us']) <= int(e['completed_us']) < int(b['deadline_us']) and
            e['body_driver_drained'] == '1' and int(e['rows']) == len(lines)-2,
            'Incomplete or unrelated ESP response')
    rows = {line.split()[0]: fields(line) for line in lines[2:]}
    require(len(rows) == len(lines)-2, 'Duplicate ESP response row')
    return dict(begin=b, rows=rows)


class Esp:
    tx = False

    def __init__(self, device, port):
        self.device, self.port = device, port

    def exchange(self, action=None):
        command = None
        if action:
            command = self.exchange()
        nonce = fresh_nonce()
        payload = (mutation_command(command, nonce, action) if action
                   else b'\n' + status_command(nonce))
        require(self.port.write(payload) == len(payload), 'Short USB write')
        raw = bytearray()
        end = time.monotonic() + 2
        while time.monotonic() < end and len(raw) < 65536:
            raw.extend(self.port.read(self.port.in_waiting or 1))
            if b'W12_V12_END ' in raw and b'\n' in raw.split(b'W12_V12_END ', 1)[1]:
                break
        else:
            raise TimeoutError('Incomplete ESP response')
        frame = parse_frame(bytes(raw), nonce)
        b = frame['begin']
        require(all(b[k] == self.device[k] for k in ('factory','source','session','build')),
                'Unexpected ESP identity, image or boot')
        if action:
            result = frame['rows']['W12_V12_COMMAND']
            require(result['nonce'] == nonce and result['accepted'] == '1' and
                    result['NVS'] == 'PRESERVED', 'ESP request refused')
        return frame

    def read(self):
        rows = self.exchange('lora diag')['rows']
        d = {k.split('_LORA_')[1]: v for k, v in rows.items() if '_LORA_' in k}
        h, p = d['HARDWARE'], d['POLICY']
        require(h['fault'] == '0' and p['RX_ONLY'] == '1' and d['COUNTERS']['TX'] == 'FORBIDDEN',
                'Unexpected ESP role or fault')
        return d

    def prepare(self, name, raw):
        frame = self.exchange()
        if name == 'lr':
            require(self.device['target'] in ('hv4', 'twatch'), 'LR62 receiver required')
        require(frame['rows']['W12_V12_CONSOLE']['capture_active'] == '0',
                'Finish the current capture before switching')
        self.read()

    def stop(self):
        self.exchange('lora off')
        def drained(d):
            h = d['HARDWARE']
            return (h['active'] == h['requested'] == '0' and
                    h['off_ack'] == h['SPI_retired'] == h['capture_released'] == '1')
        wait_for(self.read, drained)

    def select(self, name):
        self.exchange('lora ' + name)

    def start(self, name):
        self.exchange('lora on')
        d = wait_for(self.read, lambda x: x['HARDWARE']['active'] == '1' and
                     (int(x['POLICY']['schedule']), int(x['POLICY']['SF'])) == PROFILES[name][:2] and
                     (name != 'lr' or (x['POLICY']['BW_hz'], x['POLICY']['CR'],
                                       x['POLICY']['META_BW_hz']) == ('62500', '5', '500000')))
        return d


@contextmanager
def esp_port(device):
    import serial
    path = device['port']
    require(re.fullmatch(r'/dev/cu\.usb[\w.-]+', path), 'Expected an explicit macOS USB callout port')
    owners = subprocess.run(['lsof','-nPlX','-Fp',path,path.replace('/cu.', '/tty.')],
                            capture_output=True, timeout=5)
    require(owners.returncode == 1 and not owners.stdout and not owners.stderr, 'USB port busy or ambiguous')
    class Ordered(serial.Serial):
        # A CP210x bridge can pulse reset if DTR changes before RTS on open.
        def _reconfigure_port(self, *args, **kwargs):
            if not self.is_open:
                time.sleep(.25)
            return super()._reconfigure_port(*args, **kwargs)

        def _update_dtr_state(self):
            if not self.is_open:
                self._update_rts_state()
            return super()._update_dtr_state()

    port = Ordered(port=None, baudrate=115200, timeout=.025, write_timeout=1, exclusive=True)
    port.port = path
    port.dtr = port.rts = False
    try:
        port.open()
        fcntl.ioctl(port.fileno(), termios.TIOCEXCL)
        owners = subprocess.run(['lsof', '-nPlX', '-Fp', path, path.replace('/cu.', '/tty.')],
                                capture_output=True, timeout=5, text=True)
        # macOS emits descriptor lines and may return 1 for the unused tty alias.
        lines = owners.stdout.splitlines()
        require(owners.returncode in (0, 1) and not owners.stderr and
                all(re.fullmatch(r'[pf][0-9]+', line) for line in lines) and
                {line for line in lines if line.startswith('p')} == {f'p{os.getpid()}'},
                'USB ownership changed')
        yield port
    finally:
        port.close()


def switch(radios, profile, raw=False):
    require(profile in PROFILES and (not raw or profile != 'lr'), 'Invalid profile or calibration mode')
    tx = [r for r in radios if r.tx]
    rx = [r for r in radios if not r.tx]
    require(radios and len(tx) <= 1, 'Select at most one transmitter')
    for radio in radios:
        radio.prepare(profile, raw)
    for radio in tx + rx:
        radio.stop()
    for radio in rx + tx:
        radio.select(profile)
    results = [radio.start(profile) for radio in rx + tx]
    # Check every listener again after the transmitter has emitted its first pair.
    for radio in rx:
        radio.read()
    return results


def open_radio(stack, d):
    require(d['role'] in ('rx','tx') and re.fullmatch(r'[A-Za-z0-9_-]+', d['unit']), 'Invalid unit or role')
    lock = stack.enter_context(Path('/tmp', 'ptob-lab-'+d['unit']+'.lock').open('a'))
    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    if d['target'] in NORDIC:
        factory = d['factory']
        require(re.fullmatch('[0-9a-f]{16}', factory) and re.fullmatch('[0-9a-f]{16}', d['boot'])
                and re.fullmatch('[0-9a-f]{64}', d['source']) and re.fullmatch('[0-9a-f]{40}', d['commit']),
                'Expected a bound Nordic build and boot')
        label = ('HT1' if d['target'] == 'ht1' else 'TC-') + factory[-2:]
        return Nordic(d, stack.enter_context(connect((factory, d['source'], d['commit']), label)))
    require(d['target'] in ('hv4','w12','n30','twatch') and d['role'] == 'rx', 'Unsupported receiver')
    return Esp(d, stack.enter_context(esp_port(d)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('profile', choices=PROFILES)
    parser.add_argument('--config', type=Path, required=True)
    parser.add_argument('--raw', action='store_true', help='Nordic receivers only, uncorrected MR or SR calibration')
    args = parser.parse_args()
    with ExitStack() as stack:
        devices = json.loads(args.config.read_text())['devices']
        require(len({d['factory'] for d in devices}) == len(devices), 'Duplicate device')
        radios = [open_radio(stack, d) for d in devices]
        switch(radios, args.profile, args.raw)
        print(f'{len(radios)} radios switched to {args.profile.upper()} in the same boot')


if __name__ == '__main__':
    main()
