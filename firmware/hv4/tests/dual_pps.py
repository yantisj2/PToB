#!/usr/bin/env python3
"""Synthetic HV4 dual-clock trace tests. MIT, Jonathan Yantis, 2026."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from dual_pps import summarize

ROOT = '0000000000000001'


def edge(n, **changes):
    fields = dict(capture_id='000000000000000a', record='W12_DUAL_PPS',
                  n=n, tick=n*20_000_000, map=1, ref=1, epoch=3, rmc=n+1,
                  ble=(n+2)*10**9-5, why=1, br=ROOT, bs=2,
                  utc=(n+2)*10**9+3, mode=1)
    fields.update(changes)
    return 'W12_V12_LOG ' + ' '.join(f'{k}={v}' for k, v in fields.items())


class DualPps(unittest.TestCase):
    def test_populations(self):
        result = summarize([edge(1), edge(3, mode=3), edge(4, bs=3, epoch=4)], ROOT, 6)
        self.assertEqual(result['counts']['missing'], 3)
        self.assertEqual(result['counts']['internal_edge_gaps'], 1)
        first, second = result['populations']
        self.assertEqual(first['ble']['median_ns'], -5)
        self.assertEqual(first['ble']['count'], 2)
        self.assertEqual(first['common_ble']['median_ns'], 3)
        self.assertEqual(first['common_ble']['count'], 1)
        self.assertEqual(second['ble_session'], 3)

    def test_invalid(self):
        result = summarize([edge(1, ref=0), edge(2, why=4), edge(3, br='0'*16),
                            edge(4, ble=7*10**9), edge(5, utc=8*10**9)], ROOT, 5)
        for key in ('invalid_reference_or_mapping', 'unavailable_ble', 'other_root',
                    'wrong_ble_second', 'wrong_common_second'):
            self.assertEqual(result['counts'][key], 1)
        self.assertIsNone(result['populations'][0]['common_ble'])

    def test_ambiguous(self):
        for rows in ([edge(1), edge(1)], [edge(1), edge(2, capture_id='1'*16)],
                     [edge(1), edge(4)], [edge(1), edge(2, rmc=2, ble=3*10**9)],
                     [edge(1)+' tick=1']):
            with self.assertRaises(ValueError):
                summarize(rows, ROOT, 2)

    def test_missing(self):
        result = summarize([], ROOT, 60)
        self.assertEqual(result['counts']['missing'], 60)
        self.assertEqual(result['populations'], [])


if __name__ == '__main__':
    unittest.main()
