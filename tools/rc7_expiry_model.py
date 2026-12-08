#!/usr/bin/env python3
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""Bounded RC7 delivery model. All bit positions represent successive 62.5 ms events.

Run with no arguments for a synthetic proof. With --run, also reconcile both
T096 expiry counters against captured polling intervals. If accepted-pairs.jsonl
is present, report consecutive device-timed pair gaps at 750 ms and one second.
Raw device logs and per-run outputs stay local.
"""
import argparse
from collections import Counter
from dataclasses import dataclass
import json
from pathlib import Path

FRAME_US = 62_500
HOLD_US = 750_000
FRAMES = HOLD_US // FRAME_US
ALL = (1 << FRAMES) - 1


def rotate(mask, slots):
    return ((mask << slots) | (mask >> (FRAMES - slots))) & ALL


@dataclass(frozen=True)
class Window:
    # Periodic steady-state input masks. Two slots refer to originals by
    # event lag, standing in for a successful full tuple match on one train.
    original_rf: int = ALL
    source_and_path: int = ALL
    selected_bank: int = ALL
    tx_projection: int = ALL
    forwarding_age: int = ALL
    receiver_rf: int = ALL
    original_admitted: int = ALL
    carrier_queued: int = ALL
    carrier_authenticated: int = ALL
    pending_tuple_retained: int = ALL
    grant_live_at_completion: int = ALL
    fit_and_discipline: int = ALL


def commits(w, lags=(1, 2)):
    eligible = (w.original_rf & w.source_and_path & w.selected_bank &
                w.tx_projection & w.forwarding_age & w.receiver_rf & w.original_admitted)
    referenced = rotate(eligible, lags[0]) | rotate(eligible, lags[1])
    return (referenced & w.carrier_queued & w.carrier_authenticated & w.receiver_rf &
            w.pending_tuple_retained & w.grant_live_at_completion & w.fit_and_discipline)


def worst_gap(mask):
    events = [i for i in range(FRAMES) if mask & (1 << i)]
    if not events:
        return None
    return FRAME_US * max(b - a for a, b in zip(events, events[1:] + [events[0] + FRAMES]))


def polling_witness(mask):
    # Independent, event-by-event receiver. Start at a committed update and
    # poll before handling a correction arriving exactly at the deadline.
    if not mask:
        return True
    first = (mask & -mask).bit_length() - 1
    last = first * FRAME_US
    for event in range(first + 1, first + FRAMES + 1):
        now = event * FRAME_US
        if now - last >= HOLD_US:
            return True
        if mask & (1 << (event % FRAMES)):
            last = now
    return False


@dataclass(frozen=True)
class Pair:
    """One physically captured two-step original, in a single timer epoch."""
    rx_us: int = 200_000
    tx_us: int = 300_000
    verified_us: int = 360_000
    queued_us: int = 390_000
    carrier_us: int = 400_000
    owner_us: int = 407_000
    prior_commit_us: int = 10_000
    inherited_us: int = 150_000
    grant_until_us: int = 1_000_000
    context_until_us: int = 1_000_000
    rate_installed_us: int = 190_000

    def classify(self):
        # Times are converted to a common, ideal clock solely in this
        # synthetic example. Hardware joins require same-domain tuples.
        if not self.rate_installed_us < self.rx_us < self.tx_us < self.verified_us:
            return 'no causal deferred interval'
        if self.verified_us - self.tx_us >= 250_000:
            return 'deferred window expired'
        if self.inherited_us + self.verified_us - self.rx_us >= 500_000:
            return 'upstream forwarding age'
        if self.verified_us >= self.grant_until_us:
            return 'signed source expired before verification'
        if self.queued_us < self.verified_us or self.carrier_us < self.queued_us or self.owner_us < self.carrier_us:
            return 'no causally available carrier'
        if self.queued_us-self.tx_us >= 250_000 or self.inherited_us+self.queued_us-self.rx_us >= 500_000:
            return 'deferred correction expired before carrier upload'
        if self.queued_us >= self.grant_until_us:
            return 'signed source expired before upload'
        if self.owner_us - self.tx_us >= 500_000:
            return 'downstream original history expired'
        if self.owner_us >= self.context_until_us:
            return 'admission expired at worker'
        if self.owner_us >= self.grant_until_us:
            return 'signed original expired at worker'
        if self.owner_us - self.prior_commit_us >= HOLD_US:
            return 'previous discipline expired before eligible worker commit'
        return 'eligible before deadline'


def timing_cases():
    from dataclasses import replace
    base = Pair()
    variants = {
        'healthy': ({}, 'eligible before deadline'),
        'no prior rate': ({'rate_installed_us':200_000}, 'no causal deferred interval'),
        'TX before RX': ({'rx_us':310_000}, 'no causal deferred interval'),
        'late verification': ({'verified_us':550_000}, 'deferred window expired'),
        'cumulative forwarding age': ({'inherited_us':340_000}, 'upstream forwarding age'),
        'early grant end': ({'grant_until_us':360_000}, 'signed source expired before verification'),
        'missed upload': ({'carrier_us':350_000}, 'no causally available carrier'),
        'late upload': ({'queued_us':550_000,'carrier_us':551_000,'owner_us':560_000},
                        'deferred correction expired before carrier upload'),
        'source expires during upload wait': ({'grant_until_us':390_000}, 'signed source expired before upload'),
        'old original at worker': ({'owner_us':800_000}, 'downstream original history expired'),
        'admission equality': ({'context_until_us':407_000}, 'admission expired at worker'),
        'source equality': ({'grant_until_us':407_000}, 'signed original expired at worker'),
        'worker at local deadline': ({'carrier_us':400_000,'owner_us':760_000},
                                     'previous discipline expired before eligible worker commit'),
        'worker one us earlier': ({'carrier_us':400_000,'owner_us':759_999},
                                    'eligible before deadline'),
    }
    result = {}
    for label,(changes,expected) in variants.items():
        result[label] = replace(base, **changes).classify()
        assert result[label] == expected
    return result


def w12_carrier_age_cases():
    """Lower bounds for one RC1 original later carried to an RC2 relay."""
    cases = {}
    for name, lag, inherited, worker_delay, expected in (
            ('two_events', 2, 125_000, 0, (True, True)),
            ('capture_boundary', 4, 0, 0, (True, True)),
            ('one_us_after_capture_boundary', 4, 0, 1, (False, True)),
            ('forwarding_boundary', 3, 312_500, 0, (True, False)),
            ('seven_events', 7, 125_000, 0, (False, False))):
        elapsed = lag * FRAME_US + worker_delay
        # Rc7Client::matched_original checks the original capture even if
        # the follow-up itself has a fresh RF stamp. Rc7RelayEstimate also
        # charges the original's inherited age before forwarding.
        capture_ok = elapsed <= 250_000
        forward_ok = inherited + elapsed < 500_000
        assert (capture_ok, forward_ok) == expected
        cases[name] = dict(event_lag=lag, original_age_us=elapsed,
                           inherited_plus_elapsed_us=inherited + elapsed,
                           within_capture_age=capture_ok, within_forwarding_age=forward_ok)
    return cases


def proof():
    failures = {}
    for mask in range(ALL + 1):
        gap = worst_gap(mask)
        failures[mask] = gap is None or gap >= HOLD_US
        assert polling_witness(mask) == failures[mask]
    witnesses = {}
    for name in Window.__dataclass_fields__:
        w = Window(**{name: 0})
        assert commits(w) == 0 and commits(Window()) == ALL
        witnesses[name] = 'no eligible commit within 750 ms'
    # Enumerate every 12-event receiver pattern. The independent matcher
    # searches an actual history of observed originals for each carrier.
    cohorts = {}
    for lags in ((1, 2), (2, 3)):
        counts = Counter()
        for mask in range(ALL + 1):
            slots = {i for i in range(-max(lags), FRAMES) if mask & (1 << (i % FRAMES))}
            oracle = sum(1 << i for i in range(FRAMES) if i in slots and
                         any(i - lag in slots for lag in lags))
            found = commits(Window(receiver_rf=mask), lags)
            assert oracle == found
            counts['expiry_possible' if failures[found] else 'strictly_before_deadline'] += 1
        cohorts[str(lags)] = counts
    # Eight successful radio receipts and four disciplined pairs in either
    # 24-frame trace. Alter only their ordering. Show that equal totals
    # cannot determine deadline safety. Each pair has an actual original
    # one event before the carrier; no implied receipts.
    def schedule(pairs):
        rx = sorted(v for i in pairs for v in (i-1,i))
        return dict(received=rx, commits=pairs, max_gap_us=max(
            b-a for a,b in zip(pairs,pairs[1:]+[pairs[0]+24]))*FRAME_US)
    even, burst = schedule([2,8,14,20]), schedule([2,4,6,8])
    assert even['max_gap_us'] < HOLD_US <= burst['max_gap_us']
    examples = {}
    for step in (2,3,4):
        mask = sum(1<<i for i in range(0,FRAMES,step))
        examples[str(step)] = {str(lag):worst_gap(commits(Window(receiver_rf=mask),lag))
                              for lag in ((1,2),(2,3))}
    return dict(period_us=FRAME_US, hold_us=HOLD_US, timer_masks=len(failures),
                matcher_masks_per_policy=len(failures), delivery_gates=witnesses,
                pattern_counts=cohorts, uniform_reception_max_gap_us=examples,
                equal_counter_witnesses=[even,burst], deadline_cases=timing_cases(),
                w12_carrier_age_cases=w12_carrier_age_cases(),
                assumptions='Single live train and periodic masks. Conditional on timely polls and constant processing delay. Add the range of worker latency to the maximum commit gap for a sufficient jitter bound. A reset, pre-acquisition, context change or arbitrary blackout requires separate treatment.')


def matched_pair_gaps(records):
    """Measure complete accepted-pair intervals on each T096's 16 MHz clock."""
    devices = {}
    previous = {}
    seen_through = {}
    for row in records:
        unit, trace = row['unit'], row['data']
        totals = devices.setdefault(unit, dict(
            pairs=0, complete_intervals=0, gaps_at_least_hold=0, gaps_at_least_one_second=0,
            max_gap_ticks=None, covered_ticks=0, discontinuities=0, unsupported_rows=0,
        ))
        if trace.get('schema') != 3 or trace.get('result') != 0:
            totals['unsupported_rows'] += 1
            previous.pop(unit, None)
            continue
        for sequence, serial, _, _, completed, _, _, epoch, resets in trace['records']:
            journal = (unit, trace['source'], trace['boot'])
            if sequence <= seen_through.get(journal, -1):
                continue
            seen_through[journal] = sequence
            scope = (journal, epoch, resets)
            last = previous.get(unit)
            totals['pairs'] += 1
            previous[unit] = (scope, serial, completed)
            if last is None:
                continue
            # The audit ring also holds other record types. The pair serial,
            # not the ring sequence, proves two accepted pairs are consecutive.
            if scope != last[0] or serial != last[1] + 1 or completed <= last[2]:
                totals['discontinuities'] += 1
                continue
            gap = completed - last[2]
            totals['complete_intervals'] += 1
            totals['covered_ticks'] += gap
            totals['gaps_at_least_hold'] += gap >= HOLD_US * 16
            totals['gaps_at_least_one_second'] += gap >= 16_000_000
            totals['max_gap_ticks'] = max(totals['max_gap_ticks'] or 0, gap)
    return dict(
        devices=devices, ticks_per_us=16, hold_us=HOLD_US,
        limits='Intervals cover the accepted-pair trace. Expiry counters cover their own poll span. '
               'A matched pair precedes the fit and can still be refused for discipline.',
    )


