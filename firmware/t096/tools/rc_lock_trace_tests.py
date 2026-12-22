"""Offline tests for the RC7 loss decoder. Copyright (c) 2026 Jonathan Yantis. MIT."""
import io
import json
import unittest

from rc_lock_trace import blockers, decode, record, timeline


def event(seq, ms, locked, missed=0):
    return json.dumps([0, 0, 'event', dict(sequence=seq, ms=ms, source='a', boot='b',
        missed=missed, exhausted=0, kind=28, detail=8 if locked else 0, result=0,
        peer='0', a=160, b=0xbb000000 | 250000)])


class TestTrace(unittest.TestCase):
    def test_boundary(self):
        self.assertEqual(blockers(0xbb000000 | 250000, 250000), ['age'])
        self.assertEqual(blockers(0xbb000000 | 250000, 300000), ['unresolved'])
        self.assertEqual(blockers(0xb9000000 | 300000, 300000), ['age', 'window'])
        self.assertIn('no_stamp', blockers(0xbbffffff, 250000))
        self.assertEqual(blockers(0, 250000), ['unavailable'])

    def test_episode(self):
        stream = ['[0,0,"cursor",1]', event(2, 30, True), event(3, 50, False),
                  event(4, 57, False), event(5, 90, True)]
        rows = list(timeline(stream, 250000))
        self.assertEqual(rows[-1]['loss_ms'], 40)
        self.assertEqual(sum(bool(x.get('fall')) for x in rows), 1)
        rows = list(timeline(stream[:-1]+[event(6, 90, True, 1)], 250000))
        self.assertNotIn('loss_ms', rows[-1])
        self.assertEqual(rows[-2]['missed'], 1)
        with self.assertRaises(ValueError):
            list(timeline(stream+[stream[-1]], 250000))
        with self.assertRaises(ValueError):
            list(timeline(stream+[event(6, 100, False).replace('"b"', '"c"', 1)], 250000))

    def test_record(self):
        class Console:
            def query(self, op):
                cursor = int(op.split()[1], 16)
                q = json.loads(event(3, 44, True, 1))[-1]
                return dict(q, last=1 if not cursor else 3, found=cursor == 1)

        out = io.StringIO()
        record(Console(), out, 1, clock=iter(range(10)).__next__)
        rows = list(timeline(out.getvalue().splitlines(), 250000))
        self.assertEqual([x['type'] for x in rows], ['gap', 'gate'])

    def test_cutoff(self):
        q = dict(kind=44, result=48, peer='f', detail=10, a=0xffffffff, b=(140 << 16) | 50)
        tx = decode(q, 250000)
        self.assertTrue(tx['fenced'])
        self.assertIsNone(tx['age_us'])
        self.assertEqual(tx['fresh'], 2)
        self.assertEqual(tx['event'], 140)

    def test_match(self):
        q = dict(kind=43, result=(65123 << 14) | (45 << 4) | 14,
                 peer=f'{1001:08x}{155000:08x}', detail=62500, a=(1900 << 16) | 2200, b=1002)
        pair = decode(q, 250000)
        self.assertEqual(pair['estimated_age_us'], 219700)
        self.assertEqual(pair['publication'], 1001)
        self.assertEqual(pair['event'], 65123)
        self.assertTrue(pair['committed'])
        self.assertEqual(pair['rms_ns'], 45)
        self.assertIsNone(decode(dict(q, a=65535), 250000)['estimated_age_us'])
        self.assertEqual(decode(dict(q, result=0), 250000)['type'], 'unpaired')


if __name__ == '__main__':
    unittest.main()
