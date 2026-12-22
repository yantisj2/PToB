#!/usr/bin/env python3
"""Summarize one HV4 W12_DUAL_PPS capture. MIT, Jonathan Yantis, 2026."""
import argparse
from collections import Counter, defaultdict
import json
import math
from pathlib import Path
import re
import statistics


def statistics_ns(values):
    absolute = sorted(map(abs, values))
    if not values:
        return None
    return dict(count=len(values), median_ns=statistics.median(values),
                mean_ns=statistics.mean(values),
                rms_ns=math.sqrt(statistics.mean(x*x for x in values)),
                p99_abs_ns=absolute[math.ceil(.99*len(values))-1],
                max_abs_ns=absolute[-1])


def summarize(lines, root, scheduled):
    """Report observed phase only. Do not infer lock duration from PPS edges."""
    if scheduled <= 0 or not re.fullmatch(r'[0-9a-f]{16}', root) or not int(root, 16):
        raise ValueError('Expected a nonzero 16-digit root and positive scheduled seconds')
    capture = None
    prior = None
    counts = Counter()
    groups = defaultdict(lambda: ([], []))
    seen = set()
    for line in lines:
        if not line.startswith('W12_V12_LOG ') or ' record=W12_DUAL_PPS ' not in line:
            continue
        parts = line.split()[1:]
        row = dict(part.split('=', 1) for part in parts)
        if len(parts) != len(row):
            raise ValueError('Duplicate field')
        if capture is None:
            capture = row['capture_id']
        if row['capture_id'] != capture:
            raise ValueError('Mixed capture identifiers')
        n, tick = int(row['n']), int(row['tick'])
        if prior is not None:
            if n <= prior[0] or tick <= prior[1]:
                raise ValueError('Duplicate or reversed PPS')
            counts['internal_edge_gaps'] += n - prior[0] - 1
        prior = n, tick
        counts['observed'] += 1
        if row['map'] != '1' or row['ref'] != '1':
            counts['invalid_reference_or_mapping'] += 1
            continue
        if row['br'] != root:
            counts['other_root'] += 1
            continue
        ble, common = int(row['ble']), int(row['utc'])
        if row['why'] != '1' or ble <= 0 or int(row['bs']) <= 0:
            counts['unavailable_ble'] += 1
            continue
        # RMC describes the preceding pulse. Reject whole-second mismatches
        # before computing signed phase so wrapping cannot hide them.
        second = int(row['rmc']) + 1
        expected = second * 1_000_000_000
        if second <= 1 or abs(ble-expected) >= 500_000_000:
            counts['wrong_ble_second'] += 1
            continue
        key = int(row['epoch']), int(row['bs'])
        if (key, second) in seen:
            raise ValueError('Duplicate reference second in one session')
        seen.add((key, second))
        receiver, delivered = groups[key]
        receiver.append(ble-expected)
        if row['mode'] != '1' or common <= 0:
            counts['common_not_ble'] += 1
        elif abs(common-expected) >= 500_000_000:
            counts['wrong_common_second'] += 1
        else:
            delivered.append(common-expected)
    if counts['observed'] + counts['internal_edge_gaps'] > scheduled:
        raise ValueError('PPS span exceeds scheduled seconds')
    counts['missing'] = scheduled - counts['observed']
    return dict(scheduled=scheduled, capture=capture, counts=dict(counts),
                populations=[dict(gnss_epoch=g, ble_session=b, ble=statistics_ns(x),
                                  common_ble=statistics_ns(y))
                             for (g, b), (x, y) in groups.items()])


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('log', type=Path)
    parser.add_argument('root')
    parser.add_argument('scheduled_seconds', type=int)
    args = parser.parse_args()
    with args.log.open(encoding='ascii', errors='replace') as stream:
        print(json.dumps(summarize(stream, args.root, args.scheduled_seconds), indent=2))
