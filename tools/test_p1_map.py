"""Synthetic commissioning receipts, no hardware or local enrollment required.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import json
from pathlib import Path
import tempfile
import unittest

from check_p1_map import (Mismatch, audit, configuration_hash, configuration_start,
                          credentials, digest)


class MapAudit(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name).resolve()
        self.registry = self.root/'registry.json'
        self.enrollment = self.root/'enrollment.json'
        self.before = self.root/'before.json'
        self.after = self.root/'after.json'
        self.enrollment.write_text(json.dumps(dict(group_id='0000000000000009',
                                                  key_epoch=1, psk=bytes(range(32)).hex())))
        self.enrollment.chmod(0o600)
        (self.root/'target').mkdir()

    def prepare(self, board, peer='Peer'):
        mac = '02:03:04:05:06:07'
        silicon = '0000020304050607'
        device = int(silicon, 16)
        config = configuration_hash(board, device, {device: 'Desk', 13: 'Peer'},
                                    credentials(self.enrollment))
        devices = {silicon: dict(target=board, alias='Desk'),
                   '000000000000000d': dict(target='t096', alias=peer)}
        self.registry.write_text(json.dumps(dict(schema=1, devices=devices)))
        app = 'target/ptob_' + board + '.bin'
        (self.root/app).write_bytes(b'synthetic')
        identity = 'target/v12_build_identity.json'
        (self.root/identity).write_text(json.dumps(dict(build_id='b'*64)))
        image = dict(board=board, file=app, sha256=digest(self.root/app), configuration_bytes=24576,
                     configuration_address=configuration_start(board))
        manifest = dict(images=[image], provisioning='P1', status='commissioning-candidate',
                        factory_mac=mac, registry_sha256=digest(self.registry), configuration_sha256=config,
                        recovery_sha256='c'*64, supported_upgrades=['d'*64], predecessor_build='e'*64)
        (self.root/'manifest.json').write_text(json.dumps(manifest))
        artifacts = {k: digest(self.root/k) for k in ('registry.json', 'manifest.json', identity, app)}
        receipt = dict(artifact_class='PTOB_' + board.upper() + '_RC', commissioning=True,
                       status='BUILD_COMPLETE_PHYSICAL_UNKNOWN', application=app, source_dirty=False,
                       registry_sha256=digest(self.registry), artifacts=artifacts)
        (self.root/'receipt.json').write_text(json.dumps(receipt))
        cfg = dict(target=board, silicon=silicon, generation=1, map_generation=1, storage=3, map_state=3)
        if board == 'n30':
            cfg.update(prefs_generation=1, prefs_state=3)
        proof = dict(factory=mac, alias='Desk', configuration=cfg, bytes_verified=True,
                     application_readback_performed=True, configuration_preserved=True,
                     closed=True, released=True, protected_before_sha256='f'*64,
                     protected_after_sha256='f'*64, table_sha256='a'*64,
                     configuration_address=configuration_start(board), configuration_sha256=config,
                     recovery_sha256='c'*64, actual_application_sha256='d'*64,
                     manifest=dict(factory_mac=mac, build_id='e'*64))
        self.before.write_text(json.dumps(proof))
        proof.update(actual_application_sha256=image['sha256'], previous_application_sha256='d'*64,
                     manifest=dict(factory_mac=mac, build_id='b'*64))
        self.after.write_text(json.dumps(proof))
        return self.root, self.registry, self.enrollment, self.before, self.after

    def test_full_projection(self):
        for board in ('w12', 'n30'):
            with self.subTest(board=board):
                args = self.prepare(board)
                self.assertFalse(audit(*args[:-1])['installed_receipt_checked'])
                self.assertTrue(audit(*args)['installed_receipt_checked'])
                # All file digests agree and the device alias is unchanged.
                # Only reconstruction against the original readback catches this.
                with self.assertRaisesRegex(Mismatch, 'Full P1 configuration'):
                    audit(*self.prepare(board, peer='Renamed'))

    def test_wrong_receipt(self):
        for target, changes in ((self.before, dict(configuration_sha256='0'*64)),
                                (self.after, dict(configuration_preserved=False)),
                                (self.after, dict(previous_application_sha256='0'*64)),
                                (self.after, dict(actual_application_sha256='0'*64))):
            with self.subTest(changes=changes):
                args = self.prepare('n30')
                target.write_text(json.dumps(dict(json.loads(target.read_text()), **changes)))
                with self.assertRaises(Mismatch):
                    audit(*args)

    def test_prefs_and_external_registry(self):
        args = self.prepare('n30')
        proof = json.loads(self.after.read_text())
        proof['configuration']['prefs_generation'] = 2
        self.after.write_text(json.dumps(proof))
        with self.assertRaisesRegex(Mismatch, 'generation-one'):
            audit(*args)
        other = self.root/'other.json'
        other.write_bytes(self.registry.read_bytes() + b' ')
        with self.assertRaisesRegex(Mismatch, 'Registry snapshot'):
            audit(self.root, other, *args[2:])

    def test_private_credentials(self):
        args = self.prepare('w12')
        self.enrollment.chmod(0o644)
        with self.assertRaisesRegex(Mismatch, 'owner-only'):
            audit(*args)


if __name__ == '__main__':
    unittest.main()
