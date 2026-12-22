"""Offline CLI checks with disposable synthetic enrollment."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import contextlib
import io
import json
from pathlib import Path
import runpy
import sys
import tempfile
from types import SimpleNamespace
import unittest
from unittest.mock import patch

HERE = Path(__file__).resolve().parent
cli = runpy.run_path(str(HERE/'__main__.py'))
from protocol import Refused
from codec import Target, Kind, Record, enrollment, display


class Client:
    def __init__(self):
        self.fields = dict(generation=0,map_generation=0,map_state=1)
        self.sent = []

    def write(self,op,expected,data):
        self.sent.append((op,expected,data))
        return dict(generation=expected+1)


class CommandLine(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        self.config = root/'node.toml'
        self.config.write_text('name = "Roof"\nboot_mode = "GM"')
        self.key = root/'test.json'
        self.key.write_text(json.dumps(dict(group_id='0000000000000007',key_epoch=1,psk='ab'*32)))
        self.key.chmod(0o600)
        self.args = SimpleNamespace(action='provision',target='t096',silicon='0000000000000001',
                                    config=self.config,enrollment=self.key,generation=0,map_generation=0,
                                    name_map=None,empty_map=True)
        self.client = Client()

    def test_registry_required_before_enrollment(self):
        self.args.empty_map=False
        for target in ('t096','ht1'):
            self.args.target=target
            for rows in (None, {}, {'0000000000000002':dict(target=target,alias='Other')},
                         {self.args.silicon:dict(target='ss3',alias='Wrong')}):
                self.args.name_map=None
                if rows is not None:
                    self.args.name_map=self.key.with_name('registry.json')
                    self.args.name_map.write_text(json.dumps(dict(schema=1,devices=rows)))
                with self.assertRaises(Refused):
                    cli['execute'](self.args,self.client)
                self.assertFalse(self.client.sent)

    def test_registry_includes_peer_on_first_enrollment(self):
        self.args.empty_map=False
        self.args.name_map=self.key.with_name('registry.json')
        for target in ('t096','ht1'):
            self.client=Client()
            self.args.target=target
            devices={self.args.silicon:dict(target=target,alias='Local'),
                     '0000000000000002':dict(target='ss3',alias='Peer')}
            self.args.name_map.write_text(json.dumps(dict(schema=1,devices=devices)))
            cli['execute'](self.args,self.client)
            self.assertEqual(self.client.sent[-1][0],'M' if target=='t096' else 'E')
            names={1:'Local',2:'Peer'}
            expected=(display(Target.T096,Kind.MAP,1,1,1,names=names) if target=='t096'
                      else enrollment(Target.HT1,Record(1,1,7,1,1,1,'Roof',bytes.fromhex('ab'*32)),names=names))
            self.assertEqual(expected,self.client.sent[-1][2])

    def test_option_mapping_and_no_key_output(self):
        for target in ('t096','ht1'):
            self.args.target = target
            self.client = Client()
            out = io.StringIO()
            with contextlib.redirect_stdout(out),contextlib.redirect_stderr(out):
                cli['execute'](self.args,self.client)
            self.assertNotIn('ab'*32,out.getvalue())
            self.assertEqual(self.client.sent,[('E',0,enrollment(Target[target.upper()],
                Record(1,1,7,1,1,1,'Roof',bytes.fromhex('ab'*32))))])

    def test_battery_stages_map_after_enrollment(self):
        self.config.write_text('name = "Roof"\nbattery_installed = true')
        with contextlib.redirect_stderr(io.StringIO()):
            cli['execute'](self.args,self.client)
        self.assertEqual(self.client.sent[1],('M',0,display(Target.T096,Kind.MAP,1,1,1,battery=2)))

    def test_errors_before_any_write(self):
        self.key.chmod(0o644)
        with self.assertRaises(Refused):
            cli['execute'](self.args,self.client)
        self.key.chmod(0o600)
        link = self.key.with_name('link')
        link.symlink_to(self.key)
        with self.assertRaises(OSError):
            cli['credentials'](link)
        self.args.map_generation=1
        with self.assertRaises(Refused):
            cli['execute'](self.args,self.client)
        self.assertFalse(self.client.sent)

    def test_restart_destinations(self):
        for action,op in [('restart','B'),('bootloader','U')]:
            self.args.action=action
            sent=[]
            client=SimpleNamespace(fields={},boot='0123456789abcdef',send=sent.append)
            result=cli['execute'](self.args,client)
            self.assertEqual(sent,[op])
            self.assertEqual(result,dict(requested=action,previous_boot=client.boot))

    def test_dirty_receipt_never_opens_a_port(self):
        with patch.object(sys,'argv',['ptobctl','provision','--silicon',self.args.silicon,
                                      '--target','t096','--bundle',str(self.key.parent)]):
            (self.key.parent/'receipt.json').write_text(json.dumps(
                dict(common_image=True,storage_access='USB_SETUP_V1',source_dirty=True)))
            (self.key.parent/'inspection.json').write_text(json.dumps(dict(setup_storage=dict(
                protocol=4, phase='BEFORE_SERVICE',enrollment=[0xdf000,0xe1000],name_map=[0xd5000,0xd7000]))))
            errors = io.StringIO()
            with patch.dict(cli['main'].__globals__,audit=lambda p:dict(target='t096',profile='MESH'),
                            verify_bundle=lambda p:None,connect=lambda *args:self.fail('USB accessed')):
                with self.assertRaises(SystemExit),contextlib.redirect_stderr(errors):
                    cli['main']()
            self.assertIn('clean-source',errors.getvalue())


if __name__=='__main__':
    unittest.main()
