"""Synthetic PPS and LoRa observations. Copyright (c) 2026 Jonathan Yantis. MIT."""
import unittest
from lora_calibration import summarize


def capture():
    common = dict(source='synthetic', boot='1')
    for i in range(601):
        yield dict(common, found=True, edge_epoch=7, edge_tick=(i+1)*16000000, sequence=i+1,
                   association=1, reference_seen=True, reference_fix=True, reference_pps=True,
                   rmc_utc_us=(1000+i)*1000000, arrival_us=i*1000000, rmc_at_us=i*1000000+50000)
        if i%15 == 0 and i < 600:
            yield dict(common, diag=1, schedule=9, precision_sf=10, emitter='2', emitter_boot='3',
                       stream=4, source_epoch=5, capture_epoch=7, event_delay_ns=0,
                       accepted=i//15+1, transmitter=False, event_tick=(i+1)*16000000+8000000,
                       event_ns=(1000+i)*1000000000+450000000+(300 if i>=300 else 0))


class Calibration(unittest.TestCase):
    def test_timer_rate_and_gap(self):
        rows = list(capture())
        for row in rows:
            if row.get('found'):
                row['edge_tick'] += 16 * row['sequence']
                if row['sequence'] == 301:
                    row['reference_fix'] = False
        timer = summarize(rows)['timer_vs_pps']
        self.assertEqual((timer['intervals'], timer['adjacent_intervals']), (38, 36))
        self.assertEqual(timer['discontinuities'], 1)
        self.assertEqual(timer['median_ppb'], 1000)
        self.assertEqual(timer['max_step_ppb'], 0)

    def test_frozen(self):
        rows = list(capture())
        result = summarize(rows)
        self.assertEqual(result['candidate_usb_payload'], 'lora mr 02faf080')
        self.assertEqual(result['held_out']['rms_ns'],300)
        rows[2]['reference_hold'] = True
        self.assertNotIn('candidate_usb_payload',summarize(rows))
        rows[-1]['boot']='2'
        with self.assertRaises(ValueError):
            summarize(rows)

    def test_delivered(self):
        rows = list(capture())
        with self.assertRaises(ValueError):
            summarize(rows, start=1000)
        for row in rows:
            if row.get('found'):
                row.update(map_valid=True, input='LORA', utc_ns=row['rmc_utc_us']*1000+250,
                           parent='2', parent_boot='3', root_epoch=5, applied_lora_delay_ns=50000000)
            else:
                row.update(event_delay_ns=50000000)
        rows[0]['map_valid'] = False
        rows[2]['input'] = 'BLE'
        rows[3]['parent'] = '4'
        rows[4]['reference_fix'] = False
        result = summarize(rows, start=1000)['window']
        self.assertEqual(result['delivered_minus_pps']['rms_ns'],250)
        self.assertEqual(result['delivered_minus_pps']['n'],597)
        self.assertEqual(result['missing_or_invalid_pps'],1200)
        self.assertEqual(result['excluded'],dict(no_map=1,other_input=1,other_context=1))
        rows[1]['stream'] = 3
        with self.assertRaises(ValueError):
            summarize(rows, start=1000)
        self.assertEqual(summarize(rows, stream=4)['observed_pairs'],39)

    def test_uncommissioned_label(self):
        rows = list(capture())
        for row in rows:
            if row.get('found'):
                row['association'] = 0
                row['rmc_utc_us'] += 1000000
        self.assertEqual(summarize(rows)['positioned_edges'], 0)
        relative = summarize(rows, relative=True)
        self.assertEqual(relative['basis'], 'relative_pps_phase')
        self.assertEqual(relative['estimated_delay_ns'], 50000000)
        self.assertEqual(relative['held_out']['rms_ns'], 300)
