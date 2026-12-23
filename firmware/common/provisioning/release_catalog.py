"""Prepare a selected, unsigned GitHub release preview offline.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import sys
import tempfile

import package_nordic

ROOT = Path(__file__).resolve().parents[3]
sys.path[:0] = [str(ROOT/'tools'), str(ROOT/'tools/ptobctl')]
from firmware_artifacts import verify_bundle
import esp_migration

NORDIC = {'t096': 'PTOB_T096_RC7', 'ht1': 'PTOB_HT1_GMRC'}
ESP = {'w12', 'n30', 'hv4'}
OUTPUT = ROOT/'artifacts/local/release-previews'


def digest(data):
    return hashlib.sha256(data).hexdigest()


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def esp_candidate(path, board, receipt):
    require(receipt['profile'] == 'RC' and receipt['runtime_modes'] == ['RC']
            and receipt['fine_clock'] is True and receipt['listening_percent'] == 100
            and receipt['status'] == 'PUBLIC_REVIEW_ONLY'
            and receipt.get('public_review') is True and receipt.get('standard_ble') is True
            and receipt['artifact_class'] == f'PTOB_{board.upper()}_RC'
            and all(receipt[k] is False for k in ('estimated_relay', 'rc9', 'lora_rx'))
            and not {'commissioning', 'registry_sha256', 'factory_mac'} & receipt.keys(),
            'Expected device-independent Standard BLE review build')
    manifest = (path/'manifest.json').read_bytes()
    require(digest(manifest) == receipt['artifacts']['manifest.json'], 'Changed manifest')
    meta = json.loads(manifest)
    require(meta['status'] == 'public-review-only' and meta['release_approved'] is False
            and meta['public_commit'] == receipt['public_commit'] and meta['format'] == 1
            and meta['setup'] == 'P4' and meta['provisioning'] == 'P1'
            and meta['source_sha256'] == receipt['source_sha256']
            and meta['supported_upgrades'] == meta['supported_downgrades'] == []
            and 'factory_mac' not in meta, 'Unexpected ESP release metadata')
    row, = meta['images']
    app = f'target/ptob_{board}.bin'
    require(receipt['application'] == app, 'Unexpected ESP application path')
    data = (path/app).read_bytes()
    table = (path/'target/partition_table/partition-table.bin').read_bytes()
    # Compare bytes with the expected geometry only. This says nothing about a live device.
    sector = esp_migration.review(board, esp_migration.encode(esp_migration.LAYOUTS[board]),
                                  table, esp_migration.BLANK * 6)
    build = row['build_id']
    require(0 < len(data) <= 0x100000 and re.fullmatch('[0-9a-f]{64}', build)
            and build.encode() in data and digest(data) == receipt['artifacts'][app],
            'Invalid ESP application or build identity')
    expected = dict(board=board, file=app, slot='factory' if board == 'w12' else 'app0',
                    layout='HV4_OTA_P1' if board == 'hv4' else 'N30_OTA_P1' if board == 'n30' else board.upper()+'_FACTORY_P1',
                    configuration_address=esp_migration.configuration_start(board),
                    configuration_bytes=24576, preserve_partition_table=True, full_erase_allowed=False,
                    required_partition_table_sha256=digest(table), required_partition_sector_sha256=digest(sector),
                    sha256=digest(data), size_bytes=len(data), runtime_modes=['RC'], load_address=65536,
                    application_end_exclusive=0x110000, build_id=build)
    require(all(row[k] == v for k, v in expected.items()), 'Unexpected ESP layout or image')
    return dict(expected, chip='ESP32-S3', version=row['version']), data


def inspect(path, board, commit, deps):
    path = path.resolve(strict=True)
    receipt = json.loads((path/'receipt.json').read_bytes())
    require(receipt.get('source_dirty') is False and receipt.get('common_image') is True
            and receipt['public_commit'] == commit and receipt['enrollment_mode'] == 'RUNTIME_STORAGE_V1',
            'Expected clean common build from selected source')
    verify_bundle(path)
    if board in ESP:
        return esp_candidate(path, board, receipt)
    require(receipt['artifact_class'] == NORDIC[board] and receipt['child_commit'] == commit
            and deps is not None, 'Nordic preview requires matching source, target and --deps')
    from check_common import check
    row = check(path, board, deps.resolve())
    entry, data = package_nordic.candidate(path, board, row)
    return dict(entry, chip='nRF52840', version=row['version']), data


def stage(tag, channel, commit, targets, deps=None):
    require(re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9._-]{0,79}', tag)
            and '..' not in tag and not tag.endswith(('.', '.lock')), 'Invalid tag')
    require(channel in ('stable', 'prerelease') and re.fullmatch('[0-9a-f]{40}', commit),
            'Select a channel and full source commit')
    boards = [board for board, _ in targets]
    require(boards and len(boards) == len(set(boards)) and set(boards) <= ESP | NORDIC.keys(),
            'Explicit unique supported targets required')
    out = OUTPUT/tag
    require(not out.exists() and not out.is_symlink(), 'Preview already exists')
    catalog = dict(format=1, repository='yantisj2/PToB', tag=tag, channel=channel,
                   source_commit=commit, status='unsigned-review', release_approved=False,
                   protocol='1.0', setup='P4', provisioning='P1', supported_upgrades=[],
                   supported_downgrades=[], images=[])
    OUTPUT.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=OUTPUT) as tmp:
        for board, folder in sorted(targets):
            row, data = inspect(Path(folder), board, commit, deps)
            receipt = json.loads((Path(folder)/'receipt.json').read_bytes())
            source = receipt['source_sha256']
            require(re.fullmatch('[a-f0-9]{64}', source)
                    and catalog.setdefault('source_sha256', source) == source,
                    'Stage a separate tag for each source snapshot')
            version = row['version']
            require(re.fullmatch(r'[0-9]+\.[0-9]+\.[0-9]+', version), 'Expected target version x.y.z')
            name = f'ptob-{board}-{version}.bin'
            require(row['board'] == board and row['size_bytes'] == len(data)
                    and row['sha256'] == digest(data), 'Image mismatch')
            require(not any(marker in data for marker in (
                b'/Users/', b'/private/tmp/', b'-----BEGIN PRIVATE KEY-----',
                b'-----BEGIN EC PRIVATE KEY-----', b'-----BEGIN RSA PRIVATE KEY-----')),
                'Review binary contains local paths or private key markers')
            (Path(tmp)/name).write_bytes(data)
            catalog['images'].append(dict(row, file=name, erase_alignment=4096, install_allowed=False))
        (Path(tmp)/'ptob-manifest-v1.json').write_bytes((json.dumps(catalog, indent=2, sort_keys=True)+'\n').encode())
        Path(tmp).rename(out)
    return out


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--tag', required=True)
    parser.add_argument('--channel', required=True, choices=['stable', 'prerelease'])
    parser.add_argument('--commit', required=True)
    parser.add_argument('--target', nargs=2, action='append', dest='targets', required=True, metavar=('BOARD', 'BUNDLE'))
    parser.add_argument('--deps', type=Path)
    print(stage(**vars(parser.parse_args())))
