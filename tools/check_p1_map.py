"""Offline comparison of a first-generation W12/N30 P1 map with app-only readback evidence.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import stat
import struct
import sys

from firmware_artifacts import digest, verify_bundle
from ptobctl.esp_migration import BLANK, SECTOR, configuration_start

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'firmware/common/provisioning'))
from codec import Kind, Target, load_registry
from node_config import stage


class Mismatch(ValueError):
    pass


def require(condition, message):
    if not condition:
        raise Mismatch(message)


def credentials(path):
    fd = os.open(path, os.O_RDONLY | os.O_NOFOLLOW | os.O_NONBLOCK)
    with os.fdopen(fd, 'rb') as stream:
        info = os.fstat(fd)
        require(stat.S_ISREG(info.st_mode) and info.st_uid == os.getuid()
                and not info.st_mode & 0o077 and info.st_size <= 4096,
                'Expected a private owner-only enrollment file')
        data = json.loads(stream.read(4097))
    require(set(data) == {'group_id', 'key_epoch', 'psk'}
            and re.fullmatch('[0-9a-f]{16}', data['group_id'])
            and type(data['key_epoch']) is int and 0 < data['key_epoch'] <= 0xffffffff
            and re.fullmatch('[0-9a-fA-F]{64}', data['psk']), 'Invalid enrollment')
    return dict(group_id=int(data['group_id'], 16), epoch=data['key_epoch'],
                psk=bytes.fromhex(data['psk']))


def configuration_hash(board, device, names, keys):
    """First committed bank only. N30 uses the default clockwise rotation."""
    records = stage('name = ' + json.dumps(names[device]), Target[board.upper()],
                    device=device, generation=1, map_generation=1, prefs_generation=1,
                    names=names, **keys)
    offsets = {Kind.ENROLL: 0, Kind.PREFS: 2 * SECTOR, Kind.MAP: 4 * SECTOR}
    image = bytearray(BLANK * 6)
    for kind, record in records.items():
        start = offsets[kind]
        image[start:start + SECTOR] = record.ljust(SECTOR - 4, b'\xff') + bytes(4)
    return hashlib.sha256(image).hexdigest()


def check_receipt(proof, board, mac, alias, config_hash, recovery_hash, app_hash, build_id):
    cfg = proof['configuration']
    silicon = mac.replace(':', '').zfill(16)
    require(proof['factory'] == proof['manifest']['factory_mac'] == mac
            and cfg['target'] == board and cfg['silicon'] == silicon
            and proof['alias'] == alias, 'Receipt device mismatch')
    require(cfg['generation'] == cfg['map_generation'] == 1
            and cfg['storage'] == cfg['map_state'] == 3
            and (board != 'n30' or (cfg['prefs_generation'] == 1 and cfg['prefs_state'] == 3)),
            'Expected generation-one P1 records')
    require(all(re.fullmatch('[0-9a-f]{64}', value) for value in
                (proof['protected_before_sha256'], proof['table_sha256'], app_hash,
                 build_id, recovery_hash)), 'Invalid receipt digest')
    require(all(proof[k] is True for k in ('bytes_verified', 'application_readback_performed',
                                          'configuration_preserved', 'closed', 'released'))
            and proof['protected_before_sha256'] == proof['protected_after_sha256']
            and proof['actual_application_sha256'] == app_hash
            and proof['manifest']['build_id'] == build_id
            and proof['recovery_sha256'] == recovery_hash, 'Receipt binding mismatch')
    require(proof['configuration_address'] == configuration_start(board)
            and proof['configuration_sha256'] == config_hash, 'Configuration readback mismatch')


def audit(bundle, registry, enrollment, predecessor, installed=None):
    verified = verify_bundle(bundle)
    receipt = json.loads((bundle/'receipt.json').read_bytes())
    manifest = json.loads((bundle/'manifest.json').read_bytes())
    image, = manifest['images']
    board = image['board']
    require(board in ('w12', 'n30') and manifest['provisioning'] == 'P1'
            and manifest['status'] == 'commissioning-candidate'
            and receipt['status'] == 'BUILD_COMPLETE_PHYSICAL_UNKNOWN'
            and receipt['commissioning'] is True and receipt['source_dirty'] is False
            and receipt['artifact_class'] == 'PTOB_' + board.upper() + '_RC'
            and digest(bundle/'manifest.json') == receipt['artifacts']['manifest.json']
            and image['file'] == verified['application'] == f'target/ptob_{board}.bin'
            and image['sha256'] == verified['application_sha256'] == receipt['artifacts'][image['file']]
            and image['configuration_address'] == configuration_start(board)
            and image['configuration_bytes'] == 6 * SECTOR, 'Invalid commissioning bundle')
    mac = manifest['factory_mac']
    require(re.fullmatch('(?:[0-9a-f]{2}:){5}[0-9a-f]{2}', mac), 'Invalid factory binding')
    device = int(mac.replace(':', ''), 16)
    snapshot = bundle/'registry.json'
    require(digest(registry) == digest(snapshot) == manifest['registry_sha256']
            == receipt['registry_sha256'] == receipt['artifacts']['registry.json'],
            'Registry snapshot mismatch')
    devices = load_registry(snapshot)['devices']
    require(devices[f'{device:016x}']['target'] == board, 'Registry target mismatch')
    names = {int(k, 16): entry['alias'] for k, entry in devices.items()}
    expected = configuration_hash(board, device, names, credentials(enrollment))
    require(expected == manifest['configuration_sha256'], 'Full P1 configuration mismatch')
    prior_hash, = manifest['supported_upgrades']
    before = json.loads(predecessor.read_bytes())
    common = (board, mac, names[device], expected, manifest['recovery_sha256'])
    check_receipt(before, *common, prior_hash, manifest['predecessor_build'])
    if installed:
        after = json.loads(installed.read_bytes())
        identity = 'target/v12_build_identity.json'
        require(digest(bundle/identity) == receipt['artifacts'][identity], 'Build identity mismatch')
        build = json.loads((bundle/identity).read_bytes())
        check_receipt(after, *common, image['sha256'], build['build_id'])
        require(after['previous_application_sha256'] == prior_hash
                and after['protected_before_sha256'] == before['protected_after_sha256']
                and after['table_sha256'] == before['table_sha256'], 'Predecessor mismatch')
    return dict(board=board, aliases=len(names), installed_receipt_checked=installed is not None)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    for name in ('bundle', 'registry', 'enrollment', 'predecessor', 'installed'):
        cli.add_argument('--' + name, type=Path, required=name != 'installed')
    args = cli.parse_args()
    try:
        print(json.dumps(audit(**vars(args))))
    except Mismatch as error:
        cli.error(str(error))
    except (OSError, KeyError, TypeError, ValueError, AttributeError, OverflowError, struct.error):
        cli.error('Unreadable or invalid audit inputs')


if __name__ == '__main__':
    main()
