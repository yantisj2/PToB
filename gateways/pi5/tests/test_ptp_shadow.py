"""Reverse timing bench checks. Copyright 2026 Jonathan Yantis. MIT."""
from pathlib import Path
import struct
import re
import sys
import unittest
import zlib
from unittest.mock import patch
sys.path.insert(0, str(Path(__file__).parents[1]/'tools'))
import ptp_shadow as shadow
sys.path.pop(0)


class ReverseTests(unittest.TestCase):
    def test_compact_report(self):
        src = Path(__file__).resolve().parents[3]/'firmware/mhat/src/ptp_shadow.c'
        fields = re.findall(r'^\s+F\((\w+),', src.read_text(), re.M)
        self.assertEqual(fields, shadow.MH7_FIELDS)
        self.assertEqual(len(set(fields)), len(fields))
        data = dict(zip(fields, range(len(fields))))
        data.update(version='0.7.7-bridge', mode='gm-trial', hot=True,
                    serving=False, last_exit=['0000000000000000', 0, 0])
        wire = list(data.values())
        self.assertEqual(shadow.decode_report({'mh7':wire}), data)
        self.assertEqual(shadow.marker_period(data), .140)
        self.assertEqual(shadow.marker_period(dict(data,version='0.7.6-bridge')), .200)
        self.assertEqual(shadow.marker_period(dict(data,mode='ptp-shadow')), .200)
        for row in ([], {'mh7':wire[:-1]}, {'mh7':wire+[0]}, {'mh7':wire, 'edge':1},
                    {'mh7':list(dict(data,mode='ptp-shadow').values())},
                    {'mh7':list(dict(data,version='unknown').values())}):
            with self.assertRaises(RuntimeError):
                shadow.decode_report(row)
        self.assertEqual(shadow.decode_report({'edge':7}), {'edge':7})

    def test_parent(self):
        q = dict(portState='SLAVE', grandmasterIdentity='a', parentPortIdentity='a-1',
                 stepsRemoved='1', delayMechanism='1', ptpTimescale='1', currentUtcOffset='37',
                 leap59='0', leap61='0', logSyncInterval='-3', versionNumber='2',
                 offsetFromMaster='18.5', meanPathDelay='400', currentUtcOffsetValid='0')
        self.assertTrue(shadow.qualify(q, 'a'))
        for k, v in dict(portState='MASTER', grandmasterIdentity='b', parentPortIdentity='b-1',
                         leap61='1', leap59='1', currentUtcOffset='36', ptpTimescale='0',
                         stepsRemoved='2', offsetFromMaster='-20000', meanPathDelay='0').items():
            self.assertFalse(shadow.qualify(dict(q, **{k:v}), 'a'))

    def test_cross_read(self):
        left = dict(realtime_ns=100, offset_ns=50, bracket_ns=1)
        right = dict(left, realtime_ns=200, offset_ns=60)
        self.assertEqual(shadow.stamp(left, right, 150), 205)
        for bad in (dict(offset_ns=20000), dict(bracket_ns=2001),
                    dict(realtime_ns=149), dict(realtime_ns=200000000)):
            with self.assertRaises(ValueError):
                shadow.stamp(left, dict(right, **bad), 150)

    def test_outbound_phase_only(self):
        self.assertEqual(shadow.phase_adjustment({}), 0)
        with self.assertRaises(ValueError):
            shadow.phase_adjustment(dict(version='0.7.2-bridge',gm_phase_ns=5000))
        for ns in (-10000, 0, 5000, 10000):
            cfg = dict(version='0.7.3-bridge', gm_phase_ns=ns)
            self.assertEqual(shadow.phase_adjustment(cfg), ns)

    def test_fence(self):
        r = dict(target='mhat-b504e', mode='ptp-shadow', error=0, codec_fail=0,
                 gm=False, ble_tx=False, armed=False, serving=False, utc_traceable=False)
        self.assertTrue(shadow.passive(r))
        for k in r:
            self.assertFalse(shadow.passive(dict(r, **{k:True})))
            self.assertFalse(shadow.passive({f:v for f,v in r.items() if f != k}))

    def test_passive_resync(self):
        r = dict(target='mhat-b504e', mode='ptp-shadow', error=0, codec_fail=0,
                 gm=False, ble_tx=False, armed=False, serving=False, utc_traceable=False,
                 ready=False, rejected=14)
        self.assertFalse(shadow.passive_resync(r, None, False))
        self.assertTrue(shadow.passive_resync(r, 13, False))
        self.assertFalse(shadow.passive_resync(r, 14, False))
        self.assertTrue(shadow.passive_resync(r, 14, True))
        for change in (dict(ready=True),dict(mode='gm-trial'),dict(ble_tx=True),dict(error=1)):
            self.assertFalse(shadow.passive_resync(dict(r,**change), 13, True))

    def test_packet(self):
        msg = shadow.message(b'TAI1', 'ab', '88', 29, 7, 8, 9)
        fields = struct.unpack('<4sQQIQQQI', msg)
        self.assertEqual(fields, (b'TAI1',171,136,29,7,8,9,zlib.crc32(msg[:48])))

    def test_packet_age(self):
        u = shadow.Upstream(dict(peer='01'*8,gps_mac='02'*6,chrony_pid=1,client_pid=2))
        with patch.object(shadow, 'mono', return_value=10), patch.object(
                Path,'read_text', autospec=True, side_effect=lambda p: {
                    '/proc/1/comm':'chronyd','/proc/2/comm':'ptp4l',
                    '/sys/class/net/eth0/carrier':'1'}.get(str(p),'')):
            u.pmc = (9.9, {})
            pair = (9.9, dict(rx_ns=10))
            self.assertEqual(u.check(11, pair)['pair'],pair[1])
            for phc, received in [(9,pair),(280000010,pair),(11,None),(11,(9.7,pair[1]))]:
                with self.assertRaises(ValueError):
                    u.check(phc, received)
            u.pmc = (8.9, {})
            with self.assertRaises(ValueError):
                u.check(11, pair)

    def test_history(self):
        h = shadow.History()
        for i in range(40):
            row = h.update(dict(kind='withheld', elapsed=i, reason=str(i%2)))
        self.assertEqual(row['denials'],{'0':20, '1':20})
        self.assertEqual(len(row['transitions']),32)

