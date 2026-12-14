# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""Synthetic periodic traces, no hardware or enrolled credentials."""
import json
from pathlib import Path
from tempfile import TemporaryDirectory
import unittest

from ble_delivery import cycle, delivery, receive, transmit


class Trace(unittest.TestCase):
    def rows(self, *records):
        work = TemporaryDirectory()
        self.addCleanup(work.cleanup)
        p = Path(work.name) / 'sample.jsonl'
        p.write_text(''.join(json.dumps(r) + '\n' for r in records))
        return p

    def test_unwrap_and_missing(self):
        p = self.rows(dict(t=0, rows=[[254, 192, 4, 0]]),
                      dict(t=.125, rows=[[0, 75, 28, 0]]),
                      dict(t=16, rows=[[254, 1, 6, 0]]))
        events = receive(p)
        self.assertEqual(sorted(events), [0, 2, 256])
        self.assertEqual(events[2][2], 1)

    def test_scope_or_corrupt_input(self):
        for r in (dict(t=.05, rows=[], route=dict(rx_lifecycle=2)),
                  dict(t=-1, rows=[]), dict(t=.1, rows=[[1, 192, 5, 0]]),
                  dict(t=.1, rows=[[0, 192, 4, 0]])):
            with self.assertRaises(ValueError):
                receive(self.rows(dict(t=0, rows=[[0, 192, 4, 0]], route=dict(rx_lifecycle=1)), r))

    def test_tx_scope_is_local(self):
        p = self.rows(dict(t=0, rows=[[0, 192, 4, 0]], route=dict(train=1), tx=dict(hex='00'*64)),
                      dict(t=.05, rows=[], route=dict(train=2), tx=dict(hex='00'*64)))
        self.assertEqual(len(receive(p)), 1)
        with self.assertRaisesRegex(ValueError, 'route.train'):
            transmit(p)

    def test_fast_train(self):
        p = self.rows(dict(t=0, rows=[[0, 192, 4, 0]]),
                      dict(t=8, rows=[[0, 192, 4, 0]]))
        self.assertEqual(sorted(receive(p, 31250)), [0, 256])
        with self.assertRaises(ValueError):
            receive(p)

    def test_followup_and_loss(self):
        raw = bytearray(64)
        samples = []
        for i in range(6):
            k = (65534 + i) % 65536
            at = 8 * (k % 8)
            refs = (k - 1) % 256 if i == 2 else 17
            raw[at:at + 8] = k.to_bytes(2, 'little') + bytes([192, 4, 0, 114, refs, 18])
            samples.append(dict(t=i / 16, tx=dict(hex=raw.hex())))
        tx = transmit(self.rows(*samples))
        self.assertEqual(sorted(tx), [0, 1, 2, 3, 65535])
        rx = {1: (255, 0, 3, .06), 2: (0, 0, 1, .13), 5: (3, 0, 0, .31)}
        counts = delivery(rx, tx)
        self.assertEqual(counts['matched'], 3)
        self.assertEqual(counts['missed_two_reference_packets'], 2)
        self.assertEqual(counts['aligned_tx']['no_followup'], 1)
        self.assertEqual(counts['aligned_tx']['unknown'], 1)
        self.assertEqual(counts['all_tx'], dict(unknown=2, evaluated=3, no_followup=2))
        tx[1] = (0, False, None, .18)
        self.assertEqual(delivery(rx, tx)['aligned_tx']['unknown'], 3)

    def test_holdout(self):
        rx = {k: (k % 256, 22, 0 if k * 62500 % 102400 < 16000 else 3, k / 16)
              for k in range(2048)}
        stats = cycle(rx, 22, 36, 102400)
        self.assertEqual(stats['inside'], dict(missed=160, observed=160))
        self.assertEqual(stats['outside'], dict(missed=0, observed=864))
        self.assertIsNone(cycle(rx, 0, 6, 102400))


if __name__ == '__main__':
    unittest.main()
