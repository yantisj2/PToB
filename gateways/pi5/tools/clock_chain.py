#!/usr/bin/env python3
"""Bounded system→PHC transfer and fail-closed Ethernet PTP supervision.

Copyright (c) 2026 Jonathan Yantis. MIT. Independently implemented; no Time Pi code.
"""
import argparse
import errno
import fcntl
import json
import math
import os
from pathlib import Path
import signal
import socket
import struct
import subprocess
import time

NS = 1_000_000_000
STATE = Path('/run/ptob-clocks')
MAX_STATUS_AGE = 3.0
MAX_TRANSFER_AGE = 2.0
MAX_READ_BRACKET_NS = 100_000
MAX_TRANSFER_ERROR_NS = 50_000  # Startup health fence, NOT an output accuracy claim.
SETTLE_S = 3.0
PTP_EXTENDED_SAMPLES = 9
PTP_TIME = struct.Struct('=qII')
# Linux UAPI: ptp_sys_offset_extended contains a 16-byte header and 25 triplets.
PTP_EXTENDED_BYTES = 16 + 25 * 3 * PTP_TIME.size
PTP_SYS_OFFSET_EXTENDED = (3 << 30) | (PTP_EXTENDED_BYTES << 16) | (ord('=') << 8) | 9


def boottime():
    return time.clock_gettime(time.CLOCK_BOOTTIME)


def read_json(path):
    return json.loads(Path(path).read_text())


def atomic_json(path, value):
    tmp = path.with_suffix('.tmp')
    tmp.write_text(json.dumps(value, allow_nan=False) + '\n')
    tmp.chmod(0o644)
    tmp.replace(path)


def notify(message):
    address = os.environ.get('NOTIFY_SOCKET')
    if address:
        if address.startswith('@'):
            address = '\0' + address[1:]
        with socket.socket(socket.AF_UNIX, socket.SOCK_DGRAM) as sock:
            sock.sendto(message.encode(), address)


