"""Synthetic LR62 tests. Copyright (c) 2026 Jonathan Yantis. MIT."""
import unittest
from lora_lr62_replay import compare, predict, DELAY, HZ, HOLD


def sample():
    base = dict(boot='rx', source='image', result=0)
    rows = []
    for i in range(5):
        rows.append(dict(base, diag=1, transmitter=False, fault=False, error=0,
                         schedule=12, precision_sf=8, coding_rate_denominator=5,
                         event_delay_ns=0, accepted=i+1, event_tick=(1+30*i)*HZ,
                         event_ns=(1_790_000_000+30*i)*10**9-DELAY,
                         emitter='radio', emitter_boot='tx', capture_epoch=1,
                         source_epoch=2, stream=3))
    rows.append(dict(base, found=True, rmc_utc_us=1_790_000_124*10**6, enabled=True,
                     reference_seen=True, reference_fix=True, reference_pps=True,
                     reference_hold=False, association=0, arrival_us=0, rmc_at_us=1000,
                     parent='radio', parent_boot='tx', edge_epoch=1, root_epoch=2,
                     map_valid=True, input='LORA', reason=0, applied_phase_correction_ns=0,
                     applied_lora_delay_ns=0, accepted=5, edge_tick=125*HZ,
                     activation_tick=124*HZ+1, discipline_tick=124*HZ, phase_ns=-DELAY+3000))
    return rows


class Replay(unittest.TestCase):
    def test_paired(self):
        r = compare(sample(), 'tx', 1_790_000_124)
        self.assertEqual(r['paired'], 1)
        self.assertEqual(r['missing_or_invalid'], 599)
        self.assertEqual(r['five_sync']['rms_ns'], 0)
        self.assertEqual(r['fixed_delay']['rms_ns'], 3000)

    def test_expiry_and_rate(self):
        points = [(i*HZ, 10**18 + i*1_000_000_075) for i in range(1, 6)]
        self.assertEqual(predict(points, 6*HZ), 10**18+DELAY+6*1_000_000_075)
        self.assertIsNone(predict(points, 5*HZ+HOLD))
        self.assertIsNone(predict(points, 4*HZ))
        self.assertEqual(predict(points[:-1], 6*HZ), 10**18+DELAY+6*1_000_000_075)
        self.assertIsNone(predict(points[:-2], 6*HZ))
        tick, label = points[3]
        for delta in (-12_000, 12_000):
            self.assertIsNone(predict(points[:3] + [(tick, label+delta)], 6*HZ))

    def test_live(self):
        rows = sample()
        edge = rows[-1]
        edge.update(phase_ns=3000, uncorrected_phase_ns=3000-DELAY,
                    utc_ns=1_790_000_124*10**9+3000, applied_lora_delay_ns=DELAY)
        self.assertEqual(compare(rows, 'tx', 1_790_000_124)['paired'], 0)
        r = compare(rows, 'tx', 1_790_000_124, live=True)
        self.assertEqual(r['live_shadow']['rms_ns'], 3000)
        self.assertEqual(r['live_minus_replay']['mean_ns'], 3000)
        self.assertNotIn('fixed_delay', r)
        edge['uncorrected_phase_ns'] += 1
        with self.assertRaises(ValueError):
            compare(rows, 'tx', 1_790_000_124, live=True)

    def test_invalid(self):
        for key, value in [('reference_fix', False), ('reference_hold', True),
                           ('parent_boot', 'old'), ('accepted', 4), ('edge_epoch', 3),
                           ('map_valid', False), ('activation_tick', 126*HZ)]:
            rows = sample()
            rows[-1][key] = value
            self.assertEqual(compare(rows, 'tx', 1_790_000_124)['paired'], 0)
        for key in ['stream', 'source_epoch', 'capture_epoch', 'schedule']:
            rows = sample()
            rows[2][key] += 1
            with self.assertRaises(ValueError):
                compare(rows, 'tx', 1_790_000_124)
