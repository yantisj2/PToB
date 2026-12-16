"""Offline regression tests. Copyright (c) 2026 Jonathan Yantis. MIT."""
from pathlib import Path
from tempfile import TemporaryDirectory
import json
import socket
import struct
import unittest
from unittest.mock import Mock,patch
from .diagnostics import Diagnostics, NS, context
from .observer import tail_lines, ptp_packet
from .prediction import Predictor
from .packets import Pairs
from .trace import Trace,health_reason
from .monitor import encode


def marker(i,shift=0):
    raw=(i+1)*NS
    phc=raw+1_800_000_000*NS+shift
    def anchor(t):
        return [raw+t-5,phc+t,raw+t+5,0]
    return dict(t='mark',via='mailbox',x=(2**32-2-i*25_000_000)%2**32,
                cycle=raw//5,segment=0,usable=True,raw0=raw-40,rawp=raw+40,raw1=raw+100,
                phc0=anchor(-60),phcp=anchor(60),phc1=anchor(120))


class RapidRegression(unittest.TestCase):
    def test_paired_observer_closure(self):
        from .rapid import observer_check
        rows=[dict(t='hello',raw_ns=1,run='trial',target='gps',source_sha256='abc'),
              dict(t='sync',raw_ns=2,rx_ns=456),dict(t='bye',raw_ns=3)]
        receipt=dict(stream=dict(hello=1,sync=1,rx=1,bye=1))
        def check(r):
            return observer_check(r,'gps','trial','abc',receipt)
        self.assertTrue(all(check(rows).values()))
        self.assertFalse(check(rows[:-1])['complete'])
        self.assertFalse(check(rows[::2])['counts_match'])
        self.assertFalse(check(rows[::-1])['ordered'])
        self.assertFalse(check([dict(rows[0],target='ble'),*rows[1:]])['identity'])

    def test_guard_must_still_be_ready_after_baseline(self):
        from .session import observer_ready
        healthy=dict(running=True,age=.2,ready=True)
        row=dict(t='health',server=healthy,transfer=healthy,carrier='1',info={})
        self.assertTrue(observer_ready(row))
        for bad in (dict(server=dict(healthy,ready=False)),dict(info=dict(eligible=False)),
                    dict(transfer=dict(healthy,age=4)),dict(carrier='0'),dict(t='health_error')):
            self.assertFalse(observer_ready(dict(row,**bad)))

    def test_only_primary_ptp_multicast(self):
        from .observer import join_ptp
        sock=Mock()
        with patch.object(socket,'if_nametoindex',return_value=7) as index:
            join_ptp(sock)
            index.assert_called_once_with('eth0')
        sock.setsockopt.assert_called_once_with(263,1,struct.pack('=iHH8s',7,0,6,bytes.fromhex('011b19000000')))

    def test_receiver_not_inferred_from_server(self):
        from .rapid import reception
        def health(i,on=False):
            return dict(t='health',raw_ns=i*NS,server=dict(running=on,age=0),ptp_multicast=[['group']])
        def frame(i,seq):
            return dict(t='sync',raw_ns=i*NS+1,rx_ns=1,seq=seq)
        rows=[dict(t='hello',raw_ns=0,independent_rx=True),health(1,True),frame(1,10),
              health(2),frame(2,11),health(3),frame(3,12),health(5),frame(5,13),
              dict(t='health_error',raw_ns=5*NS+2),health(6),health(7,True)]
        r=reception(rows)
        self.assertEqual((r['withdrawn_samples'],r['member_while_withdrawn']),(4,4))
        self.assertEqual((r['sync_between_off_samples'],r['stamped_between_off_samples']),(1,1))
        self.assertEqual(len(r['interior_sync_gaps_over_500ms']),3)
        self.assertIsNone(r['after'])

    def test_both_receive_directions_and_recovery(self):
        t=Trace('ble')
        for side in ('ble','gps'):
            t.common_event(side,dict(t='hello',raw_ns=1))
            t.common_event(side,dict(t='gpio',raw_ns=NS,value='1.000000000#1'))
            self.assertIn((side,'peer Sync gap'),t.open)
            t.common_event(side,dict(t='sync',raw_ns=NS+1,rx_ns=1000))
            self.assertNotIn((side,'peer Sync gap'),t.open)
            self.assertEqual(t.common[1][side]['rx_stamped'],1)

    def test_one_hour_cache_and_late_update(self):
        from .monitor import Cache
        from .observer import MAX_OBSERVER_S
        t=Trace('ble')
        t.first=t.last=0
        t.bucket(MAX_OBSERVER_S*NS)['marks']=4
        with self.assertRaises(ValueError):
            t.bucket((MAX_OBSERVER_S+60)*NS)
        run=Mock(trace=t)
        run.refresh.side_effect=t.view
        c=Cache(run)
        c.publish()
        first=json.loads(c.response(0))
        self.assertEqual(len(first['bins']),3805)
        first_rev=int(first['revision'])
        t.bucket(2000*NS)['marks']=3
        c.publish()
        second=json.loads(c.response(3805,first_rev))
        self.assertEqual(second['from'],2000)
        self.assertEqual(second['bins'][0]['marks'],3)
        self.assertEqual(second['bins'][-1]['marks'],4)
        self.assertFalse(json.loads(c.response(3805,int(second['revision'])))['bins'])

    def test_local_hold_is_not_counted_as_live_or_missed(self):
        from .rapid import receiver_diagnostics
        def row(ms,n,boot='b'):
            h=dict(entries=n+1,pulses=n,hard_stops=0,last_tick=ms*16000,last_age_us=350000)
            return dict(uptime_ms=ms,boot=boot,source='s',pps_loss=dict(missed=0,hold=h))
        d=receiver_diagnostics([row(1000,4),row(3000,6),row(4000,6),row(1000,0,'new')])
        self.assertEqual((d['missed'],d['hold']['pulses'],d['hold']['missing_earlier_ages']),(0,2,1))
        self.assertEqual(len(d['held_rises']),1)
        self.assertEqual(d['policy_us'],{})
        self.assertIsNone(receiver_diagnostics([])['hold'])

    def test_miss_flags_do_not_backfill_unknown_slots(self):
        from .rapid import receiver_diagnostics
        def row(ms,n,boot='b'):
            return dict(uptime_ms=ms,boot=boot,source='s',
                        pps_loss=dict(missed=n,last_flags=17,last_due_tick=16,last_revision=7))
        d=receiver_diagnostics([row(1000,1),row(4100,4),row(5100,4),row(500,0,'next')])
        self.assertEqual((d['missed'],d['missing_earlier_flags'],d['resets']),(3,2,1))
        self.assertEqual(len(d['events']),1)
        self.assertIsNone(receiver_diagnostics([])['missed'])
        self.assertIsNone(receiver_diagnostics([row(100,0),row(500,0,'next')])['missed'])

    def test_policy_intervals_exclude_restarts_and_keep_counter_wrap(self):
        from .rapid import receiver_diagnostics
        def row(ms,n):
            return dict(uptime_ms=ms,boot='b',source='s',age_policy=dict(limit_us=300000,
                control_us=250000,observed_us=n,live_us=n,control_live_us=n,skipped=0))
        result=receiver_diagnostics([row(1000,2**32-500000),row(2000,500000),row(3000,20000)])
        self.assertEqual(result['policy_us']['observed_us'],1000000)
        self.assertEqual(result['policy_us']['excluded_intervals'],1)

    def test_future_readings_do_not_move_forecast(self):
        p=Predictor()
        for i in range(8):
            self.assertEqual(p.sample(marker(i))['reason'],'warmup')
        sample=p.sample(marker(8,500))
        for key in ('direct','host'):
            self.assertEqual(sample[key+'_ns'],-500)
            self.assertEqual(sample[key+'_outside_ns'],440)
        p.sample(marker(9,60_000_000))
        self.assertEqual(sample['direct_ns'],-500)

    def test_discontinuity_and_bad_read(self):
        p=Predictor()
        for i in range(10):
            p.sample(marker(i))
        self.assertEqual(p.sample(marker(10,4*NS))['reason'],'PHC step candidate')
        self.assertEqual(p.sample(marker(11,4*NS))['n'],1)
        self.assertEqual(p.sample(dict(marker(12),phcp=[1,0,2,5]))['reason'],'read or ordering failure')
        self.assertEqual(p.sample(marker(13))['n'],0)
        self.assertEqual(p.sample({})['reason'],'unavailable')

    def test_silent_kernel_and_recovery(self):
        d=Diagnostics()
        d.feed(json.dumps(dict(t='start',enable_raw0_ns=0,enable_raw1_ns=1)))
        d.feed(json.dumps(dict(t='edge',x=2**32-2-25_000_000,raw_ns=NS+100)))
        d.advance(1_700_000_000)
        self.assertIn('kpps overdue',d.active)
        self.assertNotIn('edge overdue',d.active)
        d.feed(json.dumps({'t':'kpps','raw_ns':2*NS,'assert':'123.000000001#1'}))
        self.assertNotIn('kpps overdue',d.active)
        self.assertIn('mark overdue',d.active)
        d.feed(json.dumps(dict(t='miss',raw_timeout=2*NS)))
        self.assertIn('marker timeout',d.active)
        d.feed(json.dumps(marker(1)))
        self.assertNotIn('marker timeout',d.active)
        self.assertNotIn('mark overdue',d.active)

    def test_partial_tail_and_disconnected_viewer(self):
        with TemporaryDirectory() as tmp:
            f=Path(tmp)/'file'
            f.write_bytes(b'1\n22')
            self.assertEqual(list(tail_lines(f,0)),[(2,'1\n')])
            with f.open('ab') as out:
                out.write(b'2\n3\n')
            self.assertEqual(list(tail_lines(f,2)),[(6,'222\n'),(8,'3\n')])
            with self.assertRaises(ValueError):
                list(tail_lines(f,3))
            with self.assertRaises(ValueError):
                list(tail_lines(f,9))

    def test_utc_age(self):
        st=dict(age=1,running=True,ready=True)
        r=dict(raw_ns=5*NS,transfer=st,server=st,carrier='1',
               fix=dict(time='2026-01-01',mode=3,raw_ns=NS),chrony=['#,*,GPPS,0'])
        self.assertEqual(health_reason(r,'gps'),'stale UTC')
        r['fix']['raw_ns']=4*NS
        self.assertEqual(health_reason(r,'gps'),'ready')

    def test_mismatched_follow_up(self):
        a=Pairs()
        row=dict(t='sync',seq=2,source='a',domain=24,raw_ns=5,two_step=True,rx_ns=123,correction_scaled_ns=0)
        a.feed(row)
        a.feed(dict(row,t='follow',domain=1))
        a.feed(dict(row,t='follow',source='b'))
        a.expire(NS)
        self.assertEqual(a.count['unmatched_follow'],2)
        self.assertEqual(a.count['unmatched_sync'],1)
        self.assertFalse(a.count['matched'])

    def test_parse_hardware_receive_and_correction(self):
        frame=bytearray(58)
        frame[6:12]=peer=b'abcdef'
        frame[12:19]=b'\x88\xf7\x00\x02\x00\x2c\x18'
        frame[20]=2
        frame[22:30]=(-32768).to_bytes(8,'big',signed=True)
        raw=[(socket.SOL_SOCKET,37,struct.pack('=6q',0,0,0,0,123,9))]
        self.assertIsNone(ptp_packet(frame,raw,b'123456'))
        self.assertIsNone(ptp_packet(frame,raw,peer,22))
        one=ptp_packet(frame,raw,peer)
        self.assertEqual(one['rx_ns'],123*NS+9)
        a=Pairs()
        a.feed(dict(one,raw_ns=3))
        result=a.feed(dict(one,t='follow',raw_ns=4,origin_ns=123*NS))
        self.assertEqual(result['rx_minus_origin_ns'],10)

    def test_gpio_and_guard_are_distinct(self):
        t=Trace('gps')
        t.common_event('ble',dict(t='gpio',value='1.000000000#1',raw_ns=1))
        t.common_event('ble',dict(t='sync',raw_ns=2*NS))
        self.assertIn(('ble','GPIO overdue'),t.open)
        t.common_event('ble',dict(t='gpio',value='3.000000000#2',raw_ns=2*NS+20))
        self.assertFalse(t.open)
        self.assertEqual(len(t.peer_incidents),1)
        self.assertTrue(context(t.peer_incidents[0],0,4*NS)['clipped_before'])

    def test_js_time_precision(self):
        n=1_800_000_000*NS+256
        self.assertEqual(json.loads(encode(dict(anchor=[n],time=n))),dict(anchor=[str(n)],time=str(n)))
