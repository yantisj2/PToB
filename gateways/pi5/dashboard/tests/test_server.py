"""Guard readiness is independent from supervisor liveness. Jonathan Yantis. MIT."""
import json
import gzip
import io
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import server


class GuardStatusTests(unittest.TestCase):
    def setUp(self):
        clock=patch.object(server.time,'CLOCK_BOOTTIME',7,create=True)
        clock.start()
        self.addCleanup(clock.stop)

    def test_running_transfer_without_ready_field_and_explicit_serving_gate(self):
        with tempfile.TemporaryDirectory() as directory:
            base=Path(directory)
            (base/'transfer.json').write_text(json.dumps(dict(observed_boottime_s=99.5,running=True,tai_offset_s=37)))
            (base/'server.json').write_text(json.dumps(dict(observed_boottime_s=99.8,running=False,ready=False,reason='source unavailable')))
            with patch.object(server,'CLOCK_STATE',base),patch.object(server.time,'clock_gettime',return_value=100):
                data=server.clock_chain_status()
            self.assertTrue(data['transfer']['fresh'])
            self.assertTrue(data['transfer']['running'])
            self.assertIsNone(data['transfer']['ready'])
            self.assertTrue(data['server']['fresh'])
            self.assertFalse(data['server']['ready'])
            self.assertEqual(data['server']['reason'],'source unavailable')

    def test_local_pps_mode_expires_with_guard_observation(self):
        with tempfile.TemporaryDirectory() as directory:
            base = Path(directory)
            row = dict(observed_boottime_s=99.5, running=True, ready=True,
                       source_mode='local PPS holdover', local_continuity_s=1.25,
                       live_guard_reason='admitted PPS/chrony path unavailable', edge_sequence=333)
            (base/'server.json').write_text(json.dumps(row))
            with patch.object(server, 'CLOCK_STATE', base), \
                    patch.object(server.time, 'clock_gettime', side_effect=[100, 102]):
                current = server.clock_chain_status()['server']
                expired = server.clock_chain_status()['server']
            self.assertEqual(current['source_mode'], row['source_mode'])
            self.assertEqual(current['local_continuity_s'], 1.25)
            self.assertNotIn('source_mode', expired)

    def test_cached_future_and_nonfinite_observations_never_become_current(self):
        with tempfile.TemporaryDirectory() as directory:
            base=Path(directory)
            for stamp in (97.9,101,True,None,float('nan'),10**400):
                (base/'server.json').write_text(json.dumps(dict(observed_boottime_s=stamp,running=True,ready=True)))
                with patch.object(server,'CLOCK_STATE',base),patch.object(server.time,'clock_gettime',return_value=100):
                    data=server.clock_chain_status()
                self.assertFalse(data['server']['fresh'])
                self.assertFalse(data['transfer']['fresh'])
                json.dumps(data,allow_nan=False)

    def test_missing_or_malformed_guard_does_not_hide_the_rest_of_status(self):
        with tempfile.TemporaryDirectory() as directory:
            base=Path(directory)
            for text in ('[1,2]','{incomplete','null'):
                (base/'server.json').write_text(text)
                with patch.object(server,'CLOCK_STATE',base):data=server.clock_chain_status()
                self.assertFalse(data['server']['fresh'])
                self.assertEqual(data['server']['reason'],'Guard observation unavailable')

    def test_current_status_never_accepts_future_invalid_or_old_timestamps(self):
        with patch.object(server.time,'clock_gettime',return_value=100):
            for stamp in (96.9,100.1,True,None,float('nan'),10**400):
                state=server.status_freshness(dict(observed_boottime_s=stamp,chain=dict(complete=True)))
                self.assertTrue(state['stale'])
                self.assertFalse(state['chain']['complete'])
            self.assertFalse(server.status_freshness(dict(observed_boottime_s=99.5,chain={}))['stale'])

    def test_cached_history_age_advances_on_each_response(self):
        server.HISTORY_CACHE.clear()
        try:
            with patch.object(server,'read_history',return_value=dict(newest_mono_ms=99000)) as read, \
                 patch.object(server.time,'monotonic',return_value=1), \
                 patch.object(server.time,'clock_gettime',side_effect=[100,103]):
                self.assertEqual(server.history(300)['sample_age_s'],1)
                self.assertEqual(server.history(300)['sample_age_s'],4)
                read.assert_called_once()
        finally:server.HISTORY_CACHE.clear()

    def test_gzip_negotiation_honors_quality_and_explicit_refusal(self):
        for header in ('gzip','br, gzip','GZip; q=0.5','*;q=1'):
            self.assertTrue(server.accepts_gzip(header),header)
        for header in ('','br','gzip;q=0','gzip;q=0, *;q=1','gzip;q=invalid','gzip;q=nan'):
            self.assertFalse(server.accepts_gzip(header),header)

    def test_comparison_preserves_gaps_exports_entire_run_and_ignores_partial_append(self):
        run_id = 'gps-ble-aaaaaaaa'
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            index = path/'current.json'
            index.write_text(json.dumps(dict(run=run_id, state='running', t_ms=1_900_000)))
            rows = [dict(t_ms=100_000, residual_ns=20, eligible=True),
                    dict(t_ms=1_900_000, residual_ns=None, eligible=False)]
            (path/(run_id+'.jsonl')).write_text(''.join(json.dumps(row)+'\n' for row in rows)+'{"t_ms":')
            with patch.object(server, 'COMPARISON', path), patch.object(server.time, 'time_ns', return_value=1_906_000_000_000):
                data = server.comparison(300)
                self.assertEqual(data['run']['state'], 'stale')
                self.assertEqual(data['rows'], rows[-1:])
                self.assertEqual(server.comparison(300, export=True)['rows'], rows)
                index.write_text(json.dumps(dict(run='../foreign', state='running', t_ms=1_900_000)))
                with self.assertRaises(ValueError):
                    server.comparison(300)

    def test_http_compression_preserves_observations_and_content_length(self):
        class Response(server.Handler):
            def __init__(self,encoding):
                self.path='/api/status';self.headers={'Accept-Encoding':encoding}
                self.wfile=io.BytesIO();self.sent={}
            def send_response(self,code):self.code=code
            def send_header(self,k,v):self.sent[k]=v
            def end_headers(self):pass
        with tempfile.TemporaryDirectory() as directory:
            state=Path(directory)/'state.json'
            state.write_text(json.dumps(dict(observed_boottime_s=100,chain=dict(complete=True),synthetic='abcdef'*1000)))
            with patch.object(server,'STATE',state),patch.object(server,'clock_chain_status',return_value={}), \
                 patch.object(server.time,'clock_gettime',return_value=100):
                compressed=Response('gzip');compressed.do_GET()
                plain=Response('gzip;q=0');plain.do_GET()
            self.assertEqual(compressed.code,200)
            self.assertEqual(compressed.sent['Content-Encoding'],'gzip')
            self.assertEqual(compressed.sent['Vary'],'Accept-Encoding')
            self.assertEqual(int(compressed.sent['Content-Length']),len(compressed.wfile.getvalue()))
            self.assertNotIn('Content-Encoding',plain.sent)
            self.assertEqual(gzip.decompress(compressed.wfile.getvalue()),plain.wfile.getvalue())
            self.assertLess(len(compressed.wfile.getvalue()),len(plain.wfile.getvalue())//5)


if __name__=='__main__':unittest.main()
