#!/usr/bin/env python3
"""Summarize direct BLE shadow edges from one TC receiver. MIT, Jonathan Yantis, 2026."""
import argparse
import collections
import json
import math
from pathlib import Path
import statistics


def populations(records, identity, boot):
    records = list(records)
    if not records or not int(identity, 16) or not int(boot, 16):
        raise ValueError('Expected shadow edges and a nonzero root and boot')
    counts = collections.Counter()
    groups = collections.defaultdict(list)
    last = None
    receiver = records[0]
    for r in records:
        if any(r[k] != receiver[k] for k in ('silicon', 'boot', 'source')):
            raise ValueError('Mixed receiver sessions')
        seq = r['sequence']
        if last is not None:
            if seq <= last:
                raise ValueError('Duplicate or reversed edge')
            counts['missing'] += seq - last - 1
        last = seq
        if r['reason'] or not r['map_valid']:
            counts[f"invalid_{r['reason']}"] += 1
        elif (r['input'] not in ('BLE', 'BLE_LOCAL_HOLD') or
              r['root'] != identity or r['parent'] != identity or
              r['root_boot'] != boot or r['parent_boot'] != boot):
            counts['other_path'] += 1
        elif not (r['reference_seen'] and r['reference_pps'] and r['reference_fix'] and
                  r['association'] == 0 and r['rmc_utc_us'] * 1000 == r['utc_ns'] - r['phase_ns']):
            counts['unassociated'] += 1
        else:
            key = (r['input'], r['root_epoch'], r['parent_epoch'], r['train'],
                   r['applied_phase_correction_ns'])
            groups[key].append(r)
    return receiver, len(records), counts, groups


def summarize(records, identity, boot):
    _, total, counts, groups = populations(records, identity, boot)
    summary = []
    for (mode, epoch, parent_epoch, train, correction), edges in groups.items():
        values = [e['phase_ns'] for e in edges]
        absolute = sorted(map(abs, values))
        summary.append(dict(input=mode, root_epoch=epoch, parent_epoch=parent_epoch,
                            train=train, rx_correction_ns=correction, valid=len(values),
                            mean_ns=statistics.mean(values), median_ns=statistics.median(values),
                            rms_ns=math.sqrt(statistics.mean(v*v for v in values)),
                            sd_ns=statistics.pstdev(values), maximum_abs_ns=max(absolute),
                            p95_abs_ns=absolute[math.ceil(.95 * len(values))-1],
                            p99_abs_ns=absolute[math.ceil(.99 * len(values))-1],
                            accepted_first=edges[0]['accepted'], accepted_last=edges[-1]['accepted'],
                            max_map_age_ms=max((e['edge_tick']-e['discipline_tick']) / 16000 for e in edges)))
    return dict(observed=total, counts=dict(counts), relative_phase=summary)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('jsonl', type=Path)
    parser.add_argument('identity')
    parser.add_argument('boot')
    args = parser.parse_args()
    with args.jsonl.open() as stream:
        rows = (r.get('r', r) for r in map(json.loads, stream))
        print(json.dumps(summarize((r for r in rows if r.get('found') and 'edge_tick' in r),
                                   args.identity, args.boot), indent=2))
