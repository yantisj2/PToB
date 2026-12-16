#!/usr/bin/env python3
"""GPS Ethernet PHC → internal UART → M-HAT. Jonathan Yantis, MIT.
Run only under the isolated reverse bench profile with the exact local binding.
No clock writes, network publisher, USB command or RF role control.
"""
import argparse
import fcntl
import json
import os
from pathlib import Path
import select
import signal
import socket
import struct
import subprocess
import termios
import threading
import time
import zlib
import clock_chain as clocks

ROOT = Path('/run/ptob-reverse')
NS = 1_000_000_000
mono = time.monotonic

# Order is shared with MH_FIELDS in firmware/mhat/src/ptp_shadow.c.
# Every report is self-contained, including boot, identity and authority.
MH7_FIELDS = """target device_id particle_id boot source version dfu_status mode
gm ble_tx error nonce seq accepted rejected count epoch ready tick utc_ns
edge_tick tai_ns peer rate_ppb residual_ns codec_ok codec_fail gs_seen gs_age_ms
root context test_joins gm7_rx ann_rx incumbent source_dwell blockers armed
serving continuous uart_skipped utc_traceable unit priority1 observed_boot
leader leader_boot hot hot_refusal last_exit renew_peak_us loop_peak_us""".split()


def decode_report(row):
    if not isinstance(row, dict):
        raise RuntimeError('Invalid UART record')
    if 'mh7' not in row:
        return row
    values = row['mh7']
    if len(row) != 1 or not isinstance(values, list) or len(values) != len(MH7_FIELDS):
        raise RuntimeError('Invalid MH7 field count')
    report = dict(zip(MH7_FIELDS, values))
    if report['version'] != '0.7.7-bridge' or report['mode'] != 'gm-trial':
        raise RuntimeError('Unexpected compact report')
    return report


def marker_period(report):
    # At 115200 baud the short acknowledgment leaves room for the next
    # GPIO edge and round trip within the existing 300 ms lifetime.
    if report['version'] == '0.7.7-bridge' and report['mode'] == 'gm-trial':
        return .140
    return .200


def snapshot(row):
    path = ROOT/'status.json'
    tmp = path.with_suffix('.private')
    tmp.write_text(json.dumps(row, allow_nan=False)+'\n')
    tmp.chmod(0o600)
    tmp.replace(path)


def passive(r):
    return (r.get('target') == 'mhat-b504e' and r.get('mode') == 'ptp-shadow'
            and all(r.get(k) is False for k in ('gm','ble_tx','armed','serving','utc_traceable'))
            and r.get('error') == r.get('codec_fail') == 0)


def passive_resync(r, previous_rejections, awaiting_echo):
    # A context transition can queue a status behind an in-flight challenge.
    # Stop sending on old nonces and drain through a full acquisition delay.
    return (passive(r) and r.get('ready') is False and
            (awaiting_echo or (previous_rejections is not None and
                               r['rejected'] != previous_rejections)))


def trial_report(r, cfg, window):
    """A future, separately commissioned USB trial may retain the wired feed.
    A Pi window cannot initiate a trial. It only accepts its telemetry.
    """
    continuous = r.get('continuous', False)
    return (window and type(continuous) is bool and window.get('continuous', False) is continuous
            and (not continuous or (cfg.get('version') in ('0.7.2-bridge','0.7.3-bridge','0.7.4-bridge','0.7.5-bridge','0.7.6-bridge','0.7.7-bridge') and r.get('source_dwell') is True))
            and all(window.get(k)==cfg[k] for k in ('boot','source','peer','pi_boot'))
            and 0 < window.get('until',0)-clocks.boottime() <= (15 if continuous else 660)
            and r.get('target')=='mhat-b504e' and r.get('mode')=='gm-trial'
            and r.get('ble_tx') is True and r.get('ready') is True
            and r.get('armed') is False and type(r.get('gm')) is bool
            and r.get('gm') is r.get('serving') and r.get('utc_traceable') is False
            and r.get('error') == r.get('codec_fail') == 0
            and r.get('epoch')==window.get('epoch') and r.get('context')==window.get('context'))


