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

    def test_mr(self):
        self.cmd('bind','--node','gm','--target','t096','--silicon','0000000000000001')
        self.cmd('timing','--dual','on','--tx','gm','--lora-profile','mr')
        self.assertEqual(self.cmd('plan','--node','gm')['loraProfile'], 'mr')
        self.cmd('timing','--dual','on','--lora-profile','unsupported',fail=True)
        for i, board in enumerate(('hv4','n30','w12','twatch'), 2):
            self.cmd('add','--node',board,'--target',board,'--name',board)
            self.cmd('bind','--node',board,'--target',board,'--silicon',f'{i:016x}')
            plan = self.cmd('plan','--node',board)
            self.assertEqual((plan['loraProfile'],plan['lora']), ('mr','rx'))
        self.cmd('timing','--dual','on','--tx','w12',fail=True)
        self.cmd('timing','--dual','on','--lora-profile','sr')
        self.assertEqual(self.cmd('plan','--node','gm')['loraProfile'], 'sr')
        self.cmd('timing','--dual','on','--lora-profile','lr')
        lr = self.cmd('plan','--node','gm')
        self.assertEqual(lr['loraProfile'], 'lr')
        self.assertEqual(lr['minimumProfileVersion'], [0, 15, 524])
        for board, version in {'w12':[0,2,79], 'hv4':[0,1,14], 'n30':[0,2,103], 'twatch':[0,1,62]}.items():
            self.assertEqual(self.cmd('plan','--node',board)['minimumProfileVersion'], version)
        self.cmd('timing','--dual','off')
        off = self.cmd('plan','--node','w12')
        self.assertEqual(off['requires']['lora'], 'off')
        self.assertNotIn('loraProfile', off)
        self.assertNotIn('minimumProfileVersion', off)

    def test_hardware_intent(self):
        self.cmd('add','--node','v4','--target','hv4','--name','Field')
        self.assertEqual(self.cmd('show')['nodes'][1]['role'],'RC')
        self.cmd('set','--node','v4','--role','GM')
        self.cmd('bind','--node','v4','--target','hv4','--silicon','1234567890abcdef')
        initial = self.cmd('plan', '--node', 'v4')
        self.assertIn('GNSS', initial['requires']['reference'])
        self.assertEqual(initial['requires']['lora'], 'default')
        self.assertNotIn('loraProfile', initial)
        self.cmd('timing','--dual','on','--tx','v4',fail=True)
        self.cmd('timing','--dual','on','--tx','gm')
        self.cmd('set','--node','v4','--duty','hot','--rx','off')
        self.assertEqual(self.cmd('show')['tx'],'gm')
        self.cmd('projection','--node','v4','--revision',str(self.cmd('show')['revision']),fail=True)

    def test_eight_target_backup(self):
        boards = ('t096','ht1','hv4','n30','w12','corese','ss3','twatch')
        for i, board in enumerate(boards, 1):
            if i > 1:
                self.cmd('add','--node',board,'--target',board,'--name',board)
            self.cmd('bind','--node',board if i > 1 else 'gm','--target',board,
                     '--silicon',f'{i:016x}')
        self.cmd('timing','--dual','on','--tx','gm')
        old = self.file.with_name('before.json')
        old.write_bytes(self.file.read_bytes())
        self.cmd('set','--node','gm','--alias','New')
        rev = str(self.cmd('check')['revision'])
        self.assertEqual(len(self.cmd('registry','--revision',rev)['devices']),8)
        methods = self.cmd('names','--from',str(old))['review']
        self.assertEqual([x['method'] for x in methods],['map','enrollment']+['esp-setup']*6)
        for board in boards:
            plan = self.cmd('plan','--node',board if board != 't096' else 'gm')
            self.assertFalse(plan['hardwareChecked'])
            self.assertEqual(len(plan['names']),8)
            self.assertEqual(plan['lora'], 'tx' if board == 't096' else
                             'unavailable' if board in ('corese','ss3') else 'rx')
            expected = {'E'} if board == 'ht1' else {'E','M','P'} if board == 'n30' else {'E','M'}
            self.assertEqual(set(plan['blankBankBytes']),expected)
        self.cmd('set','--node','twatch','--rx','off')
        self.assertEqual(self.cmd('plan','--node','twatch')['lora'],'off')
        self.cmd('set','--node','corese','--rx','on',fail=True)

    def test_registry_and_name_review(self):
        uid = '0000000000000001'
        self.cmd('bind', '--node', 'gm', '--target', 't096', '--silicon', uid)
        baseline = self.file.with_name('baseline.json')
        baseline.write_bytes(self.file.read_bytes())
        self.cmd('set', '--node', 'gm', '--alias', 'Top')
        for i, target in enumerate(('corese', 'ss3', 'twatch', 'ht1'), 2):
            self.cmd('add', '--node', target, '--target', target, '--name', target)
            if target != 'ht1':
                self.cmd('bind', '--node', target, '--target', target, '--silicon', f'{i:016x}')
        rev = str(self.cmd('check')['revision'])
        delta = self.cmd('names', '--from', str(baseline), '--revision', rev)
        self.assertEqual(delta['renamed'], [{'from': 'Roof', 'to': 'Top'}])
        self.assertEqual(delta['added'], ['corese', 'ss3', 'twatch'])
        self.assertEqual([n['method'] for n in delta['review']], ['map'])
        self.assertFalse(delta['hardwareChecked'])
        self.assertFalse(self.cmd('names', '--from', str(self.file))['review'])
        self.cmd('names', '--from', str(self.file), path=baseline, fail=True)
        metadata = self.file.with_name('metadata.json')
        old = {'alias': 'Old', 'target': 't096', 'uuid': '12345678-1234-1234-1234-123456789abc'}
        opts = ('--revision', rev, '--metadata', str(metadata))
        for target in ('t096', 'ht1'):
            old['target'] = target
            metadata.write_text(json.dumps({'schema': 1, 'devices': {uid: old,
                '0000000000000011': {'target': 'ss3', 'alias': 'Gone'}}}))
            result = self.cmd('registry', *opts, fail=target != 't096')
            if result:
                self.assertEqual(len(result['devices']), 4)
                self.assertEqual(result['devices'][uid], dict(old, alias='Top'))
        self.cmd('registry', '--revision', '3', fail=True)

    def test_dual_map_only(self):
        uid = '0000000000000001'
        self.cmd('bind', '--node', 'gm', '--target', 't096', '--silicon', uid)
        self.cmd('timing', '--dual', 'on', '--tx', 'gm')
        args = SimpleNamespace(mesh=self.file, action='map', node='gm', revision=4,
            public=False, config=None, enrollment=None, name_map=None, empty_map=False,
            target='t096', silicon=uid, generation=7, map_generation=3, replace=False)
        args.mesh_inputs = cli['mesh_input'](args)
        self.assertIn('lora = "tx"', args.mesh_inputs[0])
        writes = []
        client = SimpleNamespace(fields=dict(generation=7, storage=3, map_state=3,
            map_generation=3, version='0.15.471'), write=lambda op, gen, data: writes.append((op, gen)))
        cli['execute'](args, client)
        args.map_generation = 2
        with self.assertRaises(Refused):
            cli['execute'](args, client)
        self.assertEqual(writes, [('M', 3)])

    def test_transmitter_profiles(self):
        uid = '0000000000000001'
        self.cmd('bind', '--node', 'gm', '--target', 't096', '--silicon', uid)
        args = SimpleNamespace(mesh=self.file, action='provision', node='gm', revision=3,
            public=True, config=None, enrollment=None, name_map=None, empty_map=False,
            target='t096', silicon=uid, generation=0, map_generation=0, replace=False)
        writes = []
        client = SimpleNamespace(fields=dict(generation=0, storage=1, map_state=1, map_generation=0),
            write=lambda op, gen, data: writes.append((op, data)))
        for profile, code in (('lr', 0), ('mr', 9), ('sr', 10), ('hf', 11)):
            self.cmd('timing', '--dual', 'on', '--tx', 'gm', '--lora-profile', profile)
            args.revision += 1
            args.mesh_inputs = cli['mesh_input'](args)
            writes.clear()
            client.fields['version'] = '0.15.518' if profile == 'lr' else '0.15.508'
            with self.assertRaises(Refused):
                cli['execute'](args, client)
            self.assertFalse(writes)
            for version in ('0.15.540', '0.15.544'):
                writes.clear()
                client.fields['version'] = version
                cli['execute'](args, client)
                self.assertEqual([op for op, _ in writes], ['E', 'M'])
                self.assertEqual(writes[0][1][43], 2)
                self.assertEqual(writes[0][1][101], code)

    def test_ht1_combined_names_and_rx(self):
        uid = '0000000000000002'
        self.cmd('bind', '--node', 'gm', '--target', 't096', '--silicon', '0000000000000001')
        self.cmd('add', '--node', 'rc', '--target', 'ht1', '--name', 'Desk')
        self.cmd('bind', '--node', 'rc', '--target', 'ht1', '--silicon', uid)
        self.cmd('timing', '--dual', 'on', '--tx', 'gm')
        args = SimpleNamespace(mesh=self.file, action='map', node='rc', revision=6,
            public=True, config=None, enrollment=None, name_map=None, empty_map=False,
            target='ht1', silicon=uid, generation=7, map_generation=None, replace=True)
        args.mesh_inputs = cli['mesh_input'](args)
        self.assertIn('lora = "rx"', args.mesh_inputs[0])
        writes = []
        client = SimpleNamespace(fields=dict(generation=7, storage=3, version='0.15.470'),
            write=lambda op, gen, data: writes.append((op, gen, data)))
        with self.assertRaises(Refused):
            cli['execute'](args, client)
        args.action = 'provision'
        with self.assertRaises(Refused):
            cli['execute'](args, client)
        self.assertFalse(writes)
        client.fields['version'] = '0.15.496'
        with self.assertRaises(Refused):
            cli['execute'](args, client)
        for version in ('0.15.471', '0.15.509', '0.15.518', '0.15.537', '0.15.538',
                        '0.15.543', '0.15.545', '0.15.999'):
            client.fields['version'] = version
            with self.assertRaises(Refused):
                cli['execute'](args, client)
        self.assertFalse(writes)
        client.fields['version'] = '0.15.544'
        cli['execute'](args, client)
        self.assertEqual(len(writes), 1)
        self.assertEqual(writes[0][2][43], 1)
        self.assertEqual(writes[0][2][101], 0)
        for profile in ('mr', 'sr', 'hf'):
            self.cmd('timing', '--dual', 'on', '--lora-profile', profile)
            args.revision += 1
            args.mesh_inputs = cli['mesh_input'](args)
            self.assertNotIn('lora_profile', args.mesh_inputs[0])
            client.fields['version'] = '0.15.518'
            writes.clear()
            cli['execute'](args, client)
            self.assertEqual(len(writes), 1)
            self.assertEqual(writes[0][2][101], 0)
        self.assertEqual(writes[0][:2], ('E', 7))
        page = writes[0][2]
        self.assertEqual(page[100], 2)
        for index, alias in enumerate(('Roof', 'Desk')):
            offset = 380 + 29 * index
            self.assertEqual(int.from_bytes(page[offset:offset+8], 'little'), index + 1)
            bits = int.from_bytes(page[offset+8:offset+29], 'little')
            self.assertEqual(''.join(chr(bits >> (7*i) & 127) for i in range(24)).rstrip('\0'), alias)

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