class FutureTrialTests(unittest.TestCase):
    def test_no_implicit_trial(self):
        cfg=dict(boot='test',source='fixture',peer='sim',pi_boot='one')
        window=dict(cfg,until=101,epoch=2,context='lab')
        r=dict(mode='gm-trial',ble_tx=True,gm=True,serving=True,armed=False,ready=True,
               target='mhat-b504e',utc_traceable=False,error=0,codec_fail=0,epoch=2,context='lab')
        with patch.object(shadow.clocks,'boottime',return_value=100):
            self.assertFalse(shadow.passive(r))
            self.assertTrue(shadow.trial_report(r,cfg,window))
            active = dict(r, continuous=True, source_dwell=True)
            live = dict(window, continuous=True)
            current = dict(cfg, version='0.7.2-bridge')
            self.assertTrue(shadow.trial_report(active, current, live))
            self.assertFalse(shadow.trial_report(active, cfg, live))
            self.assertFalse(shadow.trial_report(active, current, window))
            self.assertFalse(shadow.trial_report(r, current, live))
            self.assertFalse(shadow.trial_report(active, current, dict(live, until=116)))
            self.assertFalse(shadow.trial_report(active, current, dict(live, until=100)))
            self.assertFalse(shadow.trial_report(dict(active, source_dwell=False), current, live))
            for k in window:
                self.assertFalse(shadow.trial_report(r,cfg,dict(window,**{k:0})))
            for k in r:
                self.assertFalse(shadow.trial_report({f:v for f,v in r.items() if f!=k},cfg,window))
