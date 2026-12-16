#!/usr/bin/env python3
"""Offline HV4 TX and paired raw BLE ADDRESS analysis. MIT, Jonathan Yantis, 2026."""
import argparse
import json
import statistics as st
from collections import Counter
from pathlib import Path

from paired_shadow import index, load, metrics

SECOND = 1_000_000_000


def rows(path):
    with path.open() as stream:
        return list(map(json.loads, stream))


def correction(utc, delta):
    # The GM subtracts an integral number of seconds before tick rounding.
    return ((utc + delta) * 2 + 62) // 125 * 125 // 2


def transmitter(records, residual):
    if not records or not 0 <= residual <= 10000:
        raise ValueError('Need a TX stream and configured residual')
    first = records[0]
    by_pub = {}
    previous = first['seq'] - 1
    epoch = None
    last_tick = 0
    last_pub = 0
    gaps = 0
    phases = []
    for r in records:
        if r['seq'] <= previous or r['train'] != first['train'] or r['pub'] in by_pub:
            raise ValueError('Reversed, duplicate or mixed train')
        gaps += r['seq'] - previous - 1
        previous = r['seq']
        adjustment = r.get('adjust_ns', 0)
        wire = correction(r['utc'], residual + adjustment)
        if epoch is None:
            epoch = wire - r['wire']
        if (wire - r['wire'] != epoch or epoch % SECOND or abs(adjustment) > 500 or
                not 0 <= r['cookie'] < 2**28 or not last_tick < r['tick'] or
                not last_pub < r['pub'] or not 0 <= r['channel'] <= 36):
            raise ValueError('Correction mismatch')
        last_tick, last_pub = r['tick'], r['pub']
        slots = (r['cookie'] - first['cookie']) & 0x0fffffff
        if r['tick'] - first['tick'] >= 0x10000000 * 6250:
            raise ValueError('Trace exceeds one Bluetooth clock cycle')
        phases.append((r['tick'] - first['tick'] - slots * 6250) * 50)
        by_pub[r['pub']] = (r, wire)
    # Arbitrary timer origin. Center once per train for scatter analysis only.
    center = st.mean(phases)
    return by_pub, dict(zip(by_pub, (x-center for x in phases))), gaps


def receiver(edges, audit, identity, boot, tx):
    who, valid, counts = index(edges, identity, boot, 250)
    ticks = {}
    for edge in edges:
        second, fraction = divmod(edge['rmc_utc_us'], 1_000_000)
        if second in valid and not fraction and edge['reference_fix'] and edge['reference_pps'] and not (
                edge['association'] or edge.get('reference_hold')):
            if second in ticks:
                raise ValueError('Duplicate reference second')
            ticks[second] = edge['edge_tick']
    if len(ticks) != len(valid):
        raise ValueError('Inconsistent reference seconds')
    matched = {}
    excluded = Counter()
    for r in audit:
        if any(r[k] != edges[0][k] for k in ('silicon', 'source', 'boot')):
            raise ValueError('Mixed witness sessions')
        if r['kind'] != 3:
            continue
        pub = r['publication']
        if r['peer_boot'] != boot or r['root_boot'] != boot or pub not in tx:
            excluded['outside_trace'] += 1
            continue
        a, wire = tx[pub]
        if (r['event'], r['channel'], r['train'], r['ns']) != (
                a['event'], a['channel'], a['train'], a['wire']):
            raise ValueError('Radio tuple mismatch')
        if pub in matched:
            raise ValueError('Duplicate matched event')
        sec = wire // SECOND
        if sec not in valid or sec+1 not in valid:
            excluded['missing_pps_pair'] += 1
            continue
        key, epoch, _ = valid[sec]
        if (valid[sec+1][:2] != (key, epoch) or epoch != r['epoch'] or
                key[1:4] != (r['root_epoch'], r['peer_epoch'], r['train'])):
            excluded['scope_change'] += 1
            continue
        lo, hi = ticks[sec], ticks[sec+1]
        if not lo <= r['tick'] < hi or abs(hi-lo-16_000_000) > 16_000:
            excluded['outside_pps'] += 1
            continue
        rx = (r['tick']-lo)*SECOND/(hi-lo)
        phase = wire % SECOND + key[4] - rx
        matched[pub] = phase
    return who, matched, dict(shadow=counts, audit_rows=len(audit), matched=len(matched),
                              excluded=dict(excluded))


def report(trace, residual, first, second, identity, boot):
    tx, phase, gaps = transmitter(trace, residual)
    a, x, left = receiver(*first, identity, boot, tx)
    b, y, right = receiver(*second, identity, boot, tx)
    if a == b or identity in (a, b):
        raise ValueError('Require separate receivers and root')
    keys = sorted(x.keys() & y.keys())
    if len(keys) < 3:
        raise ValueError('Insufficient shared radio matches')
    common = [(x[k]+y[k])/2 for k in keys]
    # Compare the unfiltered estimate on the identical raw receptions. This
    # cannot predict how a different signal would train the receiver servo.
    original = [v + (correction(tx[k][0]['utc'], residual)-tx[k][1])
                for k, v in zip(keys, common)]
    error = [phase[k] for k in keys]

    def corr(values):
        if not st.pstdev(values) or not st.pstdev(error):
            return None
        mean = st.mean(values)
        centered = [x-mean for x in values]
        return st.mean(x*y for x,y in zip(centered,error))/(st.pstdev(values)*st.pstdev(error))

    return dict(tx_rows=len(trace), missing_sequences=gaps, first=left, second=right,
                first_ns=metrics([x[k] for k in keys]), second_ns=metrics([y[k] for k in keys]),
                midpoint=metrics(common), difference=metrics([x[k]-y[k] for k in keys]),
                controller=metrics(error), unfiltered_replay=metrics(original),
                correlation=corr(common), unfiltered_correlation=corr(original))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('trace', type=Path)
    parser.add_argument('residual', type=int)
    parser.add_argument('first', type=Path)
    parser.add_argument('second', type=Path)
    parser.add_argument('identity')
    parser.add_argument('boot')
    args = parser.parse_args()
    def witness(folder):
        return load(folder/'edges.jsonl'), rows(folder/'audit.jsonl')
    print(json.dumps(report(rows(args.trace), args.residual, witness(args.first),
                            witness(args.second), args.identity, args.boot), indent=2))
