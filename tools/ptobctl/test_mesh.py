"""Offline mesh CLI and public enrollment integration. No serial access."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import base64
import json
from pathlib import Path
import runpy
import subprocess
import sys
import tempfile
from types import SimpleNamespace
import unittest

HERE = Path(__file__).resolve().parent
cli = runpy.run_path(str(HERE/'__main__.py'))
from protocol import Refused
from codec import Target, Kind
from node_config import stage


class Mesh(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.file = Path(tmp.name)/'mesh.json'
        self.cmd('init', '--name', 'Lab')
        self.cmd('add', '--node', 'gm', '--target', 't096', '--role', 'GM', '--name', 'Roof')

    def cmd(self, action, *args, path=None, fail=False):
        result = subprocess.run([sys.executable, '-B', str(HERE), 'mesh', action,
                                 str(path or self.file), *args], text=True, capture_output=True)
        self.assertEqual(result.returncode != 0, fail, result.stderr)
        return None if fail else json.loads(result.stdout)

    def test_versions_and_binding(self):
        self.cmd('plan', '--node', 'gm', fail=True)
        self.cmd('bind','--node','gm','--target','ht1','--silicon','0000000000000001', fail=True)
        self.cmd('set','--node','gm','--name','A','--revision','1',fail=True)
        self.cmd('add','--node','bad','--name','Test','--role','GM','--target','n30',fail=True)
        self.cmd('add','--node','rc','--name','Test','--target','ht1')
        self.cmd('bind','--node','gm','--target','t096','--silicon','0000000000000001')
        self.cmd('bind','--node','rc','--target','ht1','--silicon','0000000000000001',fail=True)
        self.cmd('bind','--node','gm','--target','t096','--silicon','0000000000000002',fail=True)
        self.assertEqual(self.cmd('plan','--node','gm')['names'], {'0000000000000001':'Roof'})
        self.assertEqual(self.file.stat().st_mode & 0o777, 0o600)

    def test_hardware_intent(self):
        self.cmd('add','--node','v4','--target','hv4','--name','Field')
        self.assertEqual(self.cmd('show')['nodes'][1]['role'],'RC')
        self.cmd('set','--node','v4','--role','GM')
        self.cmd('bind','--node','v4','--target','hv4','--silicon','1234567890abcdef')
        self.assertIn('GNSS',self.cmd('plan','--node','v4')['blocked'])
        self.cmd('timing','--dual','on','--tx','v4',fail=True)
        self.cmd('timing','--dual','on','--tx','gm')
        self.cmd('set','--node','v4','--duty','hot','--rx','off')
        self.assertEqual(self.cmd('show')['tx'],'gm')
        self.cmd('projection','--node','v4','--revision',str(self.cmd('show')['revision']),fail=True)

    def test_sync(self):
        copy = self.file.with_name('copy.json')
        self.cmd('import','--from',str(self.file),path=copy)
        self.cmd('rename','--name','New',path=copy)
        self.assertEqual(self.cmd('import','--from',str(copy))['revision'],3)
        self.cmd('rename','--name','A')
        self.cmd('rename','--name','B',path=copy)
        self.cmd('import','--from',str(copy),fail=True)
        self.cmd('rename','--name','C',path=copy)
        self.cmd('import','--from',str(copy),fail=True)
        self.assertEqual(self.cmd('show')['name'],'A')

    def test_public_rotation(self):
        m=self.cmd('show')
        m['keyProfile']='ptob-public-v1'
        self.file.write_text(json.dumps(m))
        self.assertEqual(self.cmd('check')['epoch'],1)
        self.cmd('rotate-public', fail=True)
        self.assertEqual(self.cmd('rotate-public','--revision','2')['epoch'],2)
        self.cmd('rotate-public','--revision','3',fail=True)
        m['psk']='unexpected'
        self.file.write_text(json.dumps(m))
        self.cmd('check',fail=True)

    def test_guarded_public_setup(self):
        uid='0000000000000001'
        self.cmd('bind','--node','gm','--target','t096','--silicon',uid)
        args=SimpleNamespace(mesh=self.file,action='provision',node='gm',revision=3,public=False,
                             config=None,enrollment=None,name_map=None,empty_map=False,
                             target='t096',silicon=uid,generation=0,map_generation=0,replace=False)
        with self.assertRaises(Refused):
            cli['mesh_input'](args)
        args.public=True
        args.mesh_inputs=cli['mesh_input'](args)
        args.revision=2
        with self.assertRaises(Refused):
            cli['mesh_input'](args)
        args.revision=3
        args.silicon='0000000000000002'
        with self.assertRaises(Refused):
            cli['mesh_input'](args)
        args.silicon=uid
        writes=[]
        client=SimpleNamespace(fields=dict(generation=0,storage=1,map_state=1,map_generation=0),
                               write=lambda op,gen,data:writes.append((op,gen,data)))
        cli['execute'](args,client)
        pages=stage('name="Roof"\nboot_mode="GM"',Target.T096,device=1,generation=1,
                    map_generation=1,names={1:'Roof'},**args.mesh_inputs[2])
        self.assertEqual(writes,[('E',0,pages[Kind.ENROLL]),('M',0,pages[Kind.MAP])])
        self.assertEqual(args.mesh_inputs[2]['epoch'],2)
        self.assertEqual(args.mesh_inputs[2]['group_id'], 0x254f0edf987d14b9)
        self.assertEqual(args.mesh_inputs[2]['psk'],
                         base64.b64decode('aSYS7TdjKCFmTFP8PAXwRMmmqpb/dAzplQhZTuJiGvw='))
        client.fields.update(storage=3,generation=1)
        args.generation=1
        with self.assertRaises(Refused):
            cli['execute'](args,client)
        self.assertEqual(len(writes),2)

if __name__=='__main__':
    unittest.main()
