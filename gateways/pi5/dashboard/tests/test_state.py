"""Authority and observation-boundary checks. Copyright 2026 Jonathan Yantis. MIT."""
import importlib.util
from pathlib import Path
import unittest
import sys
import json
import sqlite3
import tempfile
from unittest.mock import Mock, patch

sys.path.insert(0, str(Path(__file__).parents[1]))

spec = importlib.util.spec_from_file_location('collector', Path(__file__).parents[1] / 'collector.py')
c = importlib.util.module_from_spec(spec)
spec.loader.exec_module(c)


class StateTests(unittest.TestCase):
    def test_guard_feed_captures_between_dashboard_queries(self):
        binding = dict(device_id='dev', particle_id='board', allowed_sources=['image'])
        reader = c.Receiver(binding)
        reader.fd = 7
        def line(n):
            return (json.dumps(dict(target='mhat-b504e', device_id='dev', particle_id='board',
                    source='image', boot='abcd'*4, following=True, clock_valid=True,
                    rx=n, authenticated=n, rejected=0, pps_emitted=n, pps_rejected=0,
                    pps_armed=1, offer_valid=1, uptime_ms=n*1000))+'\n').encode()
        def poll(data):
            with patch.object(c.select, 'select', side_effect=[([7], [], []), ([], [], [])]), \
                 patch.object(c.os, 'read', return_value=data), \
                 patch.object(c.time, 'CLOCK_BOOTTIME', c.time.CLOCK_MONOTONIC, create=True):
                return reader.poll()
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/'guard.json'
            feed = c.GuardFeed(path)
            pps = dict(sequence=13, fresh=True, present=True)
            for n in (1, 2, 3):
                feed.publish(reader, poll(line(n)), pps, 100+n, 100, [], {}, True)
                snap = json.loads(path.read_text())
                self.assertEqual(snap['uart_sequence'], n)
                self.assertEqual(snap['chrony_boottime_s'], 100)
                self.assertEqual(snap['receiver']['data']['uptime_ms'], n*1000)
            # Rejected and backlogged records must leave a visible sequence gap.
            data = b'{"untrusted":"private"}\n'+b''.join(line(n) for n in range(4, 11))
            feed.publish(reader, poll(data), pps, 111, 110, [], {}, True)
            snap = json.loads(path.read_text())
            self.assertEqual(snap['uart_sequence'], 11)
            self.assertEqual(len(snap['receipts']), 8)
            self.assertIsNone(snap['receipts'][0]['data'])
            self.assertNotIn('private', path.read_text())

    def test_source_reporting_never_treats_route_placeholder_as_gm(self):
        tracker=c.SourceTracker()
        tracker.update(dict(fresh=False),'2026-01-01T00:00:00Z')
        r=dict(fresh=True,data=dict(boot='test-boot',path=['0000000000000001'],
                                   following=False,clock_valid=False,offer_valid=0,
                                   acquisition=[4,2,0]+[0]*17))
        s=tracker.update(r,'2026-01-01T00:00:00Z')
        self.assertIsNone(s['root']);self.assertFalse(s['current'])
        self.assertEqual(s['parent'],'0000000000000002')
        self.assertEqual([e['event'] for e in s['changes']],['Receiver first observed'])
        r['data'].update(following=True,clock_valid=True,offer_valid=1,uptime_ms=2000,
                         clock_source=dict(valid=True,root='0000000000000003',root_boot='boot-1',
                                           epoch=1,last_valid_ms=2000))
        self.assertTrue(tracker.update(r,'2026-01-01T00:00:02Z')['current'])
        r['data']['clock_valid']=False;r['data']['uptime_ms']=5000
        r['data']['clock_source']['valid']=False
        s=tracker.update(r,'2026-01-01T00:00:05Z')
        self.assertFalse(s['current']);self.assertEqual(s['last_valid_age_s'],3)
        self.assertEqual(s['root'],'0000000000000003')
        self.assertEqual(s['changes'][-1]['event'],'Timing withdrawn')
        r['fresh']=False;r['data']['discovery']=dict(reports=[dict(fresh=True)])
        self.assertFalse(tracker.update(r,'2026-01-01T00:00:06Z')['reports'][0]['fresh'])

    def test_ntp_selected_is_not_ptob_transfer(self):
        rows = c.sources('^,*,192.0.2.1,2,6,377,8,0.000001,0.000001,0.001\n')
        state = c.chain_state({'fresh':False}, {'fresh':True}, rows)
        self.assertFalse(state['complete'])
        self.assertFalse(state['pps_disciplined'])

    def test_stale_receiver_blocks_complete_chain(self):
        rows = c.sources('#,*,PTOB,0,0,377,1,0.000001,0.000001,0.000001\n')
        r = dict(fresh=False, data=dict(following=True, clock_valid=True, offer_valid=1))
        self.assertFalse(c.chain_state(r, {'fresh':True}, rows)['complete'])
        r['fresh'] = True
        state = c.chain_state(r, {'fresh':True}, rows)
        self.assertTrue(state['complete'])
        self.assertFalse(state['sub_microsecond_qualified'])
        self.assertFalse(c.chain_state(r, {'fresh':False}, rows)['complete'])
        r['data']['clock_valid']=False
        state=c.chain_state(r, {'fresh':True}, rows)
        self.assertFalse(state['pps_disciplined'])
        self.assertTrue(state['chrony_holdover'])

    def test_local_hold_and_recovery_never_grant_live_admission(self):
        rows = c.sources('#,*,PTOB,0,0,377,1,0.000001,0.000001,0.000001\n')
        for mode in ('active','tracking_dip'):
            rx=dict(fresh=True,data=dict(following=True,clock_valid=False,offer_valid=0,
                                         pps_loss=dict(hold={mode:True})))
            view=c.chain_state(rx,dict(fresh=True),rows)
            self.assertFalse(view['admitted'])
            self.assertFalse(view['complete'])

    def test_cached_pps_assert_waits_for_a_real_new_edge_after_restart(self):
        values={'/sys/class/pps/pps1/name':'ptob-pps',
                '/sys/class/pps/pps1/assert':'1000.000000001#10'}
        class Node:
            def __init__(self,p):self.p=str(p)
            @property
            def name(self):return self.p.rsplit('/',1)[-1]
            def resolve(self,strict):return Node('/dev/pps1')
            def __truediv__(self,v):return Node(self.p+'/'+str(v))
            def read_text(self):return values[self.p]
        pps=c.PPS()
        with patch.object(c,'Path',Node):
            self.assertFalse(pps.poll(100)['fresh'])
            self.assertFalse(pps.poll(101)['fresh'])
            values['/sys/class/pps/pps1/assert']='1001.000000001#11'
            self.assertTrue(pps.poll(102)['fresh'])
            self.assertFalse(pps.poll(103.6)['fresh'])
            values['/sys/class/pps/pps1/assert']='1003.000000001#12'
            resumed=pps.poll(104)
            self.assertTrue(resumed['gap_interval'])
            self.assertEqual(resumed['observed_interval_s'],2)
            self.assertIsNone(resumed['period_error_ns'])
            self.assertEqual(resumed['gap_count'],1)
            self.assertEqual(resumed['last_gap']['approx_missing'],1)
            values['/sys/class/pps/pps1/assert']='1004.000000001#13'
            self.assertEqual(pps.poll(105)['last_gap'],resumed['last_gap'])
            values['/sys/class/pps/pps1/assert']='1006.000000001#15'
            jumped=pps.poll(107)
            self.assertEqual((jumped['gap_count'],jumped['sequence_breaks']),(1,1))
            values['/sys/class/pps/pps1/assert']='1009.000000001#16'
            self.assertEqual(pps.poll(108)['gap_count'],1)

    def test_normal_service_stop_commits_the_pending_history_batch(self):
        with tempfile.TemporaryDirectory() as directory:
            base=Path(directory);config=base/'config.json';config.write_text('{}')
            receiver=Mock(fd=None, generation=1, sequence=1, receipts=[])
            receiver.poll.return_value=dict(fresh=True,age_s=0,error=None,data=dict(following=True,clock_valid=True,offer_valid=1))
            pps=Mock();pps.poll.return_value=dict(fresh=True,phase_ns=1,sequence=1,present=True)
            worker=Mock();future=worker.submit.return_value;future.done.return_value=True
            observed={k:dict(ok=True,text=v,error=None) for k,v in dict(
                sources='#,*,PTOB,0,0,377,0,0,0,0',tracking='',sourcestats='').items()}
            future.result.return_value=(observed,1)
            signals={};calls=[]
            def sleep(_):
                calls.append(1)
                if len(calls)==2:signals[c.signal.SIGTERM](0,None)
            with patch.object(sys,'argv',['collector','--config',str(config),'--state',str(base/'status.json'),'--history',str(base/'history.sqlite3')]), \
                 patch.object(c,'Receiver',return_value=receiver),patch.object(c,'PPS',return_value=pps), \
                 patch.object(c,'ThreadPoolExecutor',return_value=worker),patch.object(c.signal,'signal',side_effect=lambda sig,fn:signals.update({sig:fn})), \
                 patch.object(c.time,'sleep',side_effect=sleep),patch.object(c.time,'monotonic',return_value=100), \
                 patch.object(c.time,'CLOCK_BOOTTIME',1,create=True),patch.object(c.time,'clock_gettime',return_value=100):
                c.main()
            db=sqlite3.connect(base/'history.sqlite3')
            try:self.assertEqual(db.execute('SELECT count(*) FROM samples').fetchone()[0],1)
            finally:db.close()
            worker.shutdown.assert_called_once_with(wait=True)

    def test_reject_other_module_and_source(self):
        # Synthetic identity is deliberately not an actual factory binding.
        b = dict(device_id='test-module', particle_id='test-particle', allowed_sources=['test-source'])
        r = dict(target='mhat-b504e', device_id='wrong-module', particle_id='test-particle', source='test-source')
        with self.assertRaises(ValueError): c.receiver_view(r,b)
        r['device_id']='test-module'
        r['source']='wrong-source'
        with self.assertRaises(ValueError): c.receiver_view(r,b)
        r['source']='test-source'
        r.update(boot='0000000000000001', following=False, clock_valid=False,
                 rx=0, authenticated=0, rejected=0, pps_emitted=0, pps_rejected=0, pps_armed=0, offer_valid=0)
        self.assertNotIn('device_id',c.receiver_view(r,b))
        r.update(pps_trace=[4,1,0,0,0,0,81000],pps_loss=dict(missed=1,last_flags=17),
                 age_policy=dict(limit_us=300000,control_us=250000))
        self.assertEqual(c.receiver_view(r,b)['pps_loss'],r['pps_loss'])
        self.assertEqual(c.receiver_view(r,b)['pps_trace'],r['pps_trace'])
        self.assertEqual(c.receiver_view(r,b)['age_policy'],r['age_policy'])
        r['clock_valid']='false'
        with self.assertRaises(ValueError): c.receiver_view(r,b)


if __name__ == '__main__': unittest.main()
