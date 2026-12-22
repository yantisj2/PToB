"""Offline USB maintenance tests. No device access or real lab locks."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import contextlib
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

sys.path.insert(0,str(Path(__file__).resolve().parents[2]/'firmware/ht1/tools'))
import control


class Maintenance(unittest.TestCase):
    def test_setup_uses_original_deadline(self):
        for margin in (50,5000):
            console=Mock()
            ready=dict(maintenance=[2,0,margin],close=[0,True],rf='OFF',
                       ui_close_result=0,result=0,uptime_ms=0)
            closed=dict(diag_state=0,active=False,closed=True,error=0)
            console.query.side_effect=[
                dict(platform_ready=True,maintenance=[0],profile=[1,0]),
                dict(diag_state=0,serving=False),ready,closed,None]
            with patch.object(control.secrets,'randbits',return_value=9):
                if margin==50:
                    with self.assertRaises(TimeoutError):
                        control.enter_setup(console)
                    self.assertEqual(console.query.call_count,4)
                else:
                    control.enter_setup(console)
                    console.query.assert_called_with('setup 0000000000000009',reply=False)

    def test_update_checks_fresh_boot_with_new_usb_label(self):
        factory='123456789abcdef0'
        previous=(factory,'1'*64,'a'*40)
        target=(factory,'2'*64,'b'*40)
        unit=(factory,'HT1-4')
        for boot in ('old','new'):
            with tempfile.TemporaryDirectory() as folder:
                before=Path(folder)/'before'
                after=Path(folder)/'after'
                for directory,value in [(before,'old'),(after,boot)]:
                    directory.mkdir()
                    (directory/'journal.json').write_text(json.dumps(dict(boot=value,free=16)))
                clear=Mock()
                install=Mock()
                with patch.object(control,'maintenance_binding',side_effect=[
                        (previous,unit[1]),(target,'HT1f0')]), \
                     patch.object(control,'Path',return_value=Path(folder)/'lock'), \
                     patch.object(control,'connect',side_effect=lambda *a:contextlib.nullcontext(a)) as connect, \
                     patch.object(control,'archive_journal',return_value=before), \
                     patch.object(control,'require_empty',return_value=after):
                    def update():
                        return control.update_firmware(before,after,unit=unit,clear=clear,install=install)
                    if boot=='old':
                        with self.assertRaises(RuntimeError):
                            update()
                    else:
                        self.assertEqual(update(),after)
                    clear.assert_not_called()
                    install.assert_called_once()
                    self.assertEqual([c.args for c in connect.call_args_list],
                                     [(previous,unit[1]),(target,'HT1f0')])


if __name__=='__main__':
    unittest.main()
