"""Regression checks for GPS-only eligibility and private provisioning. MIT."""

import argparse
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

PI5 = Path(__file__).resolve().parents[1]
with patch.object(sys, 'path', [str(PI5 / 'gnss'), str(PI5 / 'tools'), *sys.path]):
    import build_image
    import gnss_status


class GnssTests(unittest.TestCase):
    def test_chrony_csv_requires_gnss_selection_fresh_seconds_and_normal_leap(self):
        tracking = '47505053,GPPS,1,1797180000.123,0,0,0,0,0,0,0,0,4,Normal\n'
        pps = '#,*,GPPS,0,2,377,3,0,0,0\n'
        nmea = '#,?,NMEA,0,0,377,0,0,0,0\n'
        healthy = nmea + pps + tracking
        self.assertIsNone(gnss_status.chrony_reason(healthy))
        self.assertIsNone(gnss_status.chrony_reason(healthy.replace('377,0', '376,1').replace('377,3', '376,5')))
        self.assertIsNone(gnss_status.chrony_reason(healthy.replace('377,3', '377,7')))
        for report in (pps + tracking, nmea + tracking, healthy.replace('Normal', 'Insert second'),
                       healthy.replace('47505053', '7F7F0101'), healthy.replace('#,*', '#,-'),
                       healthy.replace('GPPS,1', 'GPPS,2'), healthy.replace('377,0', '000,1'),
                       healthy.replace('377,3', '000,5'), healthy.replace('377,0', '376,4'),
                       healthy.replace('377,3', '376,9')):
            self.assertIsNotNone(gnss_status.chrony_reason(report))

    def test_stale_cached_kernel_assertion_withdraws_before_chrony_is_polled(self):
        status = gnss_status.GnssStatus()
        with tempfile.TemporaryDirectory() as root:
            base = Path(root) / 'pps1'
            base.mkdir()
            (base / 'assert').write_text('1797180000.000000100#100\n')
            with patch.object(gnss_status, 'pps_device', return_value=base), \
                 patch.object(gnss_status.time, 'time_ns', return_value=1797180002_000000000), \
                 patch.object(gnss_status.subprocess, 'check_output') as chrony:
                self.assertIn('stale', status.reason())
                chrony.assert_not_called()

    def test_pps_binding_accepts_kernel_platform_suffix_and_rejects_a_different_source(self):
        with tempfile.TemporaryDirectory() as root:
            path = Path(root)
            base = path / 'pps2'
            base.mkdir()
            link = path / 'pps-gnss'
            link.symlink_to(base)
            def fixture_path(name):
                return link if name == '/dev/pps-gnss' else path
            with patch.object(gnss_status, 'Path', side_effect=fixture_path):
                (base / 'name').write_text('ptob-gnss-pps.-1\n')
                self.assertEqual(gnss_status.pps_device(), base)
                (base / 'name').write_text('ptob-pps.-1\n')
                with self.assertRaisesRegex(ValueError, 'wrong GNSS PPS device'):
                    gnss_status.pps_device()

    def test_network_seed_quotes_hash_ssid_and_keeps_password_out_of_user_data(self):
        with tempfile.TemporaryDirectory() as root:
            profile = Path(root) / 'private.json'
            key = Path(root) / 'key.pub'
            key.write_text('ssh-ed25519 YWJj example-comment\n')
            password = 'synthetic-only : # " password'
            profile.write_text(json.dumps({'network': {'mode': 'wifi', 'ssid': '#test network',
                                                       'country': 'US', 'password': password}}))
            args = argparse.Namespace(hostname='example', username='example', timezone='Etc/UTC',
                                      wifi_profile=profile, ssh_public_key=[key], ntp_allow=[])
            user_data, network, _ = build_image.seed(args)
            self.assertEqual(network['network']['wifis']['wlan0']['access-points'],
                             {'#test network': {'password': password}})
            self.assertNotIn(password, json.dumps(user_data))
            self.assertFalse(user_data['ssh_pwauth'])
            self.assertEqual(user_data['users'][0]['ssh_authorized_keys'], ['ssh-ed25519 YWJj'])


if __name__ == '__main__':
    unittest.main()
