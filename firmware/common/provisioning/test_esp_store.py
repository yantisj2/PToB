"""Exercise the ESP storage adapter without hardware.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
from pathlib import Path
import os
import subprocess
import tempfile
import unittest

from node_config import stage, Target


class EspStorage(unittest.TestCase):
    def test_setup_restart_guard(self):
        test = Path(__file__).resolve().parent/'esp/tests/setup_restart.c'
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp)/'restart'
            subprocess.run([os.getenv('CC', 'cc'), '-std=c11', '-Wall', '-Werror',
                            test, '-o', exe], check=True)
            subprocess.run([exe], check=True, timeout=5)

    def test_setup_and_restart(self):
        here = Path(__file__).resolve().parent
        tests = here/'esp/tests'
        pages = []
        for target in (Target.HV4, Target.N30, Target.W12, Target.SS3, Target.CORESE, Target.TWATCH):
            for gen in (1, 2):
                text = 'name = "Desk"'
                if target == Target.HV4 and gen == 2:
                    text += '\nboot_mode = "GM"'
                if target == Target.N30 and gen == 2:
                    text += '\nscreen_rotation = "counterclockwise"'
                records = stage(text, target, device=0x020304050607, generation=gen,
                                group_id=9, epoch=gen, psk=bytes([gen])*32,
                                names={13: 'Peer'}, map_generation=gen, prefs_generation=gen)
                pages.extend(records[k].ljust(4096, bytes([255])) for k in sorted(records))
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp)/'fixture'
            for flags in ([], ['-DPTOB_N30=1'], ['-DPTOB_HV4=1']):
                subprocess.run([os.getenv('CC', 'cc'), '-std=c11', '-Wall', '-Werror', *flags,
                                '-I'+str(here), '-I'+str(tests), tests/'fixture.c',
                                here/'store.c', '-o', exe], check=True)
                subprocess.run([exe], input=b''.join(pages), check=True, timeout=5)

    def test_p4_client(self):
        import hashlib
        import importlib.util
        import struct
        import sys
        here = Path(__file__).resolve().parent
        spec = importlib.util.spec_from_file_location('p4', here.parents[2]/'tools/ptobctl/protocol.py')
        p4 = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(p4)
        tests = here/'esp/tests'
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp)/'p4'
            for board in ('n30', 'w12', 'hv4', 'ss3', 'corese', 'twatch'):
                flags = ['-DPTOB_'+board.upper()+'=1', '-DPTOB_ESP_P1=1']
                if board == 'hv4':
                    flags.append('-DPTOB_HV4_GM=1')
                subprocess.run([os.getenv('CC', 'cc'), '-std=c11', '-Wall', '-Werror', *flags,
                                '-I'+str(here), '-I'+str(tests), tests/'p4.c', here/'store.c',
                                '-o', exe, *([] if sys.platform == 'darwin' else ['-lcrypto'])], check=True)
                text = 'name = "Desk"' + ('\nboot_mode = "GM"' if board == 'hv4' else '')
                pages = stage(text, Target[board.upper()], device=0x020304050607,
                              generation=1, group_id=9, epoch=1, psk=bytes(range(32)),
                              names={13:'Peer'}, map_generation=1, prefs_generation=1)
                with subprocess.Popen([exe,board], stdin=subprocess.PIPE, stdout=subprocess.PIPE) as proc:
                    def exchange(data, timeout):
                        proc.stdin.write(data)
                        proc.stdin.flush()
                        return proc.stdout.readline()
                    client = p4.Client(exchange, board, '0000020304050607', 'a'*64)
                    for interrupt in (b'expire\n', b'disconnect\n'):
                        client.send('E', struct.pack('<Q',0)+hashlib.sha256(pages[1]).digest())
                        proc.stdin.write(interrupt)
                        with self.assertRaises(p4.Refused):
                            client.send('W',pages[1][:64])
                        self.assertEqual(client.status()['generation'],0)
                    for kind,payload in pages.items():
                        client.write({1:'E',2:'M',3:'P'}[kind],0,payload)
                    self.assertEqual(client.status()['map_generation'],1)
                    with self.assertRaises(p4.Refused):
                        client.write('E',0,pages[1])
                    proc.stdin.close()
                    self.assertEqual(proc.wait(timeout=5),0)
