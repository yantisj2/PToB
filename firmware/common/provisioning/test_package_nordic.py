"""Offline Nordic candidate packaging tests. Copyright (c) 2026 Jonathan Yantis. MIT."""
import hashlib
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import Mock, patch

import package_nordic as pkg


class CandidateTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        self.out = root/'staged'
        self.bundles = {}
        self.rows = {}
        for board, (layout, end) in pkg.LAYOUTS.items():
            path = root/board
            self.bundles[board] = path
            data = board.encode()
            (path/'target/zephyr').mkdir(parents=True)
            (path/'target/zephyr/zephyr.bin').write_bytes(data)
            (path/'private.json').write_text('excluded')
            self.rows[board] = dict(target=board, version='1', source_sha256='a'*64,
                                    image_bytes=len(data), image_sha256=hashlib.sha256(data).hexdigest())
            (path/'inspection.json').write_text(json.dumps(dict(executable_end_exclusive=end)))
            (path/'receipt.json').write_text(json.dumps(dict(
                status='BUILD_COMPLETE_PHYSICAL_UNKNOWN', profile='MESH', flash_layout=layout,
                common_image=True, source_dirty=False, runtime_modes=['GM','RC'],
                enrollment_mode='RUNTIME_STORAGE_V1', source_sha256='a'*64, version='1')))

    def stage(self):
        checker = Mock()
        checker.check.side_effect = lambda path, board, deps: self.rows[board]
        with patch.dict(sys.modules, check_common=checker):
            pkg.package(self.bundles, self.out.parent, self.out)

    def test_only_applications(self):
        self.stage()
        self.assertEqual({p.name for p in self.out.iterdir()}, {'manifest.json','ht1.bin','t096.bin'})
        manifest = json.loads((self.out/'manifest.json').read_text())
        self.assertFalse(manifest['release_approved'])
        for entry in manifest['images']:
            self.assertEqual((self.out/entry['file']).read_bytes(), entry['board'].encode())
        with self.assertRaises(FileExistsError):
            self.stage()

    def test_reject_unsafe_second_image_without_publishing_first(self):
        p = self.bundles['ht1']/'receipt.json'
        receipt = json.loads(p.read_text())
        for key, value in [('common_image',False), ('source_dirty',True), ('flash_layout','T096_SPLIT'),
                           ('ble_channel_map','ffffffff1f'), ('status','DEVELOPMENT_NOT_FLASHABLE')]:
            with self.subTest(key=key):
                p.write_text(json.dumps({**receipt,key:value}))
                with self.assertRaises(ValueError):
                    self.stage()
                self.assertFalse(self.out.exists())
        p.write_text(json.dumps(receipt))
        for key in ('source_sha256','image_sha256','version','target'):
            with self.subTest(key=key), patch.dict(self.rows['ht1'], {key:'mismatch'}):
                with self.assertRaises(ValueError):
                    self.stage()
                self.assertFalse(self.out.exists())


if __name__ == '__main__':
    unittest.main()
