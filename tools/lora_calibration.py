"""Offline Nordic LoRa event calibration from one receiver and stream.
Copyright (c) 2026 Jonathan Yantis. MIT. No serial access or automatic adjustment.
"""
import argparse
from bisect import bisect_right
from collections import Counter
import json
import math
from pathlib import Path
from statistics import median


def score(values):
    if not values:
        return {'n': 0}
    magnitudes = sorted(map(abs, values))
    return dict(n=len(values), median_ns=median(values),
                rms_ns=math.sqrt(sum(x*x for x in values)/len(values)),
                p95_abs_ns=magnitudes[math.ceil(.95*len(values))-1],
                p99_abs_ns=magnitudes[math.ceil(.99*len(values))-1],
                max_abs_ns=magnitudes[-1], over_1us=sum(x >= 1000 for x in magnitudes))


def phase(delta, relative):
    # The radio time coordinate is aligned to physical PPS. An uncommissioned
    # whole-second label can only support a signed phase comparison.
    return (delta + 500000000) % 1000000000 - 500000000 if relative else delta


def oscillator(edges, epoch, ticks, seconds):
    """Nonoverlapping local timer intervals, each spanning one nominal pair period."""
    rates, changes = [], []
    first = previous = last_rate = None
    gaps = 0
    for tick in ticks:
        edge = edges[epoch, tick]
        if previous is not None and (
                edge['sequence'] != previous['sequence'] + 1
                or edge['rmc_utc_us'] - previous['rmc_utc_us'] != 1000000
                or not 15990000 <= tick - previous['edge_tick'] <= 16010000):
            gaps += 1
            first = last_rate = None
        previous = edge
        if first is None:
            first = tick
        elif edge['sequence'] - edges[epoch, first]['sequence'] == seconds:
            rate = (tick - first - seconds * 16000000) * 1e9 / (seconds * 16000000)
            rates.append(rate)
            if last_rate is not None:
                changes.append(abs(rate - last_rate))
            first, last_rate = tick, rate
    return dict(interval_s=seconds, intervals=len(rates), discontinuities=gaps,
                median_ppb=median(rates) if rates else None,
                min_ppb=min(rates, default=None), max_ppb=max(rates, default=None),
                adjacent_intervals=len(changes), max_step_ppb=max(changes, default=None))


def delivered(edges, scope, start, relative):
    schedule, _, emitter, boot, source_epoch, _, epoch, delay = scope
    if schedule in (9,10) and not delay:
        raise ValueError('Apply a measured correction before scoring MR or SR delivery')
    samples = {}
    for (e, _), row in edges.items():
        sec = row['rmc_utc_us'] // 1000000
        if e != epoch or not start <= sec < start + 1800:
            continue
        if sec in samples:
            raise ValueError('Duplicate UTC second in scoring window')
        samples[sec] = row
    excluded = Counter()
    errors = []
    for row in samples.values():
        if not row['map_valid']:
            excluded['no_map'] += 1
        elif row['input'] != 'LORA':
            excluded['other_input'] += 1
        elif (row['parent'], row['parent_boot'], row['root_epoch'], row['applied_lora_delay_ns']) != (
                emitter, boot, source_epoch, delay):
            excluded['other_context'] += 1
        else:
            errors.append(phase(row['utc_ns'] - row['rmc_utc_us'] * 1000, relative))
    return dict(start_utc_s=start, expected_pps=1800, positioned_pps=len(samples),
                missing_or_invalid_pps=1800-len(samples), excluded=dict(excluded),
                valid_coverage=len(errors)/1800, delivered_minus_pps=score(errors))


