"""Compare raw LR62 PPS shadow with the causal four-to-five SYNC fit, offline only.

Read one receiver's lora-diag and shadow JSON objects, one per line in
capture order. Include acquisition and pass the first scored PPS second.
Only an already delivered, authenticated map can be compared. No PPS value
feeds the radio fit. Results are relative phase, not UTC qualification.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import argparse
from collections import Counter, deque
import json
from pathlib import Path
from statistics import linear_regression, mean, pstdev

from lora_calibration import phase, score

HZ = 16_000_000
DELAY = 102_500_000
HOLD = 120 * HZ


def predict(history, tick):
    """Extrapolate a small residual around the nominal 62.5 ns tick."""
    # A delivered fourth-pair map must also pass the early acquisition
    # check. Use only the previous three anchors to predict the fourth.
    if len(history) not in (4, 5):
        return None
    t, label = history[-1]
    if not 0 <= tick - t < HOLD:
        return None
    # Difference integers before converting to float to preserve sub-us bits.
    x = [(i - t) / HZ for i, _ in history]
    y = [ns - label - (i - t) * 62.5 for i, ns in history]
    if len(history) == 4 and abs(linear_regression(x[:-1], y[:-1]).intercept) >= 10_000:
        return None
    rate, offset = linear_regression(x, y)
    if abs(rate) > 100_000 or abs(offset) > 1_000_000:
        return None
    elapsed = tick - t
    return label + DELAY + round(offset + elapsed * 62.5 + rate * elapsed / HZ)


def metrics(values):
    summary = score(values)
    if values:
        summary.update(mean_ns=mean(values), sd_ns=pstdev(values))
    return summary


def compare(rows, tx_boot, start, seconds=600, *, live=False):
    if start <= 0 or seconds <= 0:
        raise ValueError('Expected a positive start second and duration')
    scope = unit = None
    last = 0
    history = deque(maxlen=5)
    fits = {}
    excluded = Counter()
    seen = set()
    raw, candidate, measured, residual = [], [], [], []
    for r in rows:
        if not (r.get('diag') or r.get('found')):
            continue
        identity = (r['boot'], r['source'])
        if unit is None:
            unit = identity
        if unit != identity:
            raise ValueError('Separate receiver boots and firmware')
        if r.get('diag'):
            if (r['transmitter'] or r['error'] or r['fault'] or r['result'] or
                    (r['schedule'], r['precision_sf'], r['coding_rate_denominator'],
                     r['event_delay_ns']) != (12, 8, 5, 0)):
                raise ValueError('Expected healthy uncorrected LR62 receiver')
            n = r['accepted']
            if not n or not r['event_tick']:
                continue
            key = (r['emitter'], r['emitter_boot'], r['source_epoch'],
                   r['stream'], r['capture_epoch'])
            if scope is None:
                scope = key
            if key != scope or key[1] != tx_boot or not key[-1]:
                raise ValueError('Separate TX, stream, source and capture epochs')
            pair = r['event_tick'], r['event_ns']
            if n == last:
                if history[-1] != pair:
                    raise ValueError('Inconsistent label for the same accepted pair')
                continue
            if n < last or (history and (pair[0] <= history[-1][0] or pair[1] <= history[-1][1])):
                raise ValueError('Regressing radio observations')
            if n != last + 1 or (history and pair[0] - history[-1][0] >= HOLD):
                history.clear()
            history.append(pair)
            last = n
            fits[n] = tuple(history)
            continue
        sec, subsec = divmod(r['rmc_utc_us'], 1_000_000)
        if not start <= sec < start + seconds:
            continue
        if not (r['enabled'] and not r['result'] and r['reference_seen'] and
                r['reference_fix'] and r['reference_pps'] and not r['reference_hold']
                and r['association'] in (0, 1) and not subsec
                and 0 <= r['rmc_at_us'] - r['arrival_us'] <= 500_000):
            excluded['invalid_reference'] += 1
            continue
        if sec in seen:
            raise ValueError('Duplicate positioned PPS second')
        seen.add(sec)
        if (not scope or not r['map_valid'] or r['input'] != 'LORA' or r['reason']
                or r['applied_lora_delay_ns'] != (DELAY if live else 0)
                or r['applied_phase_correction_ns']
                or (r['parent'], r['parent_boot'], r['root_epoch'], r['edge_epoch'])
                != (*scope[:3], scope[-1])):
            excluded['invalid_map'] += 1
            continue
        points = fits.get(r['accepted'], ())
        if not points or not points[-1][0] <= r['discipline_tick'] <= r['activation_tick'] <= r['edge_tick']:
            excluded['missing_anchor'] += 1
            continue
        # Four points from a truncated capture cannot stand in for a
        # rolling five-anchor map. Preserve historical replay populations.
        early = live and r['accepted'] == 4
        ns = predict(points, r['edge_tick']) if len(points) == 5 or early else None
        if ns is None:
            excluded['fit_unavailable'] += 1
            continue
        if live:
            if (phase(r['uncorrected_phase_ns'] + DELAY, True) != r['phase_ns']
                    or phase(r['utc_ns'], True) != r['phase_ns']):
                raise ValueError('Inconsistent LR62 shadow correction')
            measured.append(r['phase_ns'])
            residual.append(r['utc_ns'] - ns)
        raw.append(r['uncorrected_phase_ns'] if live else r['phase_ns'])
        candidate.append(phase(ns - sec * 1_000_000_000, True))
    report = dict(expected=seconds, positioned=len(seen), missing_or_invalid=seconds-len(seen),
                excluded_observations=dict(excluded), paired=len(raw), raw=metrics(raw),
                fixed_delay=metrics([phase(v + DELAY, True) for v in raw]),
                five_sync=metrics(candidate))
    if live:
        # Same delivered map with its fixed correction removed is not a
        # counterfactual for the older discipline. Report it separately.
        report['live_shadow'] = metrics(measured)
        report['live_minus_replay'] = metrics(residual)
        del report['fixed_delay']
    return report


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('input', type=Path)
    parser.add_argument('--tx-boot', required=True)
    parser.add_argument('--start', type=int, required=True)
    parser.add_argument('--seconds', type=int, default=600)
    parser.add_argument('--live', action='store_true',
                        help='score a corrected LR62 shadow against PPS and causal replay')
    args = parser.parse_args()
    with args.input.open() as lines:
        print(json.dumps(compare(map(json.loads, lines), args.tx_boot, args.start, args.seconds, live=args.live), indent=2))
