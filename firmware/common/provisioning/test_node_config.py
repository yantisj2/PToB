"""Offline node preferences through the real portable boot reader."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import ctypes as c
import sys
import unittest
from pathlib import Path
import test_store as db
from node_config import parse, stage, Target
from codec import ROOT, projection

sys.path.insert(0, str(ROOT/'firmware/t096/tools'))
from fixed500 import event_delay_ns

setUpModule = db.setUpModule
tearDownModule = db.tearDownModule
EXAMPLE = Path(__file__).with_name('node.example.toml').read_text(encoding='utf-8')


class NodeConfig(unittest.TestCase):
    def test_defaults_and_calibration(self):
        for target in Target:
            self.assertEqual(parse(EXAMPLE,target).boot_mode,'RC')
            self.assertEqual(parse('name = "Roof"',target).boot_mode,'RC')
        for target, delay in [('t096',102931911),('ht1',102932382)]:
            self.assertEqual(event_delay_ns(target),delay)
            for n in (-1_000_000_000,0,1_000_000_000):
                self.assertEqual(event_delay_ns(target,n),n)
            for n in (-1_000_000_001,1_000_000_001,True):
                with self.assertRaises(ValueError):
                    event_delay_ns(target,n)

    def test_reject_ambiguous_or_private_fields(self):
        for text in ('', 'name = " "', 'name = "🕒🕒🕒🕒🕒🕒🕒"', 'name = 5',
                     'name = "a"\nname = "b"', 'name = "a"\nboot_mode = "DC"',
                     'name = "a"\nbattery_installed = 1'):
            with self.assertRaises(ValueError):
                parse(text,Target.T096)
        for k in ('mesh_id','psk','factory_id','event_delay_ns','mode','screen_rotation'):
            with self.assertRaisesRegex(ValueError,'Unknown option') as error:
                parse(EXAMPLE + k + ' = "CANARY"',Target.T096)
            self.assertNotIn('CANARY',str(error.exception))
        for t in (Target.HV4,Target.W12,Target.N30):
            with self.assertRaises(ValueError):
                parse(EXAMPLE.replace('"RC"','"GM"'),t)
        with self.assertRaises(ValueError):
            parse(EXAMPLE+'battery_installed = true',Target.HT1)

    def test_boot_from_preferences(self):
        names = projection(ROOT/'registry/example.json')
        for target in Target:
            for device, mode in ((3,'GM'),(4,'RC')) if target in (Target.T096,Target.HT1) else ((4,'RC'),):
                with self.subTest(target=target,device=device,mode=mode):
                    text = f'name = "Roof {device}"\nboot_mode = "{mode}"'
                    if target == Target.T096:
                        text += '\nbattery_installed = false'
                    if target == Target.N30:
                        text += '\nscreen_rotation = "counterclockwise"'
                    pages = stage(text,target,device=device,generation=1,group_id=42,
                                  epoch=2,psk=db.FIRST.psk,names=names,map_generation=1,prefs_generation=1)
                    f = db.Fixture(target)
                    f.store.device = device
                    for kind, payload in pages.items():
                        self.assertTrue(f.write(payload,0,kind))
                    rt = db.Runtime()
                    keys = db.Keys((c.c_ubyte*32)(),c.pointer(db.Q()),c.pointer(db.U()))
                    self.assertEqual(db.lib.ps_boot(f.store,rt,keys),db.ACTIVE)
                    self.assertEqual((rt.name.decode(),rt.role),(f'Roof {device}',1 if mode=='GM' else 2))
                    self.assertEqual(rt.battery,0 if target==Target.T096 else -1)
                    if target == Target.N30:
                        self.assertFalse(rt.clockwise)
                    self.assertEqual(f.lookup(3),'TC-03')
                    self.assertEqual(keys.group[0],42)
                    f.store.device += 1
                    self.assertEqual(db.lib.ps_boot(f.store,rt,keys),0)


if __name__ == '__main__':
    unittest.main()
