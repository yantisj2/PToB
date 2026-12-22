"""Offline common image input gates. No native compilation or artifact mutation."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import contextlib
import importlib.util
import io
from pathlib import Path
import sys
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[3]


def builder(target):
    path = ROOT/'firmware'/target/'tools/build.py'
    spec = importlib.util.spec_from_file_location(target+'_builder',path)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


class CommonBuild(unittest.TestCase):
    args = ['build.py','--deps','fake','--out','fake','--common-image','--development']

    def test_reject_build_time_settings(self):
        for target in ('t096','ht1'):
            module = builder(target)
            bad = [['--profile','GM'],['--profile=RC'],['--registry','PRIVATE_CANARY'],
                   ['--enrollment','PRIVATE_CANARY'],['--lora-transmitter-factory','0000000000000001'],
                   ['--provisioning-fit'],['--prefer-rc1']]
            if target == 'ht1':
                bad += [['--factory-id','0000000000000001'],['--compass-offset','1','2','3'],
                        ['--fixed500-rx-event-delay-ns','0']]
            else:
                bad += [['--device-config','PRIVATE_CANARY'],['--lora-fixed500-event-delay-ns','0'],
                        ['--lora-boot-tx'],['--timing-checkpoint']]
            for extra in bad:
                with self.subTest(board=target,option=extra[0]), patch.object(sys,'argv',self.args+extra):
                    stderr = io.StringIO()
                    with contextlib.redirect_stderr(stderr), self.assertRaises(SystemExit):
                        module.main()
                    self.assertIn('Common',stderr.getvalue())
                    self.assertNotIn('PRIVATE_CANARY',stderr.getvalue().split('error:')[-1])

    def test_ht1_sends_no_fixture_inputs(self):
        module = builder('ht1')
        with patch.object(sys,'argv',self.args), patch.object(module.subprocess,'run') as run:
            module.main()
        self.assertEqual(run.call_args.args[0][2:], ['--target','ht1',*self.args[1:]])


if __name__ == '__main__':
    unittest.main()
