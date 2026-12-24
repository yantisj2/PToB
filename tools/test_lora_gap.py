"""Synthetic SR TX observations. Copyright (c) 2026 Jonathan Yantis. MIT."""
import unittest
from unittest.mock import Mock
from lora_gap import detect
from lora_trial import capture


class Gap(unittest.TestCase):
    def setUp(self):
        self.a = dict(schedule=10, transmitter=True, result=0, requested=True,
                      active=True, source_gate='READY', source_event_counts=[2, 0, 0, 2],
                      boot='1', source_epoch=5, stream=3, cursor=518, pending=1,
                      sent=[0, 10, 259, 259], late=0, restart_hold_ms=0, at_us=1,
                      tx_gate=0, fault=False, error=0, tx_due_us=[], pair_age_ms=3000,
                      last_pair_us=1, owed=0)

    def test_busy_abort(self):
        b = dict(self.a, cursor=520, pending=0, active=False, restart_hold_ms=28510)
        query = Mock(side_effect=[self.a, dict(hw=[0]*11), b, dict(hw=[0]*9+[1, 1])])
        with self.assertRaisesRegex(RuntimeError, '"busy_aborts": 1'):
            capture(query, 60, fail_fast_sr=True, clock=lambda: 0, sleep=lambda t: None)
        self.assertEqual([c.args[0] for c in query.call_args_list],
                         ['lora-diag', 'lora', 'lora-diag', 'lora'])

    def test_source_priority_and_partial_pairs(self):
        a = self.a
        b = dict(a, cursor=519, pending=2, sent=[0, 10, 260, 259])
        self.assertIsNone(detect(a, b))
        self.assertIsNone(detect(b, dict(b, cursor=520, sent=[0, 10, 260, 260])))
        self.assertEqual(detect(b, dict(b, cursor=520)), 'retired without FOLLOW')
        self.assertEqual(detect(a, dict(a, active=False, restart_hold_ms=29000,
                                        source_event_counts=[3, 0, 0, 2])),
                         'source interruption')
        self.assertEqual(detect(a, dict(a, late=1)), 'launch deadline missed')
