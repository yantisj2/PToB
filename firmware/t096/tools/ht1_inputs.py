"""HT1 build inputs and exact-factory validation, without hardware I/O."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT

import re
from pathlib import Path


def fixed500_delay_ns(override=None):
    if override is not None:
        return override
    board = Path(__file__).resolve().parents[1] / 'boards/heltec/ht1'
    return int((board / 'fixed500_delay_ns.txt').read_text().strip())

BOARD = 'heltec_mesh_node_t1'
LABEL = 'HT1-1'
OFFLINE_ID = 'ffffffffffffffff'
FIXTURE = dict(group_id=OFFLINE_ID, key_epoch=1, psk='01' * 32)
FIXTURE_MODE = 'SYNTHETIC_OFFLINE_ONLY'
BOUND_MODE = 'LOCAL_DEVICE_BOUND_REVIEW'


def device_config(identity, label=LABEL):
    if not re.fullmatch(r'HT1-[1-9]', label):
        raise ValueError('HT1 requires a five-character unit name HT1-1 through HT1-9')
    return dict(board=BOARD, device_id=identity, label=label, battery=-1)


def review_registry(registry, identity, label=LABEL):
    """Make a candidate registry copy, preserving all existing bindings."""
    device_config(identity, label)
    if not re.fullmatch('[0-9a-f]{16}', identity) or identity == OFFLINE_ID or not int(identity, 16):
        raise ValueError('HT1 requires a canonical factory ID distinct from the offline fixture')
    devices = registry['devices'].copy()
    if any(entry['alias'] == label and key != identity for key, entry in devices.items()):
        raise ValueError(f'{label} is already assigned to a different factory ID')
    existing = devices.get(identity)
    if existing and (existing['target'], existing['alias']) != ('ht1', label):
        raise ValueError('The verified factory ID already belongs to another registry entry')
    devices.setdefault(identity, dict(target='ht1', alias=label))
    return dict(schema=1, devices=devices)


def enrollment_mode(device, enrollment, registry, transmitter):
    identity, label = device['device_id'], device['label']
    entry = registry['devices'].get(identity, {})
    if device != device_config(identity, label) or (entry.get('target'), entry.get('alias')) != ('ht1', label):
        raise ValueError('HT1 device configuration and registry identity disagree')
    if identity == OFFLINE_ID:
        if label != LABEL or transmitter != OFFLINE_ID or enrollment != FIXTURE or len(registry['devices']) != 1:
            raise ValueError('HT1 offline identity requires the isolated synthetic fixture')
        return FIXTURE_MODE
    review_registry(registry, identity, label)
    if (OFFLINE_ID in registry['devices'] or enrollment['group_id'] == OFFLINE_ID or
            enrollment['psk'].lower() == FIXTURE['psk']):
        raise ValueError('The offline fixture cannot be used for a device-bound HT1 build')
    return BOUND_MODE
