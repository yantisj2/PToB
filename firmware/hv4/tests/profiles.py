#!/usr/bin/env python3
"""Synthetic HV4 input checks. Copyright (c) 2026 Jonathan Yantis. MIT."""
from pathlib import Path
import sys
import contextlib
import io
from unittest.mock import patch
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import build
import shadow
import paired_shadow
import tx_probe


class Profiles(unittest.TestCase):
    def setUp(self):
        self.device = {'board': build.BOARD, 'factory_mac': '02:00:00:00:00:01',
                       'device_id': '0000020000000001', 'legacy_wire_id': 1, 'label': 'TEST'}
        self.enrollment = {'group_id': '0000000000000001', 'psk': '01' * 32, 'key_epoch': 1}
        self.registry = {'devices': {self.device['device_id']: {'target': 'hv4', 'alias': 'TEST'}}}

    def check(self, fine=False, **changes):
        return build.validate(dict(self.device, **changes), self.enrollment, self.registry, fine)

    def test_gm_requires_independent_source_and_ble100(self):
        base = ['build', '--profile', 'GM', '--idf', '.', '--out', 'artifacts/hv4-refused-test']
        for args in (['--offline', 'l76k'], ['--offline', 'base', '--fine-clock'],
                     ['--fine-clock', '--listening-percent', '50']):
            with self.subTest(args=args), patch.object(sys, 'argv', base + args):
                errors = io.StringIO()
                with contextlib.redirect_stderr(errors), self.assertRaises(SystemExit):
                    build.main()
                self.assertIn('GM requires', errors.getvalue())

    def test_primary_requires_gm_and_probe(self):
        base = ['build', '--experimental-primary', '--fine-clock', '--offline', 'l76k',
                '--idf', '.', '--out', 'artifacts/hv4-refused-test']
        for args in (['--profile', 'GM'], ['--estimated-relay', '--profile', 'RC']):
            with self.subTest(args=args), patch.object(sys, 'argv', base + args):
                errors = io.StringIO()
                with contextlib.redirect_stderr(errors), self.assertRaises(SystemExit):
                    build.main()
                self.assertIn('Experimental primary needs', errors.getvalue())

    def test_tx_residual_guard(self):
        base = ['build', '--idf', '.', '--out', 'artifacts/hv4-refused-test',
                '--profile', 'GM', '--fine-clock', '--experimental-primary', '--estimated-relay']
        mac = ['--commissioning-mac', self.device['factory_mac']]
        for value, extra in [('4026', []), ('-1', mac), ('10001', mac)]:
            with patch.object(sys, 'argv', base + extra + ['--gm-tx-residual-ns', value]):
                errors = io.StringIO()
                with contextlib.redirect_stderr(errors), self.assertRaises(SystemExit):
                    build.main()
                self.assertIn('GM TX residual requires', errors.getvalue())

    def test_matched_radio_probe(self):
        root, boot = self.device['device_id'], '000000000000000a'
        first = 1797000000
        trace = []
        for i in range(3):
            utc = (first+i)*10**9+125000000+i*50
            wire = tx_probe.correction(utc, 4026)-first*10**9
            trace.append(dict(utc=utc, wire=wire, tick=1+20000000*i+i, cookie=3200*i,
                              pub=i+1, seq=i+1, event=i*16, train=1, channel=4))

        def witness(unit):
            edges, audit = [], []
            for i in range(4):
                second = first+i
                tick = (i+1)*16000000
                edges.append(dict(silicon=unit, source='test', boot='1', reason=0, sequence=i+1,
                                  map_valid=True, input='BLE_LOCAL_HOLD', parent=root, root=root,
                                  parent_boot=boot, root_boot=boot, reference_seen=True, reference_pps=True,
                                  reference_fix=True, association=0, rmc_utc_us=second*1000000,
                                  utc_ns=second*10**9, phase_ns=0, root_epoch=1, parent_epoch=1,
                                  train=1, applied_phase_correction_ns=10543, accepted=i+1, edge_epoch=1,
                                  edge_tick=tick, discipline_tick=tick-1000))
                if i<3:
                    audit.append(dict(silicon=unit, source='test', boot='1', kind=3, publication=i+1,
                                      peer_boot=boot, root_boot=boot, epoch=1, root_epoch=1, peer_epoch=1,
                                      event=i*16, train=1, channel=4, ns=trace[i]['wire'], tick=tick+2000233))
            return edges, audit

        a, b = witness('one'), witness('two')
        result = tx_probe.report(trace, 4026, a, b, root, boot)
        self.assertEqual(result['midpoint'], result['unfiltered_replay'])
        self.assertEqual(result['midpoint']['n'], 3)
        self.assertLess(result['midpoint']['max_abs_ns'], 200)
        b[1][1]['channel'] = 5
        with self.assertRaisesRegex(ValueError, 'tuple mismatch'):
            tx_probe.report(trace, 4026, a, b, root, boot)

    def test_direct_shadow_populations(self):
        root = self.device['device_id']
        boot = '000000000000000a'
        edge = dict(silicon='receiver', source='test', boot='1', reason=0,
                    map_valid=True, input='BLE_LOCAL_HOLD', parent=root, root=root,
                    parent_boot=boot, root_boot=boot, reference_seen=True, reference_pps=True,
                    reference_fix=True, association=0, rmc_utc_us=1000000,
                    utc_ns=999999960, phase_ns=-40, root_epoch=1, parent_epoch=1,
                    train=1, applied_phase_correction_ns=123, accepted=9,
                    edge_tick=32000, discipline_tick=16000)
        rows = [dict(edge, sequence=i, **change) for i, change in enumerate((
            {}, dict(parent='relay'), dict(reason=2, map_valid=False),
            dict(root_boot='old'), dict(input='LORA'), dict(reference_fix=False),
            dict(input='BLE'), dict(train=2)), 1)]
        rows[-1]['sequence'] += 1
        a = dict(rows[0], edge_epoch=1)
        b = dict(a, silicon='other', phase_ns=20, utc_ns=1000000020)
        pair = paired_shadow.compare([a], [b], root, boot)
        stats = pair['groups'][0]['summary']
        self.assertEqual(stats['midpoint']['median_ns'], -10)
        self.assertEqual(stats['first_minus_second']['p99_ns'], 60)
        with self.assertRaises(ValueError):
            paired_shadow.compare([a], [a], root, boot)
        for changes in (dict(train=2), dict(reference_hold=True), dict(edge_tick=5000000)):
            self.assertFalse(paired_shadow.compare([a], [dict(b, **changes)], root, boot)['groups'])
        result = shadow.summarize(rows, root, boot)
        self.assertEqual(result['counts'], dict(missing=1, invalid_2=1, other_path=3, unassociated=1))
        self.assertEqual(len(result['relative_phase']), 3)
        for group in result['relative_phase']:
            self.assertEqual((group['valid'], group['mean_ns'], group['rms_ns']), (1, -40, 40))
        with self.assertRaises(ValueError):
            shadow.summarize(rows + rows, root, boot)
        with self.assertRaises(ValueError):
            shadow.summarize(rows + [dict(edge, sequence=10, boot='other')], root, boot)

    def test_variants(self):
        self.assertEqual(self.check(), bytes([1]) * 32)
        for profile in build.ROUTES:
            self.check(gnss_profile=profile)
            self.check(fine=True, gnss_profile=profile, fine_rx_gpio=16, battery=True)

    def test_reject_unverified_routes_and_calibration(self):
        for change in [{'gnss_profile': build.w12.GNSS_PROFILE}, {'board': 'r8'},
                       {'battery': 1}, {'provisional_path': {}}, {'lora_phase': {}},
                       {'device_id': build.ZERO}, {'factory_mac': '02:00:00:00:00:02'},
                       {'fine': True}, {'fine': True, 'fine_rx_gpio': 17}, {'fine_rx_gpio': 16}]:
            with self.subTest(change=change), self.assertRaises(ValueError):
                self.check(**change)

    def test_radio_requires_matching_revision_and_capture(self):
        for revision in ('v4.2', 'v4.3'):
            device = dict(self.device, fine_rx_gpio=16, sx1262=revision)
            build.validate(device, self.enrollment, self.registry, True, revision)
            for selected in (None, 'v4.1', 'v4.2' if revision == 'v4.3' else 'v4.3'):
                with self.assertRaises(ValueError):
                    build.validate(device, self.enrollment, self.registry, True, selected)
            del device['fine_rx_gpio']
            with self.assertRaises(ValueError):
                build.validate(device, self.enrollment, self.registry, False, revision)

    def test_context_is_not_enrollment(self):
        self.enrollment['mesh_id'] = 1
        with self.assertRaises(ValueError):
            self.check()

    def test_target_binding(self):
        self.registry['devices'][self.device['device_id']]['target'] = 'w12'
        with self.assertRaises(ValueError):
            self.check()


if __name__ == '__main__':
    unittest.main()
