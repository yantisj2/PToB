# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""Count observed BLE periodic RX outcomes and physical correction opportunities."""
import argparse
from collections import Counter
import json
import math
from pathlib import Path

INTERVAL_US = 62_500


def snapshots(path, *, local_tx=False):
    """Never combine multiple boots or parent contexts in a single run."""
    prior = None
    context = {}
    with path.open() as stream:
        for line in stream:
            record = json.loads(line)
            t = record['t']
            if not math.isfinite(t) or (prior is not None and t < prior):
                raise ValueError('Expected ordered monotonic timestamps')
            prior = t
            for section in ('route', 'precision', 'tx', 'network'):
                data = record.get(section, {})
                for key in ('boot', 'root_boot', 'source_epoch', 'upstream_identity',
                            'train', 'rx_lifecycle', 'tx_lifecycle'):
                    # route.train is the local advertised train. A receiver
                    # can start or retire its own relay without changing RX.
                    if not local_tx and section == 'route' and key in ('train', 'tx_lifecycle'):
                        continue
                    if key in data and context.setdefault((section, key), data[key]) != data[key]:
                        raise ValueError(f'Split the trace at the change in {section}.{key}')
            yield t, record


def receive(path, interval_us=INTERVAL_US):
    events = {}
    for t, record in snapshots(path):
        for row in record['rows']:
            event, flags, frequency, _ = bytes(row)
            channel = flags & 63
            expected = 4 + 2 * channel + 2 * (channel >= 11)
            if channel > 36 or frequency != expected or flags >> 6 == 2:
                raise ValueError('Invalid RX channel, frequency or completion flags')
            if not events:
                first, start = event, t
            # Host time only disambiguates byte wraps. All phases use event counts.
            delta = event - first
            estimate = (t - start) * 1_000_000 / interval_us
            index = delta + 256 * round((estimate - delta) / 256)
            if abs(index - estimate) > 32 or index in events:
                raise ValueError('Duplicate RX event or inconsistent periodic train')
            events[index] = (event, channel, flags >> 6, t)
    if not events:
        raise ValueError('No RX observations')
    return events


def transmit(path):
    events = {}
    previous = None
    for t, record in snapshots(path, local_tx=True):
        data = bytes.fromhex(record['tx']['hex'])
        if len(data) != 64:
            raise ValueError('Expected a 64-byte TX snapshot')
        if previous is not None:
            for pos in range(0, 64, 8):
                row = data[pos:pos + 8]
                if row == previous[pos:pos + 8] or not row[5]:
                    continue
                event = int.from_bytes(row[:2], 'little')
                flags = row[5]
                if event in events or event % 8 != pos // 8:
                    raise ValueError('Duplicate TX event or invalid ring index')
                complete = row[2] >> 6 == 3 and not (flags & 128)
                channel = row[2] & 63
                if complete and (channel > 36 or row[3] != 4 + 2 * channel + 2 * (channel >= 11)):
                    raise ValueError('Invalid TX channel or frequency')
                references = None
                if complete and flags & 64:
                    count = flags & 3
                    if count > 2:
                        raise ValueError('Invalid correction count')
                    references = row[6:6 + count]
                events[event] = (channel, complete, references, t)
        previous = data
    if not events:
        raise ValueError("No changed TX slots after the baseline")
    return events


def followups(tx, indices):
    counts = dict(unknown=0, evaluated=0, no_followup=0)
    for k in indices:
        later = [tx.get((k + step) % 65536) for step in (1, 2)]
        if not tx[k][1] or any(x is None or x[2] is None for x in later):
            counts['unknown'] += 1
        else:
            counts['evaluated'] += 1
            if all(k % 256 not in x[2] for x in later):
                counts['no_followup'] += 1
    return counts


def delivery(rx, tx):
    """Only evaluate correction absence with both subsequent references known."""
    possible = {}
    for event, (channel, _, _, t) in tx.items():
        possible.setdefault((event % 256, channel), []).append((event, t))
    matches = {}
    for event, channel, status, t in rx.values():
        choices = [k for k, at in possible.get((event, channel), ()) if abs(at - t) <= 0.7]
        if len(choices) == 1:
            k = choices[0]
            if k in matches:
                raise ValueError('Ambiguous TX/RX association')
            matches[k] = status
    result = dict(matched=len(matches), unmatched_rx=len(rx) - len(matches),
                  unmatched_tx=len(tx) - len(matches), incomplete_tx=0, completed_tx=0,
                  rx_missed=0, missed_two_reference_packets=0)
    for k, status in matches.items():
        _, complete, refs, _ = tx[k]
        if not complete:
            result['incomplete_tx'] += 1
            continue
        result['completed_tx'] += 1
        if status != 3:
            result['rx_missed'] += 1
            if refs is not None and len(refs) == 2:
                result['missed_two_reference_packets'] += 1
    result['all_tx'] = followups(tx, tx)
    result['aligned_tx'] = followups(tx, matches)
    return result


def cycle(events, low, high, period, interval_us=INTERVAL_US):
    """Fit one 16 ms window on the first half and count held-out failures."""
    rows = sorted(events.items())
    mid = len(rows) // 2
    train, test = ([(k * interval_us % period, v[2] != 3) for k, v in part if low <= v[1] <= high]
                   for part in (rows[:mid], rows[mid:]))
    if not train or not test or not any(failed for _, failed in train):
        return None
    peak = max(range(0, period, 800),
               key=lambda h: sum(failed for t, failed in train if (t - h) % period < 16000))
    result = dict(start_us=peak, training_events=len(train))
    for inside, label in ((True, 'inside'), (False, 'outside')):
        subset = [failed for t, failed in test if ((t - peak) % period < 16000) == inside]
        result[label] = dict(missed=sum(subset), observed=len(subset))
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('rx', type=Path)
    parser.add_argument('--tx', type=Path)
    parser.add_argument('--hz', type=int, choices=(16, 32), default=16)
    parser.add_argument('--channels', nargs=2, type=int, default=(0, 36), metavar=('LOW', 'HIGH'))
    args = parser.parse_args()
    low, high = args.channels
    if not 0 <= low <= high <= 36:
        parser.error('Require 0 <= LOW <= HIGH <= 36')
    interval_us = 1_000_000 // args.hz
    rx = receive(args.rx, interval_us)
    counts = Counter(v[2] for v in rx.values())
    report = dict(hz=args.hz, observed=len(rx), missing_indices=max(rx) - min(rx) + 1 - len(rx),
                  outcomes=dict(no_done=counts[0], bad_crc=counts[1], ok=counts[3]),
                  cycle_channels=[low, high],
                  cycles_us={p: cycle(rx, low, high, p, interval_us) for p in (101400, 102400, 103400)})
    if args.tx:
        report['delivery'] = delivery(rx, transmit(args.tx))
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    main()
