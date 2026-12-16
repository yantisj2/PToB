"""Synthetic offline tests for the RP1 edge to PHC diagnostic.

Copyright (c) 2026 Jonathan Yantis. MIT.
"""
import json
import unittest

from .edge_phc import EdgeMap, replay
from .program import MASK, TICK_NS

RAW = 60_000_000_000_000
EPOCH = 1_800_000_000_000_000_013
STEP = 100_000_000


def point(i, jitter=0):
    # 45 ppm raw drift plus 7 ppm of PHC transfer. The odd epoch catches
    # any float conversion of an absolute timestamp before subtraction.
    raw = RAW + i * (STEP + 4500) + jitter
    phc = EPOCH + i * (STEP + 5200) + jitter

    def sample(delta):
        return [raw + delta - 500, phc + delta, raw + delta + 500, 0]
    tick = i * STEP // TICK_NS
    return dict(t='mark', tick=tick, x=(MASK - tick - 1) & MASK, token=1,
                usable=True, via='mailbox', raw0=raw-5000, rawp=raw+5000,
                raw1=raw+20000, segment=0, phc0=sample(-6000),
                phcp=sample(6000), phc1=sample(21000))


def edge(i):
    tick = i * STEP // TICK_NS
    return dict(t='edge', tick=tick, x=(MASK - tick - 1) & MASK,
                raw_ns=RAW+i*(STEP+4500)+100_000, segment=0, late=False)


def stream():
    yield dict(t='start', enable_raw0_ns=RAW-1000, enable_raw1_ns=RAW+1000,
               marker_ms=100, tick_cycles=8, clock_hz_nominal=200_000_000,
               direct_requested=False)
    for i in range(1, 81):
        if i % 10 == 1:
            yield dict(t='status', raw_ns=point(i)['raw0']-500_000,
                       eligible=True, cohort='test')
        yield point(i)
    yield edge(81)
    yield dict(t='end')


class TestEdgePHC(unittest.TestCase):
    def setUp(self):
        self.model = EdgeMap()
        for i in range(1, 81):
            self.model.observe(point(i, jitter=8000 if i == 78 else 0))

    def test_affine_outlier_and_future(self):
        expected = EPOCH + 81 * (STEP + 5200)
        self.assertEqual(self.model.estimate(edge(81))['estimated_phc_ns'], expected)
        self.model.observe(point(81, 350))
        self.model.observe(point(82, 900))
        self.assertEqual(self.model.estimate(edge(81))['estimated_phc_ns'], expected)

    def test_stale_late_or_different_segment(self):
        self.assertEqual(self.model.estimate(edge(82))['reason'], 'stale markers')
        for opts in (dict(late=True), dict(segment=1), dict(tick=None)):
            self.assertNotIn('estimated_phc_ns', self.model.estimate(dict(edge(81), **opts)))

    def test_bad_marker_invalidates_window(self):
        for bad in (dict(phc0=None), dict(usable=False), dict(via='direct'),
                    dict(phcp=[0, 0, 0, 5]), dict(rawp=RAW)):
            m = EdgeMap()
            m.history.extend(self.model.history)
            m.observe(dict(point(81), **bad))
            self.assertFalse(m.history)
            self.assertEqual(m.resets['invalid marker'], 1)

    def test_discontinuity(self):
        r = point(81)
        for name in ('phc0', 'phcp', 'phc1'):
            r[name][1] += 1_000_000
        self.model.observe(r)
        self.assertEqual(self.model.resets['clock discontinuity'], 1)
        self.assertEqual(self.model.estimate(edge(82))['reason'], 'warmup')
        self.model.observe(point(85))
        self.assertEqual(self.model.resets['marker discontinuity'], 1)

    def test_replay(self):
        rows = list(stream())
        # The status writer overtakes a reader line in the same cohort.
        rows.insert(-3, dict(t='status', raw_ns=point(80)['raw0']+300,
                             eligible=True, cohort='test'))
        first, summary = replay(map(json.dumps, rows))
        self.assertEqual(first['estimated_phc_ns'], EPOCH + 81 * (STEP + 5200))
        self.assertEqual(summary['reasons'], {'estimated': 1})
        self.assertTrue(summary['end_seen'])
        self.assertFalse(summary['calibrated'])

    def test_no_context_carry_or_hidden_truncation(self):
        rows = list(stream())[:-1]
        rows.insert(-1, dict(t='status', raw_ns=edge(81)['raw_ns']-1000,
                             eligible=True, cohort='other'))
        first, summary = replay(map(json.dumps, rows))
        self.assertEqual(first['reason'], 'warmup')
        self.assertFalse(summary['end_seen'])
        self.assertEqual(summary['resets'], {'status change': 1})
        rows[-2]['eligible'] = False
        self.assertEqual(next(replay(map(json.dumps, rows)))['reason'], 'no eligible status')

    def test_reject_other_profiles(self):
        start = dict(next(stream()), direct_requested=True)
        with self.assertRaises(ValueError):
            list(replay([json.dumps(start)]))
