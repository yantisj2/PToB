"""Offline attribution and completeness checks for a paired Pi run. MIT."""
import argparse
import json
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
from paired_capture import analyse


class PairedCaptureTests(unittest.TestCase):
    def test_preserves_native_receive_offsets_and_detects_a_missing_gpio_pulse(self):
        with tempfile.TemporaryDirectory() as directory:
            base = Path(directory)
            client_gpio = base / 'client-gpio.jsonl'
            server_gpio = base / 'server-gpio.jsonl'
            first = 1_000_125
            edges = ''.join(json.dumps({'assertion': f'{second}.000000100#{i}'})+'\n'
                            for i, second in enumerate((1001, 1002), start=30))
            for file in (client_gpio,server_gpio):
                file.write_text(edges)
            ptp = base / 'native.txt'
            ptp.write_text('\n'.join(f'ptp4l[{10.125+i/8:.3f}]: master offset -30 s2 freq +10 path delay 400'
                                     for i in range(16)))
            common = dict(run='gps-ble-00000000', mode='L2/P2P', restore='verified', completed=True,
                          qualified_start_ms=first, qualified_start_boot_s=10.125, end_boottime_s=12.125)
            client = base / 'client.json'
            server = base / 'server.json'
            data = [dict(t_ms=first+1000*i, boot_s=10.125+i, window_eligible=True, peer_verified=True,
                         local_pps_disciplined=True, source_guard_ready=True, portState='MASTER',
                         residual_ns=3000, bracket_ns=1600, peerMeanPathDelay='400',offsetFromMaster='-20.0',
                         pps_assertion_ns=(1000+i)*1_000_000_000+100, origin=['same source'])
                    for i in range(2)]
            client.write_text(json.dumps(dict(**common, role='client',profile='ble',samples=data)))
            server.write_text(json.dumps(dict(**common, role='server',profile='gps',samples=data)))
            args=argparse.Namespace(client=client,server=server,client_gpio=client_gpio,server_gpio=server_gpio,
                                    ptp_log=ptp,seconds=2,ptp_monotonic_to_boottime_s=0)
            report, rows = analyse(args)
            self.assertTrue(report['passed'])
            self.assertEqual(report['metrics']['ptob_minus_gps_phc']['mean_ns'],-3000)
            self.assertEqual(report['metrics']['ptp_native_receive_offset']['n'],16)
            self.assertEqual(report['metrics']['ptp_1hz_receive_offset']['n'],2)
            self.assertEqual(rows[1]['gps_gpio_phase_ns'],100)
            server_gpio.write_text(edges.splitlines()[0]+'\n')
            report, _ = analyse(args)
            self.assertFalse(report['passed'])
            self.assertEqual(report['observations']['pps_missing_server'],1)
            truncated = common | {'completed':False,'end_boottime_s':11.125}
            server.write_text(json.dumps(dict(**truncated,role='server',profile='gps',samples=data[:1])))
            report, _ = analyse(args)
            self.assertFalse(report['passed'])
            self.assertEqual(report['observations']['pps_missing_server'],0)
            self.assertEqual(report['observations']['server_observer_ended_early_s'],1)


if __name__ == '__main__':
    unittest.main()