def summarize(rows, *, stream=None, start=None, relative=False):
    events, edges, units, scopes = {}, {}, set(), set()
    excluded = Counter()
    for row in rows:
        data = row[1] if isinstance(row, list) else row.get('payload', row)
        if not isinstance(data, dict):
            continue
        if data.get('found') and 'edge_tick' in data:
            units.add((data['boot'], data['source']))
            if not (data['reference_seen'] and data['reference_fix'] and data['reference_pps']
                    and not data.get('reference_hold') and (data['association'] == 1
                    or (relative and data['association'] == 0))
                    and data['rmc_utc_us'] > 0 and data['rmc_utc_us'] % 1000000 == 0
                    and 0 <= data['rmc_at_us']-data['arrival_us'] <= 500000):
                excluded['unpositioned_pps'] += 1
                continue
            key = (data['edge_epoch'], data['edge_tick'])
            if key in edges and edges[key]['rmc_utc_us'] != data['rmc_utc_us']:
                raise ValueError('Inconsistent UTC label for a PPS edge')
            edges[key] = data
        elif data.get('diag') == 1 and data.get('accepted'):
            if data['transmitter'] or data.get('fault') or data.get('error'):
                raise ValueError('Use one healthy receiver capture')
            units.add((data['boot'], data['source']))
            if stream is not None and data['stream'] != stream:
                excluded['other_stream_snapshots'] += 1
                continue
            if not data['capture_epoch'] or not data['event_tick'] or not data['event_ns']:
                excluded['unusable_snapshot'] += 1
                continue
            scopes.add(tuple(data[k] for k in ('schedule','precision_sf','emitter','emitter_boot',
                       'source_epoch','stream','capture_epoch','event_delay_ns')))
            identity = (data['event_tick'], data['event_ns'])
            if events.setdefault(data['accepted'], identity) != identity:
                raise ValueError('Changed physical event under the same counter')
    if len(units) != 1 or len(scopes) != 1:
        raise ValueError('Separate receiver, source, boot, stream, profile and capture epochs')
    scope = scopes.pop()
    schedule, sf, emitter, boot, _, stream_id, epoch, delay = scope
    if (schedule, sf) not in ((8,11), (9,10), (10,8)):
        raise ValueError('Unexpected radio profile')
    ticks = sorted(t for e,t in edges if e == epoch)
    errors = []
    for count, (tick, event) in sorted(events.items()):
        i = bisect_right(ticks, tick)
        if i == 0 or i == len(ticks):
            excluded['outside_pps_range'] += 1
            continue
        left, right = ticks[i-1:i+1]
        a, b = edges[epoch,left], edges[epoch,right]
        span = right-left
        if (b['sequence'] != a['sequence']+1 or b['rmc_utc_us']-a['rmc_utc_us'] != 1000000
                or not 15990000 <= span <= 16010000):
            excluded['invalid_bracket'] += 1
            continue
        ref = a['rmc_utc_us']*1000 + ((tick-left)*1000000000 + span//2)//span
        errors.append(phase(event-ref, relative))
    result = dict(basis='relative_pps_phase' if relative else 'associated_pps',
                  schedule=schedule, stream=stream_id, applied_ns=delay, observed_pairs=len(events),
                  missing_counter_values=max(events)-min(events)+1-len(events),
                  timer_vs_pps=oscillator(edges, epoch, ticks, {8:30,9:15,10:5}[schedule]),
                  positioned_edges=len(ticks), excluded=dict(excluded), event_phase=score(errors))
    if start is not None:
        if stream is not None:
            raise ValueError('Score an isolated stream without a stream filter')
        result['window'] = delivered(edges, scope, start, relative)
        return result
    if len(errors) >= 20:
        correction = round(median(errors[:20]))
        estimate = delay-correction
        result.update(estimated_delay_ns=estimate,
                      held_out=score([e-correction for e in errors[20:]]))
        if schedule in (9, 10) and delay == 0 and len(errors) >= 40 and 0 < estimate <= 1000000000:
            result['candidate_usb_payload'] = f"lora {'mr' if schedule == 9 else 'sr'} {estimate:08x}"
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture', type=Path)
    parser.add_argument('--relative-pps', action='store_true',
                        help='Measure signed phase modulo one second, allowing unqualified UTC labels')
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument('--stream', type=int, help='Calibrate this stream after a restart')
    mode.add_argument('--start-utc-s', type=int, help='Score 1800 PPS seconds from this UTC second')
    args = parser.parse_args()
    with args.capture.open() as log:
        rows = (json.loads(line) for line in log if line.strip())
        print(json.dumps(summarize(rows, stream=args.stream, start=args.start_utc_s, relative=args.relative_pps), indent=2))
