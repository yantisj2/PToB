#!/usr/bin/env python3
"""Compare two independent, direct GM7 shadow streams. MIT, Jonathan Yantis, 2026."""
import argparse
from collections import Counter, defaultdict
import json
import math
from pathlib import Path
from statistics import mean, median, pstdev

from shadow import populations


def metrics(values):
    absolute = sorted(map(abs, values))
    return dict(n=len(values), median_ns=median(values), mean_ns=mean(values),
                rms_ns=math.sqrt(mean(x*x for x in values)), sd_ns=pstdev(values),
                p95_ns=absolute[math.ceil(.95*len(values))-1],
                p99_ns=absolute[math.ceil(.99*len(values))-1], max_abs_ns=absolute[-1])


def index(records, identity, boot, max_age_ms):
    receiver, n, counts, groups = populations(records, identity, boot)
    result = {}
    for key, edges in groups.items():
        last = None
        for row in edges:
            second, fraction = divmod(row['rmc_utc_us'], 1000000)
            age = row['edge_tick'] - row['discipline_tick']
            if fraction or second <= 0 or row.get('reference_hold'):
                counts['invalid_reference'] += 1
            elif age < 0 or age > max_age_ms*16000:
                counts['invalid_age'] += 1
            elif last and (last['accepted'] >= row['accepted'] or
                           last['discipline_tick'] >= row['discipline_tick']):
                counts['no_advance'] += 1
            elif second in result:
                raise ValueError('Ambiguous duplicate GNSS second')
            else:
                result[second] = (key, row['edge_epoch'], row['phase_ns'])
                last = row
    return receiver['silicon'], result, dict(observed=n, valid=len(result), exclusions=dict(counts))


def distribution(rows):
    x, y = zip(*rows)
    delta = [a-b for a, b in rows]
    common = [(a+b)/2 for a, b in rows]
    return dict(first=metrics(x), second=metrics(y), first_minus_second=metrics(delta),
                midpoint=metrics(common))


def compare(first, second, identity, boot, max_age_ms=250):
    if max_age_ms <= 0:
        raise ValueError('Map age must be positive')
    a, x, left = index(first, identity, boot, max_age_ms)
    b, y, right = index(second, identity, boot, max_age_ms)
    if a == b or identity in (a, b):
        raise ValueError('Need two distinct witnesses and a separate root')
    groups = defaultdict(list)
    rejected = Counter()
    for t in sorted(x.keys() & y.keys()):
        k, ex, vx = x[t]
        j, ey, vy = y[t]
        if k[:4] != j[:4]:
            rejected['different_scope'] += 1
            continue
        groups[k[:4]+(k[4], j[4], ex, ey)].append((t, vx, vy))
    report = []
    for key, rows in groups.items():
        start, end = rows[0][0], rows[-1][0]
        blocks = defaultdict(list)
        for t, a_ns, b_ns in rows:
            blocks[(t-start)//60].append((a_ns, b_ns))
        report.append(dict(input=key[0], root_epoch=key[1], parent_epoch=key[2], train=key[3],
                           rx_corrections_ns=key[4:6], edge_epochs=key[6:], paired=len(rows),
                           elapsed_slots=end-start+1, first_second=start, last_second=end,
                           summary=distribution([(a, b) for _, a, b in rows]),
                           minutes=[dict(index=i, **distribution(block)) for i, block in blocks.items()]))
    return dict(first=left, second=right, max_age_ms=max_age_ms, exclusions=dict(rejected),
                first_only=len(x.keys()-y.keys()), second_only=len(y.keys()-x.keys()), groups=report)


def load(file):
    with file.open() as stream:
        rows = (r.get('r', r) for r in map(json.loads, stream))
        return [r for r in rows if r.get('found') and 'edge_tick' in r]


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('first', type=Path)
    parser.add_argument('second', type=Path)
    parser.add_argument('identity')
    parser.add_argument('boot')
    parser.add_argument('--max-age-ms', type=int, default=250)
    args = parser.parse_args()
    result = compare(load(args.first), load(args.second), args.identity, args.boot, args.max_age_ms)
    print(json.dumps(result, indent=2))
    if not result['groups']:
        raise SystemExit('No matching direct witness seconds')
