# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import unittest

from rc7_expiry_model import HOLD_US, matched_pair_gaps


def record(sequence, serial, completed, epoch=1, resets=0):
    return [sequence, serial, 0, 0, completed, 0, 0, epoch, resets]


def trace(*records, boot='A', schema=3):
    return {'unit': 'TC-02', 'data': {
        'schema': schema, 'result': 0, 'source': 'image', 'boot': boot, 'records': records,
    }}


class MatchedPairGapsTest(unittest.TestCase):
    def test_exact_boundary_and_retried_ring_reads(self):
        hold = HOLD_US * 16
        first = record(1, 13, 1)
        second = record(4, 14, hold)
        third = record(9, 15, 2 * hold)
        fourth = record(12, 16, 2 * hold + 16_000_000)
        result = matched_pair_gaps([trace(first, second), trace(first, second, third, fourth)])
        device = result['devices']['TC-02']
        self.assertEqual(device['pairs'], 4)
        self.assertEqual(device['complete_intervals'], 3)
        self.assertEqual(device['covered_ticks'], fourth[4] - first[4])
        self.assertEqual(device['gaps_at_least_hold'], 2)
        self.assertEqual(device['gaps_at_least_one_second'], 1)
        self.assertEqual(device['max_gap_ticks'], 16_000_000)

    def test_scope_changes_missing_pairs_and_older_trace_formats(self):
        t = 16_000_000
        rows = [
            trace(record(1, 1, t), record(2, 3, 2 * t), record(3, 4, 3 * t, epoch=2),
                  record(4, 5, 4 * t, epoch=2, resets=1)),
            trace(record(1, 6, 5 * t, epoch=2, resets=1), boot='B'),
            trace(boot='B', schema=2),
            trace(record(2, 7, 6 * t, epoch=2, resets=1), boot='B'),
        ]
        device = matched_pair_gaps(rows)['devices']['TC-02']
        self.assertEqual(device['pairs'], 6)
        self.assertEqual(device['complete_intervals'], 0)
        self.assertEqual(device['covered_ticks'], 0)
        self.assertEqual(device['discontinuities'], 4)
        self.assertEqual(device['unsupported_rows'], 1)
        self.assertIsNone(device['max_gap_ticks'])


if __name__ == '__main__':
    unittest.main()
