# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Jonathan Yantis
"""Regressions for offline W12 controller-clock and independent RF evidence."""
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from w12_tx_phase import analyze, CLOCK_MODULUS, HALF_SLOT_TICKS, half_slot


class PhaseTraceTest(unittest.TestCase):
    def test_clock_wrap_precedes_frame_reduction(self):
        tick = 2_000_000
        self.assertEqual(half_slot(tick + HALF_SLOT_TICKS, tick, tick, CLOCK_MODULUS - 1, 0), 0)
        self.assertEqual(half_slot(tick - HALF_SLOT_TICKS, tick, tick, 0, 0), (CLOCK_MODULUS - 1) % 200)
        with self.assertRaises(ValueError):
            half_slot(tick, tick, tick + 401, 0, 0)

    def test_matched_radio_requires_the_same_packet(self):
        scope = 'publisher=aa/bb root=cc/dd/4 epoch=6 train=2 pub=17 event=32 ch=9'
        estimate = (f'W12_V12_LOG record=W12_G1_TX_EST {scope} reference=PROGRAMMED_HALF_SLOT_MEAN4 '
                    'actual=0 tick20=2000000 tx_ns=222 original20=1688300 anchor20=2000000/2000000 bt=0/0\n')
        endpoint = (f'W12_V12_LOG record=W12_G1_TX_PATH {scope} tick20=2000000 tx_ns=222 '
                    'address20=2000800\n')
        row = dict(found=True, kind=2, reference='RAW_ADDRESS_UNCALIBRATED', peer_boot='bb',
                   root_boot='dd', root_epoch=4, peer_epoch=6, train=2, publication=17,
                   event=32, channel=9)
        with TemporaryDirectory() as tmp:
            log, audit = Path(tmp) / 'console', Path(tmp) / 'radio'
            log.write_text(estimate + endpoint + estimate + endpoint)
            audit.write_text(json.dumps(dict(row, channel=8)) + '\n')
            unmatched = analyze(log, audit, 1, 2)['trains'][0]
            self.assertEqual(unmatched['matching_rf_packets'], 0)
            self.assertEqual(unmatched['estimated_phase_error_ms'], 0)
            self.assertEqual(unmatched['nearest_requested_half_slots'], {0: 1})
            audit.write_text(json.dumps(row) + '\n')
            matched = analyze(log, audit, 1, 2)['trains'][0]
            self.assertEqual(matched['paired_records'], 1)
            self.assertEqual(matched['matching_rf_packets'], 1)
            audit.write_text(json.dumps({'unit':'observer', 'data':dict(row, unit='observer')}) + '\n'
                             + json.dumps(dict(row, unit='receiver', event=48)) + '\n')
            self.assertEqual(analyze(log, audit, 1, 2, receiver='receiver')['trains'][0]['matching_rf_packets'], 0)
            self.assertEqual(analyze(log, audit, 1, 2, receiver='observer')['trains'][0]['matching_rf_packets'], 1)
            with self.assertRaisesRegex(ValueError, 'requires a radio audit'):
                analyze(log, None, 1, 2, receiver='receiver')
            log.write_text(estimate)
            self.assertEqual(analyze(log, audit, 1, 2)['trains'], [])
            log.write_text(estimate + endpoint + (estimate + endpoint).replace('train=2', 'train=3'))
            with self.assertRaisesRegex(ValueError, 'Multiple train scopes'):
                analyze(log, audit, 1, 2)
            self.assertEqual(analyze(log, audit, 1, 2, train=2)['trains'], [matched])
            log.write_text(estimate + endpoint + estimate.replace('tx_ns=222', 'tx_ns=333'))
            with self.assertRaisesRegex(ValueError, 'Conflicting'):
                analyze(log, audit, 1, 2)


if __name__ == '__main__':
    unittest.main()
