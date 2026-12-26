# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import unittest
from lora_power import summarize


class Standby(unittest.TestCase):
    def setUp(self):
        self.cold=dict(result=0, boot='1', source='abc', generation=1, schedule=12,
                       elapsed_ms=2000, tracking_ms=0, standby_ms=0,
                       losses=0, unknown=0, seen=[1,0,0], missed=[0,0,0])
        self.hot=dict(self.cold,elapsed_ms=12000,tracking_ms=10000,standby_ms=8400,
                      seen=[1,2,2],missed=[0,0,1],losses=1)

    def test_percentages(self):
        self.assertIsNone(summarize([self.cold])['tracking_pct'])
        summary=summarize([self.cold,self.hot])
        self.assertEqual((summary['session_pct'],summary['tracking_pct']),(70,84))
        self.assertEqual(summary['packets']['FOLLOW'],dict(seen=2,missed=1))
        self.assertEqual(summarize([self.cold,self.hot],delta=True)['session_pct'],84)

    def test_physical_timeout_without_a_received_meta(self):
        start = dict(self.cold, entries=0, late=0, parked=0)
        end = dict(self.hot, entries=2, late=1, parked=0, missed=[1,0,0])
        result = summarize([start, end], delta=True)
        self.assertEqual(result['mode'], 'standby')
        self.assertEqual(result['packets']['META'], dict(seen=0, missed=1))
        self.assertEqual((result['entries'], result['late']), (2,1))
        for bad in (self.hot, dict(end, losses=0), dict(end, late=3)):
            with self.assertRaises(ValueError):
                summarize([start, bad])

    def test_projection_overlap(self):
        later=dict(self.hot,elapsed_ms=12100,tracking_ms=10100,standby_ms=8513)
        self.assertEqual(summarize([self.hot,later])['overlapping_samples'],1)
        with self.assertRaises(ValueError):
            summarize([self.hot,later],delta=True)

    def test_rejected(self):
        for change in [dict(boot='2'),dict(source='other'),dict(generation=2),
                       dict(schedule=8),dict(schedule=9),dict(elapsed_ms=0),
                       dict(missed=[1,0,0]),dict(unknown=4),dict(standby_ms=11000)]:
            with self.assertRaises(ValueError):
                summarize([self.cold,dict(self.hot,**change)])
