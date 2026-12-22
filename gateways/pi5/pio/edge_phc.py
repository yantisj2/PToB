"""Replay mailbox PIO edges in the Ethernet PHC timebase, offline.

Copyright (c) 2026 Jonathan Yantis. MIT.

Output is a timing diagnostic. The mailbox midpoint has unknown asymmetry.
No absolute calibration, time-source permission or UTC association is implied.
"""
import argparse
from collections import Counter, deque
import json
from statistics import median

from .capture import Parser
from .program import CLOCK_HZ_NOMINAL, TICK_CYCLES, TICK_NS

WINDOW = 80
FAST = 6
MARGIN_NS = 2_000_000
MAX_AGE_NS = 160_000_000


def _predict(points, floor):
    """Robust intercept at x=0. Keep the large integer origin out of floats."""
    n = len(points)
    origin = points[0][1]
    h = n // 2
    slope = median((v - y) / (u - x)
                   for (x, y), (u, v) in zip(points, points[h:]))
    corrected = [(y - origin) - slope * x for x, y in points]
    center = median(corrected)
    errors = [abs(v - center) for v in corrected]
    limit = max(floor, 4 * median(errors))
    keep = [(x, y - origin) for (x, y), e in zip(points, errors) if e <= limit]
    count = len(keep)
    if count * 5 < n * 3:
        return None
    sx = sum(x for x, y in keep)
    sy = sum(y for x, y in keep)
    xx = sum(x * x for x, y in keep)
    xy = sum(x * y for x, y in keep)
    return origin + round((sy * xx - sx * xy) / (count * xx - sx * sx))


def _marker(r):
    if not r.get('usable') or r.get('via') != 'mailbox':
        return None
    reads = [r.get(k) for k in ('phc0', 'phcp', 'phc1')]
    if any(not isinstance(v, (list, tuple)) or len(v) != 4 or
           any(type(i) is not int for i in v) or v[3] for v in reads):
        return None
    a, p, b = reads
    start, put, end = r['raw0'], r['rawp'], r['raw1']
    if not (0 < a[0] <= a[2] <= start < put <= p[0] <= p[2] <= end <= b[0] <= b[2]
            and 0 < a[1] <= p[1] <= b[1] and b[2] - a[0] < MARGIN_NS):
        return None
    x = r['tick'] * TICK_NS
    offsets = [value - (lo + hi) // 2 for lo, value, hi, _ in reads]
    if max(offsets) - min(offsets) > 50_000:
        return None
    return x, start + round((put - start) / 2) - x, median(offsets), r['segment']


class EdgeMap:
    """One context, with separate oscillator and PHC transfer timescales."""
    def __init__(self):
        self.history = deque(maxlen=WINDOW + 4)
        self.resets = Counter()

    def reset(self, reason):
        self.history.clear()
        self.resets[reason] += 1

    def observe(self, r):
        point = _marker(r)
        if point is None:
            self.reset('invalid marker')
            return
        if self.history:
            x, raw, phc, segment = self.history[-1]
            if segment != point[3] or not 0 < point[0] - x <= MAX_AGE_NS:
                self.reset('marker discontinuity')
            elif abs(raw - point[1]) > 50_000 or abs(phc - point[2]) > 50_000:
                self.reset('clock discontinuity')
        self.history.append(point)

    def estimate(self, edge):
        if edge.get('late') or edge.get('tick') is None:
            return dict(reason='unplaced or late edge')
        x = edge['tick'] * TICK_NS
        # A buffered edge can arrive after a more recent marker.
        past = [r for r in self.history if r[3] == edge['segment']
                and x - r[0] > MARGIN_NS][-WINDOW:]
        if len(past) < WINDOW:
            return dict(reason='warmup')
        age = x - past[-1][0]
        if age > MAX_AGE_NS:
            return dict(reason='stale markers')
        raw = _predict([(r[0] - x, r[1]) for r in past], 180)
        phc = _predict([(r[0] - x, r[2]) for r in past[-FAST:]], 100)
        if raw is None or phc is None:
            return dict(reason='insufficient inliers')
        return dict(reason=None, marker_age_ns=age, estimated_phc_ns=x + raw + phc)


def replay(lines):
    """Emit one diagnostic per parsed edge followed by a completeness record."""
    parser = Parser(keep=False)
    model = EdgeMap()
    cohort = status_at = prior_at = None
    reasons = Counter()
    counts = parser.out['counts']
    for line in lines:
        issues = counts['issues']
        event = parser.feed(line)
        if counts['issues'] != issues:
            model.reset('parser issue')
            cohort = None
        if not event:
            continue
        kind, r = event
        if kind == 'start':
            if (r.get('clock_hz_nominal'), r.get('tick_cycles'), r.get('marker_ms'),
                r.get('direct_requested')) != (CLOCK_HZ_NOMINAL, TICK_CYCLES, 100, False):
                raise ValueError('expected 100 ms mailbox capture with nominal RP1 timing')
        elif kind == 'status':
            current = r.get('cohort') if r.get('eligible') is True else None
            continuous = (cohort and current == cohort and
                          0 < r['raw_ns'] - status_at <= 2_000_000_000)
            if cohort and not continuous:
                model.reset('status change')
            prior_at = status_at if continuous else None
            cohort, status_at = current, r['raw_ns']
        elif kind in ('error', 'orphan', 'miss', 'end'):
            if kind != 'end':
                model.reset(kind)
            cohort = None
        elif kind in ('mark', 'edge'):
            now = r['raw0'] if kind == 'mark' else r['raw_ns']
            # The status writer and reader are separate processes. A buffered
            # line predating the latest poll needs the previous matching poll.
            observed = prior_at if cohort and now < status_at else status_at
            if cohort and (observed is None or not 0 <= now - observed <= 2_000_000_000):
                model.reset('status expired')
                cohort = None
            if kind == 'mark':
                if cohort:
                    model.observe(r)
                continue
            result = model.estimate(r) if cohort else dict(reason='no eligible status')
            reasons[result['reason'] or 'estimated'] += 1
            yield dict(t='edge', index=r['index'], tick=r['tick'], **result)
    yield dict(t='summary', edges=counts['edges'], reasons=dict(reasons),
               resets=dict(model.resets), issues=counts['issues'],
               end_seen=parser.out['end'] is not None, calibrated=False)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('capture', type=argparse.FileType('r', encoding='utf-8'))
    args = p.parse_args()
    with args.capture as lines:
        for record in replay(lines):
            print(json.dumps(record))


if __name__ == '__main__':
    main()