def reconcile(folder):
    rows = [json.loads(line) for line in (folder/'chain.jsonl').read_text().splitlines()]
    ledger = []
    for unit in ('TC-02','TC-04'):
        for a,b in zip(rows, rows[1:]):
            p,q = (r['precision'][unit] for r in (a,b))
            first,last = p['holdover_expiries'],q['holdover_expiries']
            if p['boot'] != q['boot'] or last < first:
                ledger.append(dict(unit=unit, observation='counter discontinuity', start=a['time'],end=b['time']))
                continue
            if last == first:
                continue
            before,after = (r['relay'][unit] for r in (a,b))
            rx = [y-x for x,y in zip(p['rx_capture'],q['rx_capture'])]
            for ordinal in range(first+1,last+1):
                ledger.append(dict(unit=unit, boot=p['boot'], ordinal=ordinal, start=a['time'],
                    end=b['time'], hold_us_at_polls=[v.get('experimental_hold_us') for v in (before,after)],
                    interval_expiries=last-first, interval_rx_completed=rx[1],
                    interval_rx_no_done=rx[3], interval_rx_bad_crc=rx[5],
                    interval_train_changed=before['train']!=after['train'],
                    interval_pair_counter_change=q['accepted']-p['accepted'],
                    observation='counter increment; sub-interval causal sequence unresolved'))
    # A boot/generation/sequence identifies a frozen eight-event radio capsule.
    # It can predate an entire run. Attribute it only to its own generation.
    capsules = {}
    for row in rows:
        for unit, selector in row.get('selectors', {}).items():
            c = selector.get('rx_loss_capsule') if isinstance(selector, dict) else None
            if c:
                key = (unit, selector['boot'], c['generation'], c['sequence'])
                if key in capsules and capsules[key] != c:
                    raise ValueError('Inconsistent immutable RX loss capsule')
                capsules[key] = c
    # Expiry events contain a boot-scoped ordinal and the actual elapsed
    # interval. Delivery details follow synchronously in sequence order.
    ordinal_counts = Counter((e['unit'],e['boot'],e['ordinal']) for e in ledger if 'ordinal' in e)
    indexes = {(e['unit'],e['boot'],e['ordinal']):e for e in ledger if 'ordinal' in e
               and ordinal_counts[e['unit'],e['boot'],e['ordinal']] == 1}
    events = {}
    for name in ('phase-events.jsonl','acquisition-events.jsonl'):
        file = folder/name
        if file.exists():
            for line in file.read_text().splitlines():
                row = json.loads(line)
                e = row['data']
                if e.get('found'):
                    events[row['unit'],e['boot'],e['sequence']] = e
    for (unit,boot,seq), e in events.items():
        if e['kind'] != 19 or (unit,boot,e['detail']) not in indexes:
            continue
        entry = indexes[unit,boot,e['detail']]
        entry.update(observation='timed owner expiry', local_elapsed_us=e['a'])
        details = {}
        for d in range(1,19):
            item = events.get((unit,boot,seq+d))
            if item and (item['kind'],item['result'],item['detail'])==(30,1,d):
                details[d]=item
        if 6 in details:
            delta=details[6]['b']-details[6]['a']
            entry['selected_parent_receipts_since_discipline']=delta
            if delta == 0:
                entry['observed_failure']='no selected-parent receipt'
        if 12 in details:
            entry['completed_since_discipline']=details[12]['a']-details[12]['b']
    pair_trace = folder / 'accepted-pairs.jsonl'
    gaps = None
    if pair_trace.is_file():
        with pair_trace.open() as stream:
            gaps = matched_pair_gaps(json.loads(line) for line in stream)
    return dict(run=folder.name, counts=Counter(e['unit'] for e in ledger if 'ordinal' in e),
                matched_pair_gaps=gaps,
                timed_events=sum('local_elapsed_us' in e for e in ledger),
                capture_capsules=[dict(unit=k[0],boot=k[1],capsule=c) for k,c in capsules.items()],
                ledger=ledger)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--run', type=Path, action='append', default=[])
    args=parser.parse_args()
    print(json.dumps(dict(model=proof(), runs=[reconcile(folder) for folder in args.run]), indent=2))
