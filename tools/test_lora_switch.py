"""Offline switching tests. Copyright (c) 2026 Jonathan Yantis. MIT."""
import unittest
from unittest.mock import Mock

from lora_switch import Nordic, PROFILES, switch


class Switching(unittest.TestCase):
    def setUp(self):
        self.calls = []
        self.radios = []
        for role in ('tx', 'rx1', 'rx2'):
            radio = Mock(tx=role == 'tx')
            for op in ('prepare', 'stop', 'select', 'start', 'read'):
                getattr(radio, op).side_effect = lambda *args, item=(role, op): self.calls.append(item)
            self.radios.append(radio)

    def test_board_defaults_and_raw(self):
        for target, mr, sr in [('t096', 51363754, 12815634), ('ht1', 51363846, 12815636)]:
            console = Mock()
            console.query.return_value = dict(boot='a', result=0, version='0.15.484',
                                              platform_ready=True, dirty=False,
                                              transmitter=False, fault=False, error=0)
            rx = Nordic(dict(target=target, boot='a', role='rx'), console)
            for name, delay in [('mr', mr), ('sr', sr)]:
                rx.prepare(name, False)
                self.assertEqual(rx.delay, delay)
                rx.prepare(name, True)
                self.assertEqual(rx.delay, 0)

    def test_order(self):
        for profile in PROFILES:
            self.calls.clear()
            switch(self.radios, profile)
            self.assertEqual(self.calls, [(r, op) for op, order in (
                ('prepare', ('tx', 'rx1', 'rx2')), ('stop', ('tx', 'rx1', 'rx2')),
                ('select', ('rx1', 'rx2', 'tx')), ('start', ('rx1', 'rx2', 'tx')),
                ('read', ('rx1', 'rx2'))) for r in order])

    def test_preflight(self):
        self.radios[2].prepare.side_effect = ValueError
        with self.assertRaises(ValueError):
            switch(self.radios, 'sr')
        self.radios[0].stop.assert_not_called()

    def test_receiver_failure(self):
        self.radios[2].start.side_effect = TimeoutError
        with self.assertRaises(TimeoutError):
            switch(self.radios, 'sr')
        self.radios[0].start.assert_not_called()

    def test_multiple_transmitters(self):
        self.radios[1].tx = True
        with self.assertRaises(ValueError):
            switch(self.radios, 'mr')
        self.assertFalse(self.calls)

    def test_profile_specific_receiver_delay(self):
        c = Mock()
        p = dict(boot='a', result=0, version='0.15.478', platform_ready=True, dirty=False,
                 transmitter=False, fault=False, error=0, active=False, requested=False)
        c.query.return_value = p
        rx = Nordic(dict(boot='a', role='rx', delay_ns={'mr': 50000000}), c)
        with self.assertRaises(ValueError):
            rx.prepare('sr', False)
        with self.assertRaises(ValueError):
            rx.prepare('lr', False)
        p.update(version='0.15.533', coding_rate_denominator=5)
        rx = Nordic(dict(target='t096', boot='a', role='rx', delay_ns={'mr': 50000000}), c)
        self.assertEqual(PROFILES['lr'], (12, 8, 30, 180))
        for name, raw, expected in [('mr', False, 'lora mr 02faf080'),
                                    ('lr', False, 'lora lr'), ('sr', True, 'lora sr')]:
            schedule, sf, beat, meta = PROFILES[name]
            rx.prepare(name, raw)
            p.update(schedule=schedule, precision_sf=sf, beat_us=beat*1000000,
                     meta_us=meta*1000000, event_delay_ns=rx.delay or 0)
            rx.select(name)
            self.assertEqual(c.query.call_args_list[-2].args, (expected,))
        p.update(boot='b')
        with self.assertRaises(ValueError):
            rx.read()


if __name__ == '__main__':
    unittest.main()