class History:
    """Keep transitions and counts even when the next report is healthy."""
    def __init__(self):
        self.events = []
        self.last = None
        self.denials = {}

    def update(self, row):
        if row['kind'] == 'withheld':
            reason = row['reason']
            self.denials[reason] = self.denials.get(reason, 0) + 1
            event = dict(reason=reason)
        else:
            rx = row['receiver']
            event = {k:rx[k] for k in ('epoch','ready','source_dwell','rejected','uart_skipped')}
        if event != self.last:
            self.last = event
            self.events.append(dict(at=round(row['elapsed'], 3), **event))
            self.events = self.events[-32:]
        return dict(row, transitions=self.events, denials=self.denials)


def qualify(q, peer):
    fields = dict(portState='SLAVE', grandmasterIdentity=peer,
                  parentPortIdentity=peer+'-1', stepsRemoved='1', delayMechanism='1',
                  ptpTimescale='1', currentUtcOffset='37', leap59='0', leap61='0',
                  logSyncInterval='-3', versionNumber='2')
    return (all(q.get(k) == v for k, v in fields.items())
            and abs(float(q['offsetFromMaster'])) < 20_000
            and 0 < float(q['meanPathDelay']) < 10_000)


def stamp(left, right, edge):
    a, b = left['realtime_ns'], right['realtime_ns']
    if not a < edge <= b or b-a > 160_000_000:
        raise ValueError('edge outside PHC observation')
    if not all(0 < p['bracket_ns'] <= 2000 for p in (left, right)):
        raise ValueError('PHC bracket')
    delta = right['offset_ns']-left['offset_ns']
    if abs(delta) > 10_000:
        raise ValueError('clock step or unstable cross-read')
    return edge+left['offset_ns']+delta*(edge-a)//(b-a)


def phase_adjustment(cfg):
    """Fixed commissioning adjustment of outgoing TAI labels only."""
    ns = cfg.get('gm_phase_ns', 0)
    if (type(ns) is not int or abs(ns) > 10000 or
            (ns and cfg.get('version') not in ('0.7.3-bridge','0.7.4-bridge','0.7.5-bridge','0.7.6-bridge','0.7.7-bridge'))):
        raise ValueError('Invalid GM phase adjustment')
    return ns


def message(kind, boot, nonce, seq, tick=0, tai=0, gm=0):
    b = struct.pack('<4sQQIQQQ', kind, int(boot, 16), int(nonce, 16), seq, tick, tai, gm)
    return b+struct.pack('<I', zlib.crc32(b))


