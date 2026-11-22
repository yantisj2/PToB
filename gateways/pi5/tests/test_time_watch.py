"""Offline checks of the time-source fault conditions.

Copyright (c) 2026 Jonathan Yantis. MIT.
"""
import importlib.util
from pathlib import Path
import unittest

spec = importlib.util.spec_from_file_location('time_watch', Path(__file__).parents[1] / 'tools/time_watch.py')
watch = importlib.util.module_from_spec(spec)
spec.loader.exec_module(watch)


def block(address, stratum, refid, reftime, delay, offset, auth='No'):
    return ('Remote address  : %s (00000000)\nStratum         : %d\nRoot delay      : %f seconds\n'
            'Reference ID    : %s ()\nReference time  : %s\nOffset          : %+f seconds\n'
            'Authenticated   : %s\nTotal valid RX  : 9\n' % (address, stratum, delay, refid, reftime, offset, auth))


def sources(selected, *addresses):
    rows = ['#,%s,PTOB,0,2,377,3,0.0,0.0,0.0' % ('*' if selected == 'PTOB' else 'x')]
    rows += ['^,%s,%s,2,6,377,9,0.0,0.0,0.0' % ('*' if a == selected else '-', a) for a in addresses]
    return '\n'.join(rows) + '\n'


class ConditionTests(unittest.TestCase):
    def test_healthy_authenticated_sources_raise_nothing(self):
        ntp = watch.parse_ntpdata('\n'.join([
            block('192.0.2.1', 3, '0A000001', 'Sun Nov 22 15:46:22 2026', 0.012, 0.002, 'Yes'),
            block('192.0.2.2', 1, '50505300', 'Sun Nov 22 15:46:23 2026', 0.0, -0.001, 'Yes'),
            block('192.0.2.3', 1, '50505300', 'Sun Nov 22 15:46:23 2026', 0.0, 0.001, 'Yes')]))
        self.assertEqual(watch.conditions(sources('PTOB', '192.0.2.1', '192.0.2.2', '192.0.2.3'), ntp), {})

    def test_one_clock_answering_for_every_server_is_flagged(self):
        ntp = watch.parse_ntpdata('\n'.join(
            block(a, 3, '05FE4DB9', 'Sun Nov 22 14:45:28 2026', 0.0345, -4.847) for a in ('192.0.2.1', '192.0.2.2')))
        found = watch.conditions(sources('192.0.2.1', '192.0.2.1', '192.0.2.2'), ntp)
        self.assertEqual(set(found), {'pps_not_selected', 'shared_identity', 'source_disagrees', 'few_authenticated'})

    def test_unreachable_source_is_ignored_and_empty_output_is_reported(self):
        ntp = watch.parse_ntpdata(block('192.0.2.9', 0, '00000000', 'Thu Jan 01 00:00:00 1970', 0.0, 0.0))
        self.assertEqual(set(watch.conditions(sources('PTOB'), ntp)), {'few_authenticated'})
        self.assertEqual(set(watch.conditions('', [])), {'chrony_unreadable'})


if __name__ == '__main__':
    unittest.main()
