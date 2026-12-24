"""One Nordic console session for LoRa trial capture or a single GM restart.
Copyright (c) 2026 Jonathan Yantis. MIT.
"""
import argparse
import fcntl
import json
import os
from pathlib import Path
import re
import sys
import time

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'firmware/ht1/tools'))
from control import connect
from console_capture import validate_config
from lora_utc import private_destination


def restart(query, *, clock=time.monotonic, sleep=time.sleep):
    def sample():
        p = query('lora-diag')
        if (p['result'] or p['fault'] or p['error'] or not p['transmitter']
                or not p['requested'] or p.get('schedule') not in (8, 9, 10)):
            raise ValueError('Expected a requested LR, MR or SR transmitter without faults')
        return p

    start = sample()
    begin = clock()
    if query('lora restart')['result']:
        raise RuntimeError('Restart refused')
    meta = None
    while clock() - begin < 75:
        sleep(.5)
        p = sample()
        if p['schedule'] != start['schedule'] or p['boot'] != start['boot']:
            raise RuntimeError('Profile or boot changed')
        if meta is None:
            if (p['stream'] > start['stream'] and p['serial'] > start['serial']
                    and p['sent'][1] > start['sent'][1]):
                meta = p
                elapsed = clock() - begin
        elif p['stream'] != meta['stream']:
            raise RuntimeError('Stream changed during restart')
        elif p['sent'][3] > meta['sent'][3] and p['train_active']:
            return dict(stream=p['stream'], schedule=p['schedule'],
                        observed_meta_s=round(elapsed, 3), observed_follow_s=round(clock()-begin, 3))
    raise TimeoutError('No confirmed new train in 75 s. Inspect the recorded gates and counters.')


def capture(query, seconds, *, fail_fast_sr=False, clock=time.monotonic, sleep=time.sleep):
    end = clock() + seconds
    cursor = 0
    watch = None
    if fail_fast_sr:
        from lora_gap import TransmitterWatch
        watch = TransmitterWatch()
    while clock() < end:
        p = query('lora-diag')
        if watch and not p['result']:
            incident = watch.observe(query, p)
            if incident:
                raise RuntimeError(json.dumps(incident))
        if p['result'] or p['fault'] or p['error'] or p.get('schedule') not in (8, 9, 10):
            raise ValueError('Invalid LR/MR/SR diagnostic state')
        if not p['transmitter']:
            while clock() < end:
                edge = query(f'shadow {cursor:08x}')
                if edge['result'] or not edge['enabled']:
                    raise ValueError('Receiver shadow witness must be enabled before capture')
                if not edge['found']:
                    break
                if edge['sequence'] <= cursor:
                    raise ValueError('Shadow cursor did not advance')
                cursor = edge['sequence']
        sleep(min(2, max(0, end-clock())))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--config', type=Path, required=True)
    parser.add_argument('--unit', required=True)
    parser.add_argument('--out', required=True, type=Path)
    parser.add_argument('--expected-boot')
    action = parser.add_mutually_exclusive_group(required=True)
    action.add_argument('--restart', action='store_true')
    action.add_argument('--capture', type=int, metavar='SECONDS')
    parser.add_argument('--fail-fast-sr', action='store_true',
                        help='Stop SR TX capture at first gap and record hardware counters')
    args = parser.parse_args()
    if args.fail_fast_sr and args.capture is None:
        parser.error('--fail-fast-sr requires --capture')
    if args.restart and not args.expected_boot:
        parser.error('--restart requires --expected-boot')
    if args.expected_boot and (not re.fullmatch('[0-9a-f]{16}', args.expected_boot)
                               or not int(args.expected_boot, 16)):
        parser.error('Expected a nonzero 16-digit boot ID')
    if args.capture is not None and not 1 <= args.capture <= 14400:
        parser.error('Use a capture length of 1 to 14400 seconds')
    devices = json.loads(args.config.read_text())['devices']
    validate_config(devices)
    unit = args.unit
    d = devices[unit]
    identity = d['silicon_id'], d['source'], d['commit']
    if d['usb_serial'] != f'{unit}-{identity[0].upper()}':
        parser.error('USB serial does not match the unit and factory')
    os.umask(0o077)
    out = private_destination(args.out)
    out.mkdir(mode=0o700, parents=True, exist_ok=False)
    with (out/'commands.jsonl').open('x') as log, Path(f'/tmp/ptob-lab-{unit}.lock').open('a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        with connect(identity, unit) as console:
            checked = time.monotonic()

            def record(**fields):
                print(json.dumps(dict(host_mono_ns=time.monotonic_ns(), **fields)), file=log, flush=True)

            def query(op):
                nonlocal checked
                if op == 'lora restart' or time.monotonic()-checked >= 5:
                    console.owner()
                    checked = time.monotonic()
                record(kind='query', op=op)
                p = console.query(op)
                record(kind='reply', op=op, payload=p)
                return p

            status = query('status')
            if args.expected_boot and args.expected_boot != status['boot']:
                raise ValueError('Unexpected boot')
            if args.restart:
                print(json.dumps(restart(query)))
            else:
                capture(query, args.capture, fail_fast_sr=args.fail_fast_sr)


if __name__ == '__main__':
    main()