def bracket(clockid, expected_offset_s=0):
    """Adjacent reads: report the whole bracket, never call this calibrated error."""
    before = time.time_ns()
    value = time.clock_gettime_ns(clockid)
    after = time.time_ns()
    width = after-before
    if not 0 <= width <= MAX_READ_BRACKET_NS:
        raise ValueError('clock read bracket too wide or system clock stepped')
    return dict(offset_ns=value-(before+after)//2-expected_offset_s*NS,
                bracket_ns=width, realtime_ns=(before+after)//2)


def tai_offset():
    observation = bracket(time.CLOCK_TAI)
    seconds = round(observation['offset_ns']/NS)
    if not 10 <= seconds <= 100 or abs(observation['offset_ns']-seconds*NS) > MAX_READ_BRACKET_NS:
        raise ValueError('kernel CLOCK_TAI offset unavailable or inconsistent')
    return seconds


def phc_device(interface='eth0'):
    net = Path('/sys/class/net')/interface
    # macb registers below the netdev; other NICs use device/ptp or phydev/ptp.
    clocks = {p.name: p for base in (net, net/'device/ptp', net/'phydev/ptp')
              for p in base.glob('ptp*') if p.name.removeprefix('ptp').isdigit() and
              p.resolve() == (Path('/sys/class/ptp')/p.name).resolve()}
    if len(clocks) != 1:
        raise ValueError('require one PHC bound to Ethernet interface')
    return '/dev/' + next(iter(clocks))


def phc_extended(fd, offset):
    data = bytearray(PTP_EXTENDED_BYTES)
    struct.pack_into('=I', data, 0, PTP_EXTENDED_SAMPLES)
    fcntl.ioctl(fd, PTP_SYS_OFFSET_EXTENDED, data)
    samples = []
    for index in range(PTP_EXTENDED_SAMPLES):
        fields = [PTP_TIME.unpack_from(data, 16 + (index*3+position)*PTP_TIME.size)
                  for position in range(3)]
        if any(nanos >= NS for _, nanos, _ in fields):
            continue
        before, phc, after = (seconds*NS+nanos for seconds, nanos, _ in fields)
        if 0 < after-before <= MAX_READ_BRACKET_NS:
            realtime = (before+after)//2
            samples.append(dict(offset_ns=phc-realtime-offset*NS, bracket_ns=after-before,
                                realtime_ns=realtime, method='PTP_SYS_OFFSET_EXTENDED'))
    if not samples:
        raise ValueError('no valid kernel PHC cross-read bracket')
    return min(samples, key=lambda row: row['bracket_ns'])


def phc_observation(device, offset):
    fd = os.open(device, os.O_RDONLY)
    try:
        try:
            return phc_extended(fd, offset)
        except OSError as exc:
            if exc.errno not in (errno.ENOTTY, errno.EOPNOTSUPP, errno.EINVAL):
                raise
        # Older drivers can still bracket a read-only Linux CLOCKFD read.
        return dict(bracket((~fd << 3) | 3, offset), method='CLOCKFD')
    finally:
        os.close(fd)


def fresh(observation, field, now, limit):
    stamp = observation.get(field)
    return type(stamp) in (int, float) and math.isfinite(stamp) and 0 <= now-stamp <= limit


def serving_reason(status, transfer, capture, offset, device, now):
    """Every false/unknown input withdraws. This policy grants no UTC qualification."""
    if not fresh(status, 'observed_boottime_s', now, MAX_STATUS_AGE):
        return 'collector unavailable or stale'
    if not status.get('chain', {}).get('complete'):
        return 'admitted PPS/chrony path unavailable'
    if status.get('tracking', {}).get('leap') != 'Normal':
        return 'chrony unsynchronized or leap pending'
    if not status.get('source_status', {}).get('current'):
        return 'admitted source identity unavailable'
    return transfer_reason(transfer, capture, offset, device, now)


def transfer_reason(transfer, capture, offset, device, now):
    if not fresh(transfer, 'observed_boottime_s', now, MAX_TRANSFER_AGE):
        return 'PHC transfer supervisor unavailable or stale'
    if (not transfer.get('running') or transfer.get('tai_offset_s') != offset or
            transfer.get('device') != device):
        return 'PHC transfer owner or timescale mismatch'
    if (type(offset) is not int or not 10 <= offset <= 100 or
            any(type(capture.get(k)) is not int for k in ('bracket_ns', 'offset_ns')) or
            not 0 <= capture['bracket_ns'] <= MAX_READ_BRACKET_NS or
            abs(capture['offset_ns']) > MAX_TRANSFER_ERROR_NS):
        return 'PHC transfer outside startup health fence'
    return None


def source_token(status, transfer, offset):
    source = status.get('source_status', {})
    return tuple(source.get(k) for k in ('boot', 'root', 'root_boot', 'epoch', 'parent')) + (
        transfer.get('generation'), offset)


# Private-link experiment. This is local oscillator service, never live mesh
# admission. A held pin alone cannot qualify a new or restarted server.
MAX_CONTINUITY_S = 30.0
MAX_REPORT_S = 2.5
MAX_EDGE_NS = 1_500_000_000


def kernel_edge():
    """Read the actual GPIO assertion on every pass, independently of the collector."""
    dev = Path('/dev/pps-ptob').resolve(strict=True).name
    base = Path('/sys/class/pps') / dev
    if not (base/'name').read_text().strip().startswith('ptob-pps'):
        raise ValueError('wrong PPS device')
    stamp, seq = (base/'assert').read_text().strip().split('#')
    sec, frac = stamp.split('.')
    if len(frac) != 9 or not frac.isdigit():
        raise ValueError('invalid PPS timestamp')
    return int(seq), int(sec)*NS + int(frac), time.time_ns()


def counter(value):
    if type(value) is not int or value < 0:
        raise ValueError('missing or invalid continuity counter')
    return value


def check_continuity_profile(text):
    """Restrict this opt-in mode to the unqualified Ethernet bench profile."""
    settings = [line.partition('#')[0].split() for line in text.splitlines()]
    for name, value in (('clockClass', '248'), ('clockAccuracy', '0xfe'),
                        ('timeSource', '0xa0'), ('domainNumber', '24'),
                        ('serverOnly', '1'), ('network_transport', 'L2')):
        if [item for item in settings if item and item[0] == name] != [[name, value]]:
            raise ValueError('unexpected PPS continuity profile: ' + name)


class PPSContinuity:
    """Allow a qualified child to coast only during an explicit local RF/age dip."""

    def __init__(self):
        self.edge = self.scope = self.report = self.live = None
        self.uart = None

    def check(self, status, token, now, running, edge):
        if not fresh(status, 'chrony_boottime_s', now, MAX_STATUS_AGE):
            raise ValueError('chrony observations unavailable or stale')
        generation, sequence = counter(status['uart_generation']), counter(status['uart_sequence'])
        if (not generation or not sequence or
                (self.uart and (generation != self.uart[0] or sequence-self.uart[1] not in (0, 1)))):
            raise ValueError('UART observer restarted or report skipped')
        self.uart = generation, sequence
        seq, stamp, realtime = edge
        pps, chain = status['pps'], status['chain']
        selected = chain['selected'] or {}
        if (status['ethernet_link'] is not True or status['tracking']['reference'] != 'PTOB'
                or chain['pps_selected'] is not True or selected.get('kind') != '#'
                or selected.get('state') != '*' or selected.get('name') != 'PTOB'
                or int(selected['reach'], 8) <= 0):
            raise ValueError('PTOB selection or link lost')
        if (pps['fresh'] is not True or pps['present'] is not True or pps['pin'] != 16
                or pps['gap_interval'] is not False or pps['skipped_edges'] != 0
                or not 0 <= seq-counter(pps['sequence']) <= 2 or seq <= 0
                or not 0 <= realtime-stamp < MAX_EDGE_NS
                or abs((stamp+NS//2) % NS-NS//2) > MAX_TRANSFER_ERROR_NS):
            raise ValueError('GPIO16 edge stale, missing or out of phase')
        if self.edge and self.edge != (seq, stamp):
            if seq != self.edge[0]+1 or abs(stamp-self.edge[1]-NS) > MAX_TRANSFER_ERROR_NS:
                raise ValueError('GPIO16 edge discontinuity')
        self.edge = seq, stamp

        rec, src = status['receiver'], status['source_status']
        rx = rec['data']
        origin, loss, policy = rx['clock_source'], rx['pps_loss'], rx['age_policy']
        hold = loss['hold']
        age = rec['age_s']
        observed = status['observed_boottime_s']
        if (rec['fresh'] is not True or rec['error'] is not None or src['stale'] is not False
                or type(age) not in (float, int) or not 0 <= age < MAX_REPORT_S
                or not 0 <= now-observed < MAX_REPORT_S-age):
            raise ValueError('receiver telemetry unavailable or stale')
        if any(counter(rx[k]) for k in ('error', 'receiver_error', 'capture_error', 'uart_error')):
            raise ValueError('receiver, capture or UART fault')
        if rx['active'] is not True or rx['following'] is not True:
            raise ValueError('receiver inactive or no longer following')
        if (src['control_admitted'] is not True or src['periodic_sync'] is not True
                or src['discovery_state'] != 2):
            raise ValueError('control admission or periodic synchronization lost')
        if (rx['fit']['age_valid'] is not True or counter(rx['fit']['age_ms']) >= 2000
                or counter(policy['sample_us']) >= 2_000_000):
            raise ValueError('correction age unknown or outside local limit')
        if (policy['limit_us'] != 300_000 or hold['limit_us'] != 2_000_000
                or loss['windows'] != 8 or counter(loss['run']) != 0):
            raise ValueError('unexpected age policy, incomplete RF window or missed pulse')
        if (not all(token) or not all((rx['source'], src['context'], rx['path']))
                or rx['boot'] != src['boot']
                or any(src[k] != origin[k] for k in ('root', 'root_boot', 'epoch', 'parent'))):
            raise ValueError('missing or inconsistent continuity identity')
        scope = (token, rx['source'], src['context'], tuple(rx['path']),
                 counter(src['selections']), counter(src['restarts']),
                 counter(pps['gap_count']), counter(pps['sequence_breaks']),
                 counter(loss['missed']), counter(loss['revoked']), counter(loss['cut_short']),
                 counter(hold['hard_stops']), counter(hold['local_only_pulses']))
        if self.scope is not None and scope != self.scope:
            raise ValueError('continuity source, path or pulse history changed')
        self.scope = scope
        uptime, auth = counter(rx['uptime_ms']), counter(rx['authenticated'])
        if not auth:
            raise ValueError('no authenticated receiver history')
        if self.report:
            old, count, seen = self.report
            if (uptime < old or auth < count or (uptime == old and auth != count)
                    or (uptime > old and auth == count) or (uptime == old and now-seen >= MAX_REPORT_S)):
                raise ValueError('receiver progress lost')
        if not self.report or uptime > self.report[0]:
            self.report = uptime, auth, observed-age

        gate = counter(loss['gate'])
        current = (chain['complete'] is True and chain['admitted'] is True
                   and src['current'] is True and origin['valid'] is True
                   and rx['clock_valid'] is True and counter(rx['offer_valid']) == 1)
        if current and gate == 0 and hold['active'] is False and hold['tracking_dip'] is False:
            if origin['last_valid_ms'] != uptime:
                raise ValueError('stale receiver origin')
            self.live = uptime, self.report[2]
            return 'live', 0.0
        if (not running or self.live is None or chain['complete'] is not False
                or chain['admitted'] is not False or src['current'] is not False
                or origin['valid'] is not False or rx['clock_valid'] is not False
                or counter(rx['offer_valid']) != 0 or origin['last_valid_ms'] != self.live[0]):
            raise ValueError('continuity requires the same qualified live child')
        elapsed = max(now-self.live[1], (uptime-self.live[0])/1000)
        if not 0 <= elapsed < MAX_CONTINUITY_S:
            raise ValueError('local PPS continuity budget exhausted')
        # Receiver gate bits 2 (rolling RF score) and 16 (correction age)
        # require explicit proof that the local pin planner retained the map.
        if gate == 2 and hold['tracking_dip'] is True and hold['active'] is False:
            return 'local RF tracking', elapsed
        if gate in (16, 18) and hold['active'] is True and hold['tracking_dip'] is False:
            return 'local PPS holdover', elapsed
        raise ValueError('receiver did not retain an eligible local map')


class Readiness:
    def __init__(self):
        self.token = self.since = None

    def update(self, reason, token, now):
        if reason or token != self.token:
            self.token, self.since = token, None if reason else now
        if reason:
            return False, reason
        if self.since is None:
            self.since = now
        return (True, 'ready') if now-self.since >= SETTLE_S else (False, 'settling after source/transfer change')


def terminate(child):
    if child is not None and child.poll() is None:
        child.terminate()
        try:
            child.wait(timeout=1)
        except subprocess.TimeoutExpired:
            child.kill()
            child.wait(timeout=1)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('role', choices=('transfer', 'serve', 'observe'))
    parser.add_argument('--gnss', action='store_true', help='use the standalone GPS HAT profile')
    parser.add_argument('--pps-continuity', action='store_true',
                        help='dedicated class-248 bench only, permit bounded local GPIO16 continuity')
    args = parser.parse_args()
    if args.pps_continuity and (args.gnss or args.role != 'serve'):
        parser.error('PPS continuity requires the GPIO16 server')
    continuity = PPSContinuity() if args.pps_continuity else None
    state = STATE
    if args.gnss:
        from gnss_status import GnssStatus

        state = Path('/run/ptob-gnss-clocks')
        gnss = GnssStatus()
    device = phc_device()
    if args.role == 'observe':
        offset = tai_offset()
        print(json.dumps(dict(device=device, tai_offset_s=offset,
                              phc_minus_system_tai=phc_observation(device, offset))))
        return
    state.mkdir(mode=0o755, exist_ok=True)
    # One supervising instance per role; systemd owns children in the same cgroup.
    lock = (state/(args.role+'.lock')).open('a')
    fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
    stopping = False
    def stop(signum, frame):
        nonlocal stopping
        stopping = True
    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGINT, stop)
    child, active_offset, active_token = None, None, None
    readiness = Readiness()
    output = state/('transfer.json' if args.role == 'transfer' else 'server.json')
    generation = time.monotonic_ns()
    transitions, previous_state = [], None
    notify('READY=1')
    try:
        while not stopping:
            now = boottime()
            row = dict(schema=1, observed_boottime_s=now, device=device, role=args.role,
                       generation=generation, running=False, output_accuracy_measured=False)
            try:
                offset = tai_offset()
                row['tai_offset_s'] = offset
                if args.role == 'transfer':
                    if child is not None and (child.poll() is not None or active_offset != offset):
                        terminate(child)
                        child = None
                    if child is None:
                        # Deliberately no -w: PHC must be current before link-up/PTP serving.
                        child = subprocess.Popen(['/usr/sbin/phc2sys', '-s', 'CLOCK_REALTIME',
                                                  '-c', device, '-O', str(offset), '-R', '4',
                                                  '-u', '16', '-m', '-q'])
                        active_offset, generation = offset, time.monotonic_ns()
                    row.update(running=child.poll() is None, generation=generation,
                               source='CLOCK_REALTIME', destination=device,
                               utc_tai_provenance='kernel CLOCK_TAI; chrony leapsectz right/UTC')
                    row['capture'] = phc_observation(device, offset)
                else:
                    if args.gnss:
                        reason = gnss.reason()
                        row['gnss_reason'] = reason
                        if reason or Path('/sys/class/net/eth0/carrier').read_text().strip() != '1':
                            raise ValueError(reason or 'Ethernet link down')
                    else:
                        status = read_json('/run/ptob-dashboard/guard.json' if continuity is not None
                                           else '/run/ptob-dashboard/status.json')
                    transfer = read_json(state/'transfer.json')
                    capture = phc_observation(device, offset)
                    # Writers may publish between loop start and these reads.
                    # Evaluate age only after obtaining the complete snapshot;
                    # a newer legitimate publication must not look future-dated.
                    now = boottime()
                    if args.gnss:
                        reason = transfer_reason(transfer, capture, offset, device, now)
                        token = (transfer.get('generation'), offset, gnss.device)
                    else:
                        reason = serving_reason(status, transfer, capture, offset, device, now)
                        token = source_token(status, transfer, offset)
                        if continuity is not None:
                            row['source_mode'] = 'withdrawn'
                            row['live_guard_reason'] = reason
                            row.update(uart_sequence=status.get('uart_sequence'),
                                       uart_generation=status.get('uart_generation'),
                                       chrony_boottime_s=status.get('chrony_boottime_s'))
                            if not fresh(status, 'observed_boottime_s', now, MAX_STATUS_AGE):
                                raise ValueError('collector unavailable or stale')
                            if status['tracking']['leap'] != 'Normal':
                                raise ValueError('chrony unsynchronized or leap pending')
                            reason = transfer_reason(transfer, capture, offset, device, now)
                            if reason:
                                raise ValueError(reason)
                            mode, elapsed = continuity.check(
                                status, token, now, child is not None and child.poll() is None
                                and active_token == token, kernel_edge())
                            row.update(source_mode=mode, local_continuity_s=elapsed,
                                       edge_sequence=continuity.edge[0])
                    ready, reason = readiness.update(reason, token, now)
                    if ready and row.get('source_mode') in ('local RF tracking', 'local PPS holdover'):
                        reason = row['source_mode']
                    row.update(ready=ready, reason=reason, capture=capture)
                    if child is not None and (not ready or token != active_token):
                        terminate(child)
                        child = None
                    if child is not None and child.poll() is not None:
                        raise RuntimeError('ptp4l exited; restart supervisor after bounded backoff')
                    if ready and child is None:
                        config = '/etc/ptob/pi5-gnss/ptp4l.conf' if args.gnss else '/etc/ptob/pi5/ptp4l.conf'
                        if continuity is not None:
                            check_continuity_profile(Path(config).read_text())
                        child = subprocess.Popen(['/usr/sbin/ptp4l', '-f', config,
                                                  '-i', 'eth0', '--utc_offset', str(offset), '-m', '-q'])
                        active_token = token
                    row['running'] = child is not None and child.poll() is None
            except (OSError, ValueError, KeyError, TypeError, AttributeError) as error:
                terminate(child)
                child = None
                if continuity is not None:
                    continuity = PPSContinuity()
                    row.update(source_mode='withdrawn')
                readiness.update(str(error), None, now)
                row.update(ready=False, reason=str(error))
            current_state = (row.get('ready'), row.get('running'), row.get('reason'), row.get('generation'))
            if current_state != previous_state:
                transitions.append(dict(at_boottime_s=now, ready=row.get('ready'), running=row['running'],
                                        reason=row.get('reason'), generation=row.get('generation')))
                transitions = transitions[-16:]
                previous_state = current_state
            row['transitions'] = transitions
            atomic_json(output, row)
            notify('WATCHDOG=1')
            time.sleep(0.25)
    finally:
        terminate(child)
        atomic_json(output, dict(schema=1, observed_boottime_s=boottime(), running=False,
                                ready=False, reason='supervisor stopped', role=args.role))
        lock.close()


if __name__ == '__main__':
    main()
