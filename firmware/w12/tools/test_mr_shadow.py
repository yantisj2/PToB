# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import unittest
from mr_shadow import bracket, radio_tick, stats, wrap, window, frames, timer, PROFILES, check_phy


class Shadow(unittest.TestCase):
    def setUp(self):
        self.a = dict(n=7, tick=101_000_000, enc=425, map=1, ref=1, epoch=4, rmc=100)
        self.b = dict(self.a, n=8, tick=121_000_000, rmc=101)
        self.origin = 2_345_679
        self.start = radio_tick(self.a['tick'], self.origin)

    def test_delay(self):
        # At 25 ms after the pulse, a 50 ms delayed marker crossed a second.
        for prior in (0, 49_664_000, 50_000_000):
            self.assertEqual(bracket(self.a, self.b, self.start+400_000,
                                     self.origin, 100_975_000_000+prior, prior), 50_000_000)
        self.assertEqual(wrap(500_000_000), -500_000_000)
        self.assertEqual(wrap(-500_000_001), 499_999_999)

    def test_invalid(self):
        for field, value in [('ref',0), ('epoch',5), ('map',0), ('n',9),
                             ('rmc',100), ('enc',2**32-1), ('tick',121_500_000)]:
            self.assertIsNone(bracket(self.a, dict(self.b, **{field:value}),
                                      self.start, self.origin, 100_000_000_000, 0))
        for tick in (self.start-1, self.start+16_000_000):
            self.assertIsNone(bracket(self.a, self.b, tick, self.origin, 100_000_000_000, 0))

    def test_delivery(self):
        row = dict(self.a, lora=999_999_998, utc=1_000_000_004, mode=2, race=0, pair=12)
        edges = [row, dict(row, rmc=101, mode=3), dict(row, rmc=102, ref=0),
                 dict(row, rmc=103, race=1), dict(row, rmc=104, pair=9),
                 dict(row, rmc=105, map=0), dict(row, rmc=106, lora=0)]
        w = window(edges, {12}, 100)
        self.assertEqual(w['lora']['mean_ns'], -2)
        self.assertEqual(w['common']['mean_ns'], 4)
        self.assertEqual(w['no_common_lora'], 1)
        self.assertEqual(w['excluded']['missing_or_unlabelled'], 1793)
        self.assertEqual(sum(w['excluded'].values()) + w['lora']['n'], 1800)
        self.assertEqual(window(edges, {12}, 101, 1)['common'], {'n': 0})
        with self.assertRaises(RuntimeError):
            window([row, row], {12}, 100)

    def test_incomplete_frame(self):
        with self.assertRaises(RuntimeError):
            list(frames(b'W12_V12_BEGIN version=3\n'))

    def test_fine_timer(self):
        edges = [dict(self.a, n=i, tick=1_000_000+i*20_000_002, rmc=i+10)
                 for i in range(31)]
        self.assertEqual(timer(edges, 15)['intervals'], 2)
        self.assertEqual(PROFILES[10], ('8', '8', 5))
        self.assertEqual(timer(edges, PROFILES[10][2])['intervals'], 6)
        self.assertEqual(timer(edges, 1)['median_ppb'], 100)
        del edges[10]
        report = timer(edges, 1)
        self.assertEqual(report['intervals'], 28)
        self.assertEqual(report['adjacent_intervals'], 26)
        self.assertEqual(report['discontinuities'], 1)
        edges[15]['ref'] = 0
        self.assertEqual(timer(edges, 15)['intervals'], 0)

    def test_narrow_hops(self):
        fixed = dict(SF='8', CR='5', BW_hz='62500', frequency_hz='HOP', wire='3',
                     preamble='12', META_hz='922400000', META_BW_hz='500000',
                     hop_trim_hz='20000', rx_boost='0', hop_channel='-1',
                     calibration='LR2021_PPS_FIT_UNQUALIFIED')
        for ch in (-1, 0, 50, 63):
            check_phy(dict(fixed, hop_channel=str(ch)), 12)
        for k, v in [('hop_channel','64'), ('hop_channel','-2'), ('META_hz','922420000'),
                     ('BW_hz','500000'), ('CR','8'), ('trial','7'), ('rx_boost','7'),
                     ('hop_trim_hz','0'), ('calibration','HEADER_PRIOR_UNQUALIFIED')]:
            with self.assertRaises(RuntimeError):
                check_phy(dict(fixed, **{k:v}), 12)
        with self.assertRaises(RuntimeError):
            check_phy(fixed, 10)
        self.assertEqual(PROFILES[12][2], 30)

    def test_statistics(self):
        self.assertEqual(stats([]), {'n':0})
        self.assertEqual(stats([-5, 5])['rms_ns'],5)
        self.assertEqual(stats(list(range(1,101)))['abs_p99_ns'],99)


if __name__ == '__main__':
    unittest.main()
