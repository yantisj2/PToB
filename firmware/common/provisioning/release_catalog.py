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
LARGE_FACTORY = {'ss3', 'corese', 'twatch'}
ESP = {'w12', 'n30', 'hv4'} | LARGE_FACTORY
OUTPUT = ROOT/'artifacts/local/release-previews'


def digest(data):
    return hashlib.sha256(data).hexdigest()


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def esp_candidate(path, board, receipt):
    dual_gm = board == 'hv4' and receipt['profile'] == 'GM'
    standard = receipt.get('standard_ble') is True
    modes = ['GM', 'RC'] if dual_gm else ['RC']
    profile = 'GM' if dual_gm else 'RC'
    kind = 'CORESE_LIVE_CLIENT' if board == 'corese' else f'PTOB_{board.upper()}_{profile}'
    if board in LARGE_FACTORY:
        require(not standard and receipt.get('common_board_profile') is True,
                'Expected common factory receiver profile')
    elif dual_gm:
        require(not standard and receipt.get('gnss_rx') == 39 and receipt.get('sx1262') == 'v4.3'
                and receipt.get('battery') is True and receipt.get('gm7_serving') is True
                and receipt.get('fault_journal') is True and receipt.get('boot_mode') == 'P1_ENROLLMENT',
                'Expected dual-role HV4 V4.3')
    elif board == 'hv4':
        require(standard, 'Expected Standard BLE or dual-role HV4')
    dual_rc = board in ('n30', 'w12') and not standard
    features = dict(standard_ble=standard, fine_clock=board not in ('ss3', 'twatch'),
                    estimated_relay=dual_gm or dual_rc, rc9=dual_rc or board == 'twatch',
                    lora_rx=dual_rc or dual_gm or board == 'twatch')
    require(receipt['profile'] == profile and receipt['runtime_modes'] == modes
            and receipt['listening_percent'] == 100 and receipt['status'] == 'PUBLIC_REVIEW_ONLY'
            and receipt.get('public_review') is True and receipt['artifact_class'] == kind
            and all(receipt.get(k) is v for k,v in features.items())
            and not {'commissioning', 'registry_sha256', 'factory_mac', 'device_id'} & receipt.keys(),
            'Expected device-independent ESP review profile')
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
    if board in LARGE_FACTORY:
        # There is no factory migration contract for these boards.
        sector = esp_migration.encode([
            ('nvs',1,2,0x9000,0x6000), ('phy_init',1,1,0xf000,0x1000),
            ('factory',0,0,0x10000,0x200000), ('ptob_cfg',1,64,0x400000,0x6000)])
        require(table == sector[:3072], 'Unexpected factory layout')
    else:
        sector = esp_migration.review(board, esp_migration.encode(esp_migration.LAYOUTS[board]),
                                      table, esp_migration.BLANK * 6)
    capacity = 0x200000 if board in LARGE_FACTORY else 0x140000 if dual_gm else 0x100000
    build = row['build_id']
    require(0 < len(data) <= capacity and re.fullmatch('[0-9a-f]{64}', build)
            and build.encode() in data and digest(data) == receipt['artifacts'][app],
            'Invalid ESP application or build identity')
    expected = dict(board=board, file=app, slot='app0' if board in ('hv4', 'n30') else 'factory',
                    layout='HV4_OTA_P1' if board == 'hv4' else 'N30_OTA_P1' if board == 'n30' else board.upper()+'_FACTORY_P1',
                    configuration_address=0x400000 if board in LARGE_FACTORY else esp_migration.configuration_start(board),
                    configuration_bytes=24576, preserve_partition_table=True, full_erase_allowed=False,
                    required_partition_table_sha256=digest(table), required_partition_sector_sha256=digest(sector),
                    sha256=digest(data), size_bytes=len(data), runtime_modes=modes, load_address=65536,
                    application_end_exclusive=0x10000+capacity, build_id=build)
    require(all(row[k] == v for k, v in expected.items()), 'Unexpected ESP layout or image')
    if 'setup_entry' in row:
        require(row['setup_entry'] == 'enter_setup' and receipt['public_commit'].encode() in data
                and all(marker in data for marker in (b'enter_setup', b'P4_REBOOT', b'prepare_update')),
                'Missing V3 setup binding')
        expected['setup_entry'] = 'enter_setup'
    return dict(expected, chip='ESP32-S3', version=row['version'], **features), data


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
