"""Synthetic Nordic console sessions. Copyright (c) 2026 Jonathan Yantis. MIT."""
import unittest
from unittest.mock import Mock
from lora_trial import capture, restart


class Trial(unittest.TestCase):
    def setUp(self):
        self.tx = dict(result=0, fault=False, error=0, transmitter=True, requested=True,
                       schedule=9, stream=7, serial=4, boot='1', sent=[0, 3, 4, 4], train_active=True)
        self.now = 0

    def sleep(self, seconds):
        self.now += seconds

    def test_reserved_follow_does_not_confirm_restart(self):
        old = dict(self.tx, sent=[0, 3, 5, 5])
        meta = dict(old, stream=8, serial=5, sent=[0, 4, 5, 5])
        query = Mock(side_effect=[self.tx, dict(result=0), old, meta, dict(meta, sent=[0, 4, 6, 6])])
        r = restart(query, clock=lambda: self.now, sleep=self.sleep)
        self.assertEqual(r, dict(stream=8, schedule=9, observed_meta_s=1, observed_follow_s=1.5))
        self.assertEqual([c.args[0] for c in query.call_args_list].count('lora restart'), 1)

    def test_closed_or_uncertain(self):
        for field in ('requested', 'transmitter'):
            query = Mock(return_value=dict(self.tx, **{field:False}))
            with self.assertRaises(ValueError):
                restart(query)
            self.assertEqual(query.call_count, 1)
        query = Mock(side_effect=[self.tx, TimeoutError()])
        with self.assertRaises(TimeoutError):
            restart(query)
        self.assertEqual(query.call_count, 2)

    def test_capture(self):
        edge = dict(enabled=True, result=0, found=True, sequence=25)
        query = Mock(side_effect=[dict(self.tx, transmitter=False), edge, dict(edge, found=False)])
        capture(query, 2, clock=lambda: self.now, sleep=self.sleep)
        self.assertEqual([c.args[0] for c in query.call_args_list],
                         ['lora-diag', 'shadow 00000000', 'shadow 00000019'])
