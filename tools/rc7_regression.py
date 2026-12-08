#!/usr/bin/env python3
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""Compare two completed RC3/RC4 bench measurements over their observed counter spans."""
import argparse
from collections import Counter, defaultdict
import json
import math
from pathlib import Path


def percentile(values, q):
    if values:
        return sorted(values)[math.ceil(q * len(values)) - 1]
    return None


def read_rows(path):
    with path.open() as stream:
        return [json.loads(line) for line in stream]


def receiver_metrics(rows, unit):
    precision = [row['precision'][unit] for row in rows]
    if len({(p['boot'], p['source']) for p in precision}) != 1:
        raise ValueError(f'{unit} image or boot changed')
    for previous, current in zip(precision, precision[1:]):
        if (current['at_us'] <= previous['at_us'] or
                current['holdover_expiries'] < previous['holdover_expiries']):
            raise ValueError(f'{unit} clock or expiry counter discontinuity')

    first, last = precision[0], precision[-1]
    seconds = (last['at_us'] - first['at_us']) / 1e6
    expiries = last['holdover_expiries'] - first['holdover_expiries']
    network = [row['network'][unit] for row in rows]
    return {
        'source': first['source'],
        'boot': first['boot'],
        'seconds': seconds,
        'expiries': expiries,
        'expiries_per_min': expiries * 60 / seconds,
        'valid_ble_polls': sum(n['follower_clock_valid'] and n['time_source'] == 'BLE' for n in network),
        'hold_limits_us': dict(Counter(row['relay'][unit]['experimental_hold_us'] for row in rows)),
        'fit_rms_p95_ns': percentile([p['rms_ns'] for p in precision if p['rms_valid']], .95),
    }


def watch_freshness(folder, chain):
    """Measure sampled availability on the endpoint's common 20 MHz counter."""
    shadow = folder / 'watch-shadow.jsonl'
    if not shadow.is_file():
        return None
    rows = read_rows(shadow)
    if len(rows) < 2 or any('request_us' not in row or 'boot' not in row for row in rows):
        return None
    requests = [row['request_us'] for row in rows]
    spacing = [b - a for a, b in zip(requests, requests[1:])]
    if min(spacing) <= 0 or len({row['boot'] for row in rows}) != 1:
        raise ValueError('Watch request timer or boot discontinuity')
    # Read the independently attested route from this run. Never pin mesh IDs.
    fields = ('parent', 'parent_boot', 'root', 'root_boot', 'source_epoch', 'depth')
    paths = [row['watch_endpoint'] for row in chain if row.get('watch_online') and row.get('four_nodes')]
    first_path = folder / 'first-full-lineage.json'
    if first_path.is_file():
        admission = json.loads(first_path.read_text())
        if isinstance(admission, dict) and 'watch_path' in admission:
            paths.append(admission['watch_path'])
    scopes = {tuple(path[field] for field in fields) for path in paths}
    counts = Counter()
    episodes = 0
    previous_live = None
    clocks = []
    for row in rows:
        sample = row['data']
        if not sample or not 0 <= row['request_us'] - sample['sampled_us'] < 500000:
            counts['missing_or_stale'] += 1
            continue
        ble, path, tick = sample['ble'], sample['ble_lineage'], sample['tick']
        scope = tuple(path[field] for field in fields)
        live = (scope in scopes and path['depth_known'] and path['depth'] == 4 and
                ble['authenticated'] and ble['eligible'] and ble['map_valid'] and
                0 < ble['observation_id'] <= tick and 0 < ble['available_tick'] <= tick < ble['until_tick'] and
                tick - ble['available_tick'] < 750000 * 20)
        counts['live' if live else 'unavailable'] += 1
        if not live and previous_live is not False:
            episodes += 1
        previous_live = live
        clocks.append(sample['clock'])
    seconds = (requests[-1] - requests[0]) / 1e6
    result = dict(samples=len(rows), classes=dict(counts), seconds=seconds,
                  observed_unavailable_episodes=episodes, observed_episodes_per_min=episodes * 60 / seconds,
                  max_observer_spacing_ms=max(spacing) / 1000)
    if clocks and 'holdover_entries' in clocks[0] and 'holdover_entries' in clocks[-1]:
        result['common_clock_hold_entries'] = clocks[-1]['holdover_entries'] - clocks[0]['holdover_entries']
    return result


