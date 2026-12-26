"""Score a W12 MR, SR, HF or LR62 receiver against its own positioned PPS. Offline only.

Consume raw V3 console captures from one boot, including periodic lora diag
frames. The event timestamp already includes the configured HeaderValid delay.
Undo it before interpolating. PPS never enters the receiver or a radio fit.
"""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
import bisect
import json
import math
import statistics
import zlib
from collections import Counter
from pathlib import Path

from framed_console import COUNTERS, fields, require

SECOND = 1_000_000_000


def wrap(ns):
    return (ns + SECOND // 2) % SECOND - SECOND // 2


def stats(samples):
    if not samples:
        return {'n': 0}
    ordered = sorted(map(abs, samples))
    return dict(n=len(samples), mean_ns=statistics.mean(samples),
                median_ns=statistics.median(samples),
                rms_ns=math.sqrt(statistics.mean(x*x for x in samples)),
                abs_p95_ns=ordered[math.ceil(.95*len(samples))-1],
                abs_p99_ns=ordered[math.ceil(.99*len(samples))-1], worst_ns=ordered[-1])


def frames(raw):
    body = None
    for line in raw.splitlines(keepends=True):
        if line.startswith(b'W12_V12_BEGIN '):
            require(body is None, 'Unfinished status')
            body = b'\n' + line
        elif line.startswith(b'W12_V12_END '):
            require(body is not None and line.endswith(b'\n'), 'Incomplete frame')
            end = fields(line.decode())
            crc = zlib.crc32(body)
            require(end['crc32'] == f'{crc:08x}' and
                    end['end_crc32'] == f"{zlib.crc32(line.rsplit(b' end_crc32=', 1)[0], crc):08x}",
                    'Control frame CRC mismatch')
            lines = body.decode().splitlines()
            begin = fields(lines[1])
            rows = {s.split()[0]: fields(s) for s in lines[2:]}
            require(len(rows) == len(lines)-2 == int(end['rows']) and
                    len(body)+len(line) <= 8704 and end['body_driver_drained'] == '1' and
                    all(begin[k] == end[k] for k in ('nonce','version','ticket','request_us','deadline_us'))
                    and begin['version'] == '3' and int(begin['request_us']) <= int(end['completed_us'])
                    < int(end['deadline_us']) == int(begin['request_us'])+1_500_000, 'Invalid control frame')
            yield begin, rows, end
            body = None
        elif body is not None:
            body += line
    require(body is None, 'Truncated control frame')


def radio_tick(tick20, origin80):
    # The adapter first floors the local counter to 20 MHz, then to 16 MHz.
    return (1_000_000 + ((tick20-1_000_000)*4-origin80)//4)*4//5


def bracket(a, b, tick, origin, event, delay):
    if not (a['ref'] and b['ref'] and a['map'] and b['map'] and
            a['epoch'] == b['epoch'] != 0 and b['n'] == a['n']+1 and
            b['rmc'] == a['rmc']+1 and max(a['enc'], b['enc']) < 2**32-1):
        return None
    lo, hi = [radio_tick(edge['tick'], origin) for edge in (a,b)]
    if not (lo <= tick < hi and abs(hi-lo-16_000_000) <= 1600):
        return None
    return wrap(round((tick-lo)*SECOND/(hi-lo)) - (event-delay))


def window(edges, pairs, start, seconds=1800):
    """Use RMC labels only to align the preselected interval, never to recenter."""
    require(start > 0 and seconds > 0, 'Positive window required')
    by_second = {}
    for edge in edges:
        label = edge['rmc']
        if start <= label < start + seconds:
            require(label not in by_second, 'Ambiguous PPS second')
            by_second[label] = edge
    reason = Counter()
    radio, common = [], []
    for second in range(start, start + seconds):
        e = by_second.get(second)
        if e is None:
            reason['missing_or_unlabelled'] += 1
        elif not e['ref'] or not e['epoch']:
            reason['unpositioned'] += 1
        elif not e['map'] or not e['tick'] or e['enc'] >= 2**32-1:
            reason['unmapped'] += 1
        elif e['race']:
            reason['model_transition'] += 1
        elif not e['lora']:
            reason['no_lora_clock'] += 1
        elif e['pair'] not in pairs:
            reason['unobserved_pair'] += 1
        else:
            radio.append(wrap(e['lora']))
            if e['mode'] == 2 and e['utc']:
                common.append(wrap(e['utc']))
    return dict(start_utc_s=start, expected=seconds, excluded=dict(reason),
                lora=stats(radio), common=stats(common),
                no_common_lora=len(radio)-len(common))


def timer(edges, interval):
    """Non-overlapping fine counter intervals. Positive means a fast timer."""
    rates, changes = [], []
    first = previous = last_rate = None
    gaps = 0
    for e in edges:
        if not (e['ref'] and e['map'] and e['epoch'] and e['tick'] and e['enc'] < 2**32-1):
            first = previous = last_rate = None
            continue
        if previous and (e['epoch'] != previous['epoch'] or e['n'] != previous['n']+1 or
                         e['rmc'] != previous['rmc']+1 or
                         abs(e['tick']-previous['tick']-20_000_000) > 2000):
            gaps += 1
            first = last_rate = None
        previous = e
        if first is None:
            first = e
        elif e['n'] - first['n'] == interval:
            nominal = interval * 20_000_000
            rate = (e['tick'] - first['tick'] - nominal) * SECOND / nominal
            rates.append(rate)
            if last_rate is not None:
                changes.append(abs(rate-last_rate))
            last_rate, first = rate, e
    return dict(interval_s=interval, intervals=len(rates), discontinuities=gaps,
                median_ppb=statistics.median(rates) if rates else None,
                min_ppb=min(rates, default=None), max_ppb=max(rates, default=None),
                adjacent_intervals=len(changes), max_step_ppb=max(changes, default=None))


# SF, coding-rate denominator and pair spacing.
PROFILES = {9: ('10', '8', 15), 10: ('8', '8', 5), 11: ('5', '7', 1), 12: ('8', '5', 30)}


def check_phy(policy, schedule):
    sf, cr, _ = PROFILES[schedule]
    require(policy['SF'] == sf and policy['CR'] == cr, 'Unexpected SF or coding rate')
    if schedule == 12:
        require(policy.get('hop_trim_hz') == '20000' and 'trial' not in policy
                and policy.get('rx_boost') == '0' and policy['frequency_hz'] == 'HOP'
                and policy['BW_hz'] == '62500' and policy['wire'] == '3'
                and policy['preamble'] == '12' and policy['META_hz'] == '922400000'
                and policy['META_BW_hz'] == '500000' and -1 <= int(policy['hop_channel']) < 64
                and policy['calibration'] == 'LR2021_PPS_FIT_UNQUALIFIED',
                'Expected fixed W12 narrowband settings')
    else:
        require(policy['BW_hz'] == '500000' and policy['frequency_hz'] == '922400000',
                'Unexpected PHY')


def score(paths, start=None, expected_delay=None, schedule=9):
    require(schedule in PROFILES, 'Select MR, SR, HF or LR62')
    spacing = PROFILES[schedule][2]
    identities, contexts, delays, epochs = set(), set(), set(), set()
    pairs, edges, loss = {}, {}, {}
    observed = set()
    previous = -1
    last_edge = -1
    for path in paths:
        raw = Path(path).read_bytes()
        captures = set()
        for begin, rows, end in frames(raw):
            identities.add(tuple(begin[k] for k in ('factory','source','build','session')))
            require(int(begin['request_us']) > previous, 'Duplicate or reversed frames')
            previous = int(begin['request_us'])
            require(end['counter_exhausted'] == '0', 'Counter exhausted')
            if int(end['capture_id'], 16):
                captures.add(end['capture_id'])
                # An idle status can still report a previous capture. Include
                # the stop counters only for captures seen active or logging.
                if end['capture_active'] == '1':
                    observed.add(end['capture_id'])
                delta = {k: int(end[k])-int(end[b]) for k, b in COUNTERS.items()}
                last = loss.get(end['capture_id'], {})
                require(all(value >= last.get(key, 0) for key, value in delta.items()),
                        'Capture counters regressed')
                loss[end['capture_id']] = delta
            if 'W12_LORA_POLICY' not in rows:
                continue
            policy = rows['W12_LORA_POLICY']
            require(rows['W12_R2_STATUS']['fault'] == '0' and
                    rows['W12_R2_STATUS']['wd_mask'] == '0', 'Receiver fault')
            require(policy['RX_ONLY'] == '1' and rows['W12_LORA_HARDWARE']['fault'] == '0',
                    'Require healthy RX')
            if int(policy['schedule']) != schedule:
                require(not pairs and rows['W12_LORA_CONTEXT']['metadata_known'] == '0',
                        'Separate admitted profiles')
                continue
            check_phy(policy, schedule)
            delays.add(int(policy['model_delay_ns']))
            ctx, packet = rows['W12_LORA_CONTEXT'], rows['W12_LORA_ORIGINAL']
            if ctx['metadata_known'] != '1' or rows['W12_LORA_QUALITY']['time_valid'] != '1':
                continue
            contexts.add(tuple(ctx[k] for k in ('emitter','emitter_boot','root','root_boot','context','stream','source_epoch')))
            tick, cap = int(packet['captured_tick16']), int(packet['capture_epoch'])
            if not tick or not cap:
                continue
            origin = int(rows['W12_R2_STATUS']['lora_origin80'])
            entry = (int(packet['event_ns']), cap, int(packet['sequence']))
            require(pairs.get(tick, entry)[:3] == entry, 'Inconsistent event')
            # Origin is published with a live model. Early samples share the
            # same capture epoch but may precede the first trained map.
            old_origin = pairs[tick][3] if tick in pairs else 0
            require(not old_origin or not origin or old_origin == origin, 'Radio origin changed')
            pairs[tick] = (*entry, origin or old_origin)
        for line in raw.splitlines():
            if not line.startswith(b'W12_V12_LOG ') or b' record=W12_DUAL_PPS ' not in line:
                continue
            prefix, body = line.decode().split(' record=', 1)
            cid = fields(prefix)['capture_id']
            require(cid in captures, 'Unbound capture')
            observed.add(cid)
            e = {k:int(v,16 if k in ('br','root','emitter') else 10) for k,v in fields(body).items()}
            require(e['n'] > last_edge, 'Duplicate or reversed edge')
            last_edge = e['n']
            if e['ref']:
                epochs.add(e['epoch'])
            edges[e['n']] = e
    require(len(identities) == len(delays) == 1 and len(contexts) <= 1 and len(epochs) <= 1,
            'Separate boots, paths, delays and GNSS epochs')
    delay, = delays
    require(expected_delay is None or expected_delay == delay, 'Unexpected receiver delay')
    seq = list(edges.values())
    placed = [e for e in seq if e['map'] and e['tick']]
    caps = {v[1] for v in pairs.values()}
    origins = {v[3] for v in pairs.values() if v[3]}
    require(len(caps) <= 1 and len(origins) <= 1, 'Separate radio capture epochs')
    values, projection, clock = [], [], []
    if origins:
        origin, = origins
        mapped = [radio_tick(e['tick'], origin) for e in placed]
        require(all(x < y for x, y in zip(mapped, mapped[1:])), 'Counter reversal')
        for t,(ns,cap,cursor,_) in sorted(pairs.items()):
            i = bisect.bisect_right(mapped,t)
            if 0 < i < len(mapped):
                value = bracket(placed[i-1],placed[i],t,origin,ns,delay)
                if value is not None:
                    values.append(value)
    for e in seq:
        if (e['ref'] and e['epoch'] and e['map'] and e['tick'] and e['enc'] < 2**32-1
                and e['lora'] and not e['race'] and e['pair'] in pairs):
            ctx, = contexts
            require(e['cap'] in caps and e['bias'] == 0 and
                    (e['emitter'],e['root']) == (int(ctx[0],16),int(ctx[2],16)), 'Path changed')
            projection.append(wrap(e['lora']))
            if e['mode'] == 2 and e['utc']:
                clock.append(wrap(e['utc']))
    report = dict(scope='relative PPS only, whole-second errors invisible', delay_ns=delay,
                  edges=len(edges), missing_between_edges=max(edges,default=0)-min(edges,default=1)+1-len(edges),
                  positioned=sum(e['ref'] for e in seq), radio_pairs=len(pairs), bracketed=len(values),
                  control_loss=[v for k,v in loss.items() if k in observed],
                  lora=stats(projection), common=stats(clock))
    report['schedule'] = schedule
    report['fine_timer_vs_pps'] = timer(seq, spacing)
    report['capture_enclosure'] = stats([e['enc'] for e in seq if e['ref'] and e['map']])
    report['event_minus_configured'] = stats([wrap(v-delay) for v in values])
    if start is not None:
        require(expected_delay is not None, 'Fixed window requires a preselected delay')
        report['window'] = window(seq, pairs, start)
        report['five_minute_blocks'] = [window(seq, pairs, start+i, 300)
                                        for i in range(0, 1800, 300)]
    elif len(values) >= 40:
        candidate = round(statistics.median(values[:20]))
        report.update(training=stats(values[:20]), held_out=stats([wrap(v-candidate) for v in values[20:]]))
        if 0 < candidate < SECOND // 2:
            report['provisional_delay_ns'] = candidate
    return report


if __name__ == '__main__':
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('captures', nargs='+', type=Path)
    cli.add_argument('--schedule', choices=PROFILES, type=int, default=9, help='MR 9, SR 10, HF 11 or LR62 12')
    cli.add_argument('--start-utc-s', type=int, help='First RMC label of a fixed 1800 s window')
    cli.add_argument('--expected-delay-ns', type=int, help='Required for fixed-window scoring')
    args = cli.parse_args()
    print(json.dumps(score(args.captures, args.start_utc_s, args.expected_delay_ns, args.schedule), indent=2))
