"""Copyright 2026 Jonathan Yantis. MIT. Offline bridge reboot coverage."""
import hashlib
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'tools'))
import bridge_mode as mode
import bridge_boot as boot
sys.path.pop(0)


class BridgeBootTests(unittest.TestCase):
    def setUp(self):
        binding = dict(device_id='01',particle_id='02',gps_mac='remote',peer='gps',
                       source='a'*64,version='0.7.1-bridge',uart='/dev/ttyAMA0')
        client = (Path(__file__).resolve().parents[1]/'bridge/client.conf').read_text()
        profile = dict(binding=binding,serial='pi',image_id='image',
                       client_sha256=hashlib.sha256(client.encode()).hexdigest())
        rx = dict(device_id='01',particle_id='02',uart='/dev/ttyAMA0',allowed_sources=['a'*64])
        self.cfg = dict(profile=profile,receiver=rx,token='e'*32,base=mode.PPS,
                        client=client,serial='pi',image='image')

    def test_isolated_before_chrony(self):
        text = boot.prepare(**self.cfg)
        self.assertNotIn('refclock PPS',text)
        self.assertIn('maxslewrate 60',text)

    def test_signed_phase_adjustment(self):
        b = self.cfg['profile']['binding']
        b.update(version='0.7.3-bridge', gm_phase_ns=5000)
        boot.prepare(**self.cfg)
        for bad in (True, 0.5, '5000', -10001, 10001, None):
            b['gm_phase_ns'] = bad
            with self.assertRaises(ValueError):
                boot.prepare(**self.cfg)

    def test_binding_change(self):
        for k in ('token','serial','image','client','base'):
            with self.subTest(k=k), self.assertRaises(RuntimeError):
                boot.prepare(**dict(self.cfg,**{k:'another'}))
        self.cfg['receiver']['allowed_sources'] = ['b'*64]
        with self.assertRaises(RuntimeError):
            boot.prepare(**self.cfg)

    def test_no_durable_runtime_grant(self):
        for k in ('boot','pi_boot','epoch','trial','context','client_pid','chrony_pid'):
            self.cfg['profile']['binding'][k] = 1
            with self.assertRaises(RuntimeError):
                boot.prepare(**self.cfg)
            del self.cfg['profile']['binding'][k]

    def test_only_safe_directions(self):
        with tempfile.TemporaryDirectory() as d:
            p=Path(d)/'direction'
            self.assertEqual(mode.saved_mode(p),'ptp-shadow')
            for role in ('receive','ptp-shadow'):
                mode.remember(p,role)
                self.assertEqual(mode.saved_mode(p),role)
            for value in ('announce','gm','gm-trial','','receive\ngm'):
                with self.assertRaises(RuntimeError):
                    mode.remember(p,value)
                p.write_text(value)
                with self.assertRaises(RuntimeError):
                    mode.saved_mode(p)