def metrics(folder):
    receipt = json.loads((folder / 'receipt.json').read_text())
    rows = read_rows(folder / 'chain.jsonl')
    if (len(rows) < 2 or not receipt.get('finished') or
            receipt['status'] not in ('COMPLETE', 'REPEATED_LOSS_RETAINED') or
            receipt['chain_samples'] != len(rows)):
        raise ValueError(f'Incomplete measurement or missing chain records in {folder}')
    result = {
        'label': folder.name,
        'owner_status': receipt['status'],
        'polls': len(rows),
        'fully_attested_polls': receipt['correct_chain_samples'],
        'route': receipt.get('route', receipt.get('route_order')),
        'devices': {unit: receiver_metrics(rows, unit) for unit in ('TC-02', 'TC-04')},
    }
    if 'watch_online' in rows[0] or 'TW-1' in (result['route'] or []):
        if any('watch_online' not in row for row in rows):
            raise ValueError(f'Missing T-watch observations in {folder}')
        first_losses = rows[0]['watch'].get('peer_losses')
        last_losses = rows[-1]['watch'].get('peer_losses')
        loss_delta = None
        if first_losses is not None and last_losses is not None:
            loss_delta = int(last_losses) - int(first_losses)
        result['watch'] = {
            'online_polls': sum(bool(row['watch_online']) for row in rows),
            'full_chain_polls': sum(bool(row['four_nodes'] and row['watch_online']) for row in rows),
            'loss_counter_delta': loss_delta,
            'explicit_lineage_reads': sum(bool(row['watch_lineage']) for row in rows),
            'freshness': watch_freshness(folder, rows),
        }
    for name in ('shadow.jsonl', 'preceding-pps.jsonl'):
        if (folder / name).is_file():
            samples = read_rows(folder / name)
            phases = [abs(p['phase_ns']) for p in samples if p.get('map_valid') and p.get('phase_ns') is not None]
            result['TC-04_PPS'] = {
                'edges': len(samples),
                'eligible': len(phases),
                'p95_absolute_phase_ns': percentile(phases, .95),
                'p99_absolute_phase_ns': percentile(phases, .99),
                'absolute_error_records': sum(p.get('absolute_error_ns') is not None for p in samples),
            }
            break
    if (folder / 'phase-on-air.jsonl').is_file():
        phases = defaultdict(list)
        for _, phase, scope in read_rows(folder / 'phase-on-air.jsonl'):
            phases[tuple(scope[:5])].append(phase)
        result['observed_phase_ms'] = [
            dict(scope=scope, min=min(values), max=max(values), matches=len(values))
            for scope, values in phases.items()
        ]
    return result


def compare(baseline, candidate, expected_sources=None):
    old, new = metrics(baseline), metrics(candidate)
    if not old['route'] or not new['route'] or old['route'] != new['route'][:len(old['route'])]:
        raise ValueError('Different upstream route')
    expected_sources = expected_sources or {}
    for unit, digest in expected_sources.items():
        if unit not in old['devices'] or len(digest) != 64 or any(c not in '0123456789abcdef' for c in digest):
            raise ValueError(f'Invalid receiver or source SHA-256 for {unit}')
    checks = {}
    for unit, reference in old['devices'].items():
        observed = new['devices'][unit]
        checks[unit] = {
            'at_least_baseline_exposure': observed['seconds'] >= reference['seconds'],
            'expiry_rate': observed['expiries_per_min'] <= reference['expiries_per_min'],
            'sampled_ble_availability': (observed['valid_ble_polls'] * old['polls'] >=
                                         reference['valid_ble_polls'] * new['polls']),
            'deep_hold_in_every_poll': set(observed['hold_limits_us']) == {750000},
            'same_receiver_image': observed['source'] == reference['source'],
        }
        if unit in expected_sources:
            observed['same_receiver_image'] = checks[unit].pop('same_receiver_image')
            observed['expected_source'] = expected_sources[unit]
            checks[unit]['matches_expected_source'] = observed['source'] == expected_sources[unit]
    if 'watch' in new:
        watch = new['watch']
        fresh = watch['freshness']
        reference = old['devices']['TC-04']
        checks['watch'] = {'usable_endpoint_observations': fresh is not None}
        if fresh is not None:
            checks['watch'].update(
                at_least_baseline_exposure=fresh['seconds'] >= reference['seconds'],
                sampled_outage_rate=fresh['observed_episodes_per_min'] <= reference['expiries_per_min'],
                sampled_ble_availability=(fresh['classes'].get('live', 0) * old['polls'] >=
                                          reference['valid_ble_polls'] * fresh['samples']),
                full_route_and_display=(watch['full_chain_polls'] * old['polls'] >=
                                        old['fully_attested_polls'] * new['polls']),
            )
    return {
        'baseline': old, 'candidate': new, 'checks': checks,
        'limits': ('Observed regression screen. Phase ranges, sample size and workload limit inference. '
                   'Fit residuals, GNSS PPS phase and service expiry have different denominators. '
                   'T096 counters cover sub-poll expiries. Watch polls can miss transitions. Common-clock '
                   'hold entries include short authority withdrawals and have a different meaning.'),
    }


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('baseline', type=Path)
    parser.add_argument('candidate', type=Path)
    parser.add_argument('--expected-source', nargs=2, action='append', default=[],
                        metavar=('UNIT', 'SHA256'), help='Pin an intentionally changed receiver to its reviewed build')
    parser.add_argument('--check', action='store_true',
                        help='Exit with status 1 when a receiver or a sampled RC4 watch endpoint misses a target')
    args = parser.parse_args()
    expected_sources = dict(args.expected_source)
    if len(expected_sources) != len(args.expected_source):
        parser.error('Specify each receiver only once')
    report = compare(args.baseline, args.candidate, expected_sources)
    print(json.dumps(report, indent=2))
    if args.check and not all(all(checks.values()) for checks in report['checks'].values()):
        raise SystemExit(1)
