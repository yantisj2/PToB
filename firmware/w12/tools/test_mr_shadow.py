# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import unittest
from mr_shadow import bracket, radio_tick, stats, wrap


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

    def test_statistics(self):
        self.assertEqual(stats([]), {'n':0})
        self.assertEqual(stats([-5, 5])['rms_ns'],5)
        self.assertEqual(stats(list(range(1,101)))['abs_p99_ns'],99)


if __name__ == '__main__':
    unittest.main()
