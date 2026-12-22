"""Synthetic device-bound map checks. No enrollment or hardware."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import json
from pathlib import Path
import tempfile
import unittest

from check_device_map import check, digest, header, TARGETS


class DeviceMap(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name).resolve()/'bundle'
        self.registry = self.root.parent/'registry.json'
        self.local = self.root/'local'
        self.local.mkdir(parents=True)
        (self.root/'target').mkdir()
        self.create('CORESE_LIVE_CLIENT')

    def create(self, kind):
        target = TARGETS[kind]
        device = dict(device_id='0000020000000001', factory_mac='02:00:00:00:00:01', label='Unit')
        self.data = dict(schema=1, devices={
            device['device_id']: dict(target=target, alias='Unit'),
            '0000020000000002': dict(target='t096', alias='Peer')})
        self.registry.write_text(json.dumps(self.data))
        (self.local/'device.json').write_text(json.dumps(device))
        (self.local/'registry.json').write_text(self.registry.read_text())
        (self.local/'ptob_registry.h').write_text(header(self.data))
        self.app = self.root/f'target/ptob_{target}.bin'
        self.app.write_bytes(bytes.fromhex('0100000000020000 0200000000020000 0005')+b'Unit\0Peer\0')
        self.kind = kind
        self.bind()

    def bind(self):
        files = {str(p.relative_to(self.root)): digest(p) for p in [*self.local.iterdir(), self.app]}
        receipt = dict(status='BUILD_COMPLETE', artifacts=files, application_sha256=digest(self.app),
                       application=str(self.app.relative_to(self.root)))
        receipt['kind' if self.kind=='CORESE_LIVE_CLIENT' else 'artifact_class'] = self.kind
        (self.root/'receipt.json').write_text(json.dumps(receipt))

    def test_layouts(self):
        for kind, target in TARGETS.items():
            with self.subTest(kind=kind):
                self.create(kind)
                self.assertEqual(check(self.root,self.registry)['target'],target)

    def test_stale_peer(self):
        self.data['devices']['0000020000000002']['alias'] = 'Changed'
        self.registry.write_text(json.dumps(self.data))
        with self.assertRaisesRegex(ValueError,'snapshot'):
            check(self.root,self.registry)

    def test_embedded_snapshot_is_not_authority(self):
        with self.assertRaisesRegex(ValueError,'outside'):
            check(self.root,self.local/'registry.json')

    def test_stale_header(self):
        (self.local/'ptob_registry.h').write_text('stale')
        self.bind()
        with self.assertRaisesRegex(ValueError,'header'):
            check(self.root,self.registry)

    def test_changed_image_with_valid_receipt(self):
        self.app.write_bytes(self.app.read_bytes().replace(b'Peer',b'Gone'))
        self.bind()
        with self.assertRaisesRegex(ValueError,'tables'):
            check(self.root,self.registry)


if __name__ == '__main__':
    unittest.main()