class Upstream:
    def __init__(self, config):
        self.peer = config['peer']
        self.identity = bytes.fromhex(self.peer.replace('.', ''))+b'\x00\x01'
        self.mac = bytes.fromhex(config['gps_mac'].replace(':', ''))
        self.pmc = self.pair = None
        self.chrony = str(config['chrony_pid'])
        self.client = str(config['client_pid'])

    def management(self):
        while True:
            t = mono()
            try:
                report = subprocess.check_output(
                    ['pmc','-u','-i',str(ROOT/'observe'),'-b','0','-d','24','-s',str(ROOT/'ptp'),
                     'GET PORT_DATA_SET','GET PARENT_DATA_SET','GET CURRENT_DATA_SET',
                     'GET TIME_PROPERTIES_DATA_SET'], timeout=.6, text=True)
                q = {s.split()[0]:s.split()[1] for s in report.splitlines() if len(s.split()) == 2}
                self.pmc = (t, q) if qualify(q, self.peer) else None
            except (OSError, ValueError, KeyError, subprocess.SubprocessError):
                self.pmc = None
            time.sleep(.09)

    def packets(self):
        with socket.socket(socket.AF_PACKET, socket.SOCK_RAW, socket.htons(0x88f7)) as sock:
            sock.bind(('eth0', 0x88f7))
            sock.setsockopt(socket.SOL_SOCKET, 37, 4|64)
            pending = None
            while True:
                frame, control, _, address = sock.recvmsg(2048, 256)
                if address[2] == socket.PACKET_OUTGOING or len(frame) < 58 or frame[18] != 24:
                    continue
                kind = frame[14] & 15
                if kind not in (0, 8):
                    continue
                if (frame[6:12] != self.mac or frame[34:44] != self.identity or
                        frame[15] & 15 != 2 or not 44 <= int.from_bytes(frame[16:18], 'big') <= len(frame)-14):
                    self.pair = pending = None
                    continue
                seq = int.from_bytes(frame[44:46], 'big')
                correction = int.from_bytes(frame[22:30], 'big', signed=True)
                if kind == 0:
                    pending = None
                    for level, typ, data in control:
                        if level == socket.SOL_SOCKET and typ == 37 and len(data) >= 48 and frame[20] & 2:
                            sec, ns = struct.unpack_from('=qq', data, 32)
                            if sec > 0 and 0 <= ns < NS:
                                pending = (seq, sec*NS+ns, correction, mono())
                elif pending and seq == pending[0]:
                    ns = int.from_bytes(frame[54:58], 'big')
                    origin = int.from_bytes(frame[48:54], 'big')*NS+ns
                    delta = pending[1]-origin-((correction+pending[2])//65536)
                    if ns < NS and abs(delta) < 50_000 and 0 <= mono()-pending[3] < .1:
                        self.pair = (pending[3], dict(seq=seq,rx_ns=pending[1],delta_ns=delta))
                    else:
                        self.pair = None
                    pending = None

    def check(self, phc, pair):
        # Reject stopped processes and a restarted chronyd with a different view.
        if (Path('/proc', self.client, 'comm').read_text().strip() != 'ptp4l' or
                Path('/proc', self.chrony, 'comm').read_text().strip() != 'chronyd' or
                'refclock PPS' in Path('/proc', self.chrony, 'root/etc/chrony/chrony.conf').read_text()):
            raise RuntimeError('clock ownership changed')
        q = self.pmc
        if not q or not 0 <= mono()-q[0] < .65:
            raise ValueError('waiting for direct PTP client')
        if (not pair or not 0 <= mono()-pair[0] < .28 or
                not 0 <= phc-pair[1]['rx_ns'] < 280_000_000):
            raise ValueError('stale or missing hardware Sync pair')
        if Path('/sys/class/net/eth0/carrier').read_text().strip() != '1':
            raise ValueError('no carrier')
        return dict(pair=pair[1], pmc=q[1])


def read_edge(path):
    stamp, seq = path.read_text().strip().split('#')
    sec, ns = stamp.split('.')
    return int(seq), int(sec)*NS+int(ns.ljust(9, '0'))


def packets(fd):
    pending = b''
    while True:
        if not select.select([fd], [], [], 1.5)[0]:
            raise TimeoutError('missing M-HAT UART')
        pending += os.read(fd, 4096)
        if len(pending) > 8192:
            raise ValueError('UART overflow')
        while b'\n' in pending:
            line, pending = pending.split(b'\n', 1)
            try:
                yield decode_report(json.loads(line))
            except ValueError:
                continue


def run(cfg, seconds, pause):
    adjustment = phase_adjustment(cfg)
    os.umask(0o077)
    if clocks.phc_device() != '/dev/ptp0' or cfg['pi_boot'] != Path('/proc/sys/kernel/random/boot_id').read_text().strip():
        raise ValueError('PHC or Pi changed')
    pps = Path('/sys/class/pps') / Path('/dev/pps-ptob').resolve(strict=True).name
    if not (pps/'name').read_text().startswith('ptob-pps'):
        raise ValueError('GPIO source changed')
    fd = os.open(cfg['uart'], os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
    fcntl.flock(fd, fcntl.LOCK_EX | fcntl.LOCK_NB)
    fcntl.ioctl(fd, termios.TIOCEXCL)
    a = termios.tcgetattr(fd)
    a[0] = a[1] = a[3] = 0
    a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
    a[4] = a[5] = termios.B115200
    a[6][termios.VMIN] = a[6][termios.VTIME] = 0
    termios.tcsetattr(fd, termios.TCSAFLUSH, a)
    phc = os.open('/dev/ptp0', os.O_RDONLY)
    upstream = Upstream(cfg)
    for fn in (upstream.management, upstream.packets):
        threading.Thread(target=fn, daemon=True).start()
    begin = mono()
    start = request = None
    due = begin
    last = last_evidence = previous_rejections = raw_tai = None
    history = History()
    stop = threading.Event()
    signal.signal(signal.SIGTERM, lambda *_: stop.set())
    def emit(kind, **data):
        row = dict(kind=kind, gm_phase_ns=adjustment, elapsed=mono()-begin, bt=clocks.boottime(), **data)
        print(json.dumps(row, separators=(',', ':')), flush=True)
        if kind in ('status','withheld'):
            snapshot(history.update(row))
    def send(payload):
        if os.write(fd, payload) != len(payload):
            raise IOError('partial UART command')
    def check():
        # A Sync received after the cross-read can have a later timestamp.
        pair = upstream.pair
        cross = clocks.phc_extended(phc, 0)
        evidence = upstream.check(cross['realtime_ns']+cross['offset_ns'], pair)
        return cross, evidence
    for r in packets(fd):
        try:
            if 'edge' in r:
                if not request:
                    continue
                n, nonce, pre, left, first = request
                request = None
                if r['seq'] != n or r['nonce'] != nonce or not 0 < mono()-first < .115:
                    raise ValueError('late or mismatched echo')
                seq, edge = read_edge(pps/'assert')
                if seq != pre+1:
                    raise ValueError('kernel edge sequence')
                right, evidence = check()
                raw_tai = stamp(left, right, edge)
                tai = raw_tai + adjustment
                send(message(b'TAI1', cfg['boot'], nonce, n, r['edge'], tai,
                             int(cfg['peer'].replace('.', ''), 16)))
                last = (n, r['edge'], tai)
                last_evidence = evidence
                emit('label', seq=n, tick=r['edge'], tai_ns=tai, raw_tai_ns=raw_tai, gpio=seq, edge=edge,
                     left=left, right=right, **evidence)
                continue
            if any(r.get(k) != cfg[k] for k in ('device_id','particle_id','source','boot','version')):
                raise RuntimeError('wrong receiver identity, firmware or boot')
            if not passive(r):
                window = ROOT/'trial-window.json'
                if (not window.is_file() or window.is_symlink() or window.stat().st_uid != 0
                        or window.stat().st_mode & 0o077 or
                        not trial_report(r, cfg, json.loads(window.read_text()))):
                    raise RuntimeError('unapproved mode or receiver fault')
            reset = passive_resync(r, previous_rejections, request is not None)
            previous_rejections = r['rejected']
            if reset:
                last = last_evidence = None
                raise ValueError('passive marker resync')
            ack = last == (r['seq'], r['edge_tick'], r['tai_ns'])
            if r['ready'] and (not ack or r['peer'] != cfg['peer'].replace('.', '')):
                raise ValueError('unconfirmed label')
            emit('status', receiver=r, ack=ack, raw_tai_ns=raw_tai if ack else None,
                 upstream=last_evidence if ack else None)
            # End only after draining the last marker and reading its ack.
            if stop.is_set() or (seconds and mono()-begin >= seconds):
                break
            if pause and pause <= mono()-begin < pause+2:
                raise ValueError('planned label silence')
            if stop.wait(max(0, due-mono())):
                break
            left, evidence = check()
            if start is None:
                start = mono()
            if mono()-start < 3:
                continue
            n = r['seq']+1
            seq, _ = read_edge(pps/'assert')
            request = (n, r['nonce'], seq, left, mono())
            send(message(b'PRB1', cfg['boot'], r['nonce'], n))
            due = mono()+marker_period(r)
        except (KeyError, ValueError) as e:
            request = start = None
            emit('withheld', reason=str(e))
    emit('end')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--seconds', type=int, default=0)
    parser.add_argument('--pause-at', type=int)
    args = parser.parse_args()
    try:
        run(json.loads((ROOT/'binding.json').read_text()), args.seconds, args.pause_at)
    finally:
        snapshot(dict(kind='stopped', bt=clocks.boottime()))
