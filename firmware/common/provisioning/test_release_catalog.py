"""Offline release selection tests. Copyright (c) 2026 Jonathan Yantis. MIT."""
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

import release_catalog as rc


class Preview(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        output = patch.object(rc, 'OUTPUT', self.root)
        output.start()
        self.addCleanup(output.stop)
        self.versions = {'n30': '1.2.3', 't096': '0.8.1'}

    def fake(self, path, board, commit, deps):
        data = board.encode()
        return dict(board=board, version=self.versions[board], size_bytes=len(data),
                    sha256=rc.digest(data)), data

    def stage(self, boards, tag='fw-1', channel='prerelease'):
        with tempfile.TemporaryDirectory() as folder, patch.object(rc, 'inspect', self.fake):
            (Path(folder)/'receipt.json').write_text(json.dumps({'source_sha256':'b'*64}))
            return rc.stage(tag, channel, '1'*40, [(b, folder) for b in boards])

    def test_stable_v1(self):
        for tag in ('firmware-t096-0.8.1', 'firmware-v1-t096-0.8.1-rc.1', 'firmware-v1-t096-0.8.1-rc1'):
            with self.assertRaises(ValueError):
                self.stage(['t096'], tag, 'stable')
        out = self.stage(['t096'], 'firmware-v1-t096-0.8.1', 'stable')
        self.assertEqual((out/'ptob-v1-t096-0.8.1.bin').read_bytes(), b't096')

    def test_selected_only(self):
        for names in (['n30'], ['t096','n30']):
            out = self.stage(names, 'fw-'+str(len(names)))
            expected = {'ptob-'+b+'-'+self.versions[b]+'.bin' for b in names}
            self.assertEqual({p.name for p in out.iterdir()}, expected | {'ptob-manifest-v1.json'})
            meta = json.loads((out/'ptob-manifest-v1.json').read_bytes())
            self.assertEqual(meta['source_sha256'], 'b'*64)
            self.assertIs(meta['release_approved'], False)
            self.assertEqual(meta['supported_upgrades'], [])
            self.assertEqual([i['board'] for i in meta['images']], sorted(names))
            for row in meta['images']:
                self.assertIs(row['install_allowed'], False)
                self.assertEqual(rc.digest((out/row['file']).read_bytes()), row['sha256'])
        with self.assertRaises(ValueError):
            self.stage(['t096'])

    def test_invalid_selection(self):
        for names in ([], ['n30','n30'], ['all'], ['invalid']):
            with self.assertRaises(ValueError):
                self.stage(names)
        for tag in ('../test', 'fw/2', '.lock', 'a..b'):
            with self.assertRaises(ValueError):
                self.stage(['n30'], tag)
        self.versions['t096'] = '../invalid'
        with self.assertRaises(ValueError):
            self.stage(['n30','t096'])
        self.assertEqual(list(self.root.iterdir()), [])

    def test_esp(self):
        app = 'target/ptob_w12.bin'
        data = b'a'*64
        (self.root/'target/partition_table').mkdir(parents=True)
        (self.root/app).write_bytes(data)
        layout = rc.esp_migration
        sector = layout.encode(layout.LAYOUTS['w12'] + [('ptob_cfg',1,64,0x400000,24576)])
        table = self.root/'target/partition_table/partition-table.bin'
        table.write_bytes(sector[:3072])
        row = dict(board='w12', layout='W12_FACTORY_P1', file=app, slot='factory',
                   sha256=rc.digest(data), size_bytes=len(data), runtime_modes=['RC'],
                   version='0.2.72', build_id=data.decode(), load_address=65536,
                   application_end_exclusive=0x110000, configuration_address=0x400000,
                   configuration_bytes=24576, preserve_partition_table=True, full_erase_allowed=False,
                   required_partition_table_sha256=rc.digest(table.read_bytes()),
                   required_partition_sector_sha256=rc.digest(sector))
        meta = dict(format=1, provisioning='P1', setup='P4', status='public-review-only',
                    release_approved=False, supported_upgrades=[], supported_downgrades=[],
                    source_sha256='b'*64, public_commit='1'*40, images=[row])
        raw = json.dumps(meta).encode()
        (self.root/'manifest.json').write_bytes(raw)
        receipt = dict(profile='RC', runtime_modes=['RC'], fine_clock=True, listening_percent=100,
                       artifact_class='PTOB_W12_RC', standard_ble=True, public_review=True,
                       status='PUBLIC_REVIEW_ONLY', estimated_relay=False, lora_rx=False, rc9=False,
                       public_commit='1'*40, source_sha256='b'*64, application=app,
                       artifacts={app:rc.digest(data), 'manifest.json':rc.digest(raw)})
        def check(**changes):
            return rc.esp_candidate(self.root, 'w12', dict(receipt, **changes))
        self.assertEqual(check()[1], data)
        self.assertFalse(check()[0]['lora_rx'])
        dual = check(standard_ble=False, estimated_relay=True, rc9=True, lora_rx=True)[0]
        self.assertTrue(dual['lora_rx'] and dual['estimated_relay'] and dual['rc9'])
        for changes in (dict(commissioning=True), dict(registry_sha256='x'), dict(rc9=True),
                        dict(status='DEVELOPMENT_NOT_FLASHABLE'), dict(public_commit='2'*40)):
            with self.assertRaises(ValueError):
                check(**changes)
        for path in (table, self.root/app, self.root/'manifest.json'):
            original = path.read_bytes()
            path.write_bytes(original[:-1])
            with self.assertRaises(ValueError):
                check()
            path.write_bytes(original)


if __name__ == '__main__':
    unittest.main()
