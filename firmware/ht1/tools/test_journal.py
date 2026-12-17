"""Offline checks for HT1 maintenance orchestration."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
from contextlib import nullcontext
import hashlib
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import Mock, patch

import control


class Journal(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.repo = Path(tmp.name)
        self.label = self.repo.name
        self.raw = bytearray(b'\xff'*8192)
        self.boot = 1
        self.bad = {}
        self.actions = []
        self.console = Mock(query=Mock(side_effect=self.query))
        for name, value in [('REPO', self.repo), ('connect', lambda *_: nullcontext(self.console)),
                            ('read_binding', lambda build: ((1, build, 'commit'), self.label))]:
            change = patch.object(control, name, value)
            change.start()
            self.addCleanup(change.stop)
        self.addCleanup((Path('/tmp')/f'ptob-lab-{self.label}.lock').unlink, missing_ok=True)

    def query(self, op):
        row = dict(unit=self.label, boot=self.boot, silicon=1, source='source', commit='commit',
                   version='v', platform_ready=True, maintenance=[0], profile=[1, 0])
        if op == 'status':
            return row
        index = int(op.split()[1], 16)
        offset = (index-0x200)*64
        row.update(chunk=index, result=0, hex=self.raw[offset:offset+64].hex(),
                   crash_persist_result=-2, fault_watchdog_result=0)
        if index == 0x27f:
            row.update(self.bad)
        return row

    def clear(self, path):
        saved = (path/'journal.bin').read_bytes()
        self.assertEqual(saved, self.raw)
        info = json.loads((path/'journal.json').read_text())
        self.assertEqual(info['sha256'], hashlib.sha256(saved).hexdigest())
        self.actions.append('clear')
        self.raw[:] = b'\xff'*8192
        self.boot += 1

    def install(self):
        self.actions.append('install')
        self.boot += 1

    def update(self):
        return control.update_firmware('old', 'new', clear=self.clear, install=self.install)

    def test_blank_skips_clear(self):
        self.update()
        self.assertEqual(self.actions, ['install'])

    def test_full(self):
        self.raw[:] = bytes(8192)
        self.update()
        self.assertEqual(self.actions, ['clear', 'install'])

    def test_last_byte_blocks_dfu(self):
        self.raw[-1] = 0
        with patch.object(control, '_drain_to_dfu') as drain, self.assertRaises(RuntimeError):
            control.arm_dfu(self.console)
        drain.assert_not_called()

    def test_no_retry_or_install_on_new_fault(self):
        self.raw[0] = 0
        def incomplete(path):
            self.actions.append('clear')
            self.boot += 1
            self.raw[1] = 0
        self.clear = incomplete
        with self.assertRaises(RuntimeError):
            self.update()
        self.assertEqual(self.actions, ['clear'])

    def test_preserve_post_install_fault(self):
        def fault():
            self.boot += 1
            self.raw[-1] = 0
        self.install = fault
        with self.assertRaises(RuntimeError):
            self.update()
        self.assertEqual(self.actions, [])
        self.assertEqual(self.raw[-1], 0)

    def test_reject_invalid_capture(self):
        for bad in [dict(chunk=0), dict(hex='ab'), dict(boot=2), dict(source='other'),
                    dict(result=1), dict(silicon=0), dict(crash_persist_result=-5),
                    dict(fault_watchdog_result=-2)]:
            self.bad = bad
            with self.subTest(bad=bad), self.assertRaises(RuntimeError):
                self.update()
        self.assertEqual(self.actions, [])

    def test_archive_failure(self):
        self.raw[0] = 0
        with patch('os.fsync', side_effect=OSError), self.assertRaises(OSError):
            self.update()
        self.assertEqual(self.actions, [])

    def test_wrong_device(self):
        with patch.object(control, 'read_binding', side_effect=[((1,), self.label), ((2,), self.label)]):
            with self.assertRaises(ValueError):
                self.update()
        self.console.query.assert_not_called()
        self.assertEqual(self.actions, [])

    def test_old_boot(self):
        self.install = lambda: None
        with self.assertRaises(RuntimeError):
            self.update()


if __name__ == '__main__':
    unittest.main()
