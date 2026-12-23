"""Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT"""
import unittest
import esp_migration as m


class LayoutTest(unittest.TestCase):
    def test_exact_layouts(self):
        for board, rows in m.LAYOUTS.items():
            old = m.encode(rows)
            expected = rows.copy()
            if board in ('n30','corese','ss3','twatch'):
                expected[2] = (*rows[2][:4], rows[2][4] - 24576)
            expected.insert(6 if board == 'hv4' else 3, ('ptob_cfg', 1, 64, m.configuration_start(board), 24576))
            new = m.encode(expected)
            empty = m.BLANK * 6
            self.assertEqual(m.review(board, old, new[:3072], empty), new)
            for original, table, region in (
                (old, old[:3072], empty), (old, new[:3071], empty),
                (old, new[:3072], empty[:-1]+b'\0'),
                (old[:-1]+b'\0', new[:3072], empty),
                (old, new[:3072], empty[:-1]),
            ):
                with self.assertRaises(ValueError):
                    m.review(board, original, table, region)
