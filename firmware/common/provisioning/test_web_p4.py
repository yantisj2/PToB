"""Offline replay of the public web fixture, without an SDK or serial port."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import hashlib
import json
import unittest

from web_p4 import OUTPUT, Kind, Target, stage, connect, frame


class BrowserParity(unittest.TestCase):
    def setUp(self):
        self.data = json.loads(OUTPUT.read_bytes())

    def encode(self, **changes):
        row = {**self.data, **changes}
        return stage(row['config'], Target[row['target'].upper()],
                     device=int(row['silicon'], 16), group_id=int(row['group'], 16),
                     epoch=row['epoch'], psk=bytes.fromhex(row['psk_hex']),
                     names={int(k, 16): v for k, v in row['names'].items()},
                     generation=row.get('generation', 1), map_generation=1)

    def test_replay(self):
        records = self.encode()
        self.assertEqual({k.name.lower(): v.hex() for k, v in records.items()}, self.data['records'])
        steps = iter(self.data['provision'])

        def replay(request, timeout):
            step = next(steps)
            self.assertEqual(request, step['request'].encode('ascii'))
            return step['reply'].encode('ascii')

        client = connect(replay)
        client.write('E', 0, records[Kind.ENROLL])
        client.write('M', 0, records[Kind.MAP])
        client.send('B')
        fresh = connect(replay)
        self.assertNotEqual(fresh.boot, client.boot)
        self.assertEqual([fresh.fields[k] for k in ('generation', 'map_generation')], [1, 1])
        self.assertIsNone(next(steps, None))

    def test_large_generation(self):
        row = self.data['large_counter']
        expected = int(row['expected'])
        self.assertNotEqual(int(float(expected)), expected)
        client = connect(lambda *_: row['reply'].encode())
        self.assertEqual(client.fields['generation'], expected)
        payload = self.encode(generation=expected + 1)[Kind.ENROLL]
        self.assertEqual(payload.hex(), row['enrollment'])
        body = expected.to_bytes(8, 'little') + hashlib.sha256(payload).digest()
        self.assertEqual(frame(int(client.silicon, 16), int(client.boot, 16), client.sequence,
                               'E', body).decode(), row['begin'])

    def test_limits(self):
        limits = self.data['limits']
        full = limits['maximum']
        self.assertEqual(len(full['names']), 128)
        data = self.encode(names=full['names'])[Kind.MAP]
        self.assertEqual(hashlib.sha256(data).hexdigest(), full['sha256'])
        for case in limits['reject']:
            with self.subTest(error=case['error']), self.assertRaises(ValueError) as error:
                self.encode(**case)
            self.assertEqual(str(error.exception), case['error'])


if __name__ == '__main__':
    unittest.main()
