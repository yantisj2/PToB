#!/usr/bin/env python3
"""Summarize one Nordic lora-power RX generation from decoded JSON lines."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
import json
from pathlib import Path

KINDS = ('META', 'SYNC', 'FOLLOW')
PROFILES = {9: 'MR', 10: 'SR', 11: 'HF', 12: 'LR62'}


def summarize(rows, *, delta=False):
    """Default to the complete current session. Use delta for a fixed window."""
    first = last = key = None
    overlaps = 0
    for row in rows:
        physical = 'entries' in row
        identity = (row['boot'], row['source'], row['generation'], row['schedule'], 'standby' if physical else 'shadow')
        if (row['result'] != 0 or not all(identity) or row['schedule'] not in PROFILES
                or key is not None and identity != key):
            raise ValueError('Expected one successful boot, source, generation and schedule')
        key = identity
        counts = (row['elapsed_ms'], row['tracking_ms'], row['standby_ms'],
                  row['losses'], row['unknown'], *row['seen'], *row['missed'])
        if (len(row['seen']) != 3 or len(row['missed']) != 3 or
                any(type(n) is not int or not 0 <= n < 2**32 for n in counts)):
            raise ValueError('Malformed counters')
        if physical:
            extra = (row['entries'], row['late'])
            if (any(type(n) is not int or not 0 <= n < 2**32 for n in extra)
                    or row['parked'] not in (0, 1)
                    or row['entries'] < row['late'] + row['parked']
                    or sum(row['missed']) != row['losses']):
                raise ValueError('Inconsistent standby counters')
            counts += extra
        diff = [a-b for a,b in zip(counts, last or [0]*len(counts))]
        if (min(diff) < 0 or not counts[0] >= counts[1] >= counts[2]
                or diff[4] > sum(diff[5:8])
                or not physical and (any(m > n for n,m in zip(diff[5:8], diff[8:]))
                                     or diff[4]+sum(diff[8:]) > sum(diff[5:8]))):
            raise ValueError('Inconsistent or wrapped counters')
        # A USB read can project a previously published window while the
        # worker is finishing a packet. Preserve these intervals explicitly.
        overlaps += int(not diff[0] >= diff[1] >= diff[2])
        first = first or counts
        last = counts
    if last is None:
        raise ValueError('No samples')
    if delta:
        last = [a-b for a,b in zip(last, first)]
    elapsed, tracking, standby, losses, unknown = last[:5]
    if not elapsed >= tracking >= standby:
        raise ValueError('Overlapping window endpoints')
    if not elapsed:
        raise ValueError('No elapsed RX time')
    extra = dict(entries=last[11], late=last[12]) if physical else {}
    return dict(mode='standby' if physical else 'shadow', **extra,
                profile=PROFILES[key[3]], elapsed_ms=elapsed, tracking_ms=tracking,
                standby_ms=standby, session_pct=100*standby/elapsed,
                tracking_pct=100*standby/tracking if tracking else None,
                losses=losses, unknown=unknown, overlapping_samples=overlaps,
                packets={k:dict(seen=n, missed=m) for k,n,m in zip(KINDS,last[5:8],last[8:])})


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('file', type=Path)
    parser.add_argument('--delta', action='store_true', help='Subtract the first snapshot')
    args = parser.parse_args()
    with args.file.open(encoding='utf-8') as stream:
        print(json.dumps(summarize(map(json.loads, stream), delta=args.delta), indent=2))
