"""HT1-1 build inputs and exact-factory validation, without hardware I/O."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT

import re

BOARD = 'heltec_mesh_node_t1'
LABEL = 'HT1-1'
OFFLINE_ID = 'ffffffffffffffff'
FIXTURE = dict(group_id=OFFLINE_ID, key_epoch=1, psk='01' * 32)
FIXTURE_MODE = 'SYNTHETIC_OFFLINE_ONLY'
BOUND_MODE = 'LOCAL_DEVICE_BOUND_REVIEW'


def device_config(identity):
    return dict(board=BOARD, device_id=identity, label=LABEL, battery=-1)


def review_registry(registry, identity):
    """Make a candidate registry copy, preserving all existing bindings."""
    if not re.fullmatch('[0-9a-f]{16}', identity) or identity == OFFLINE_ID or not int(identity, 16):
        raise ValueError('HT1-1 requires a canonical factory ID distinct from the offline fixture')
    devices = registry['devices'].copy()
    if any(entry['alias'] == LABEL and key != identity for key, entry in devices.items()):
        raise ValueError('HT1-1 is already assigned to a different factory ID')
    existing = devices.get(identity)
    if existing and (existing['target'], existing['alias']) != ('ht1', LABEL):
        raise ValueError('The verified factory ID already belongs to another registry entry')
    devices.setdefault(identity, dict(target='ht1', alias=LABEL))
    return dict(schema=1, devices=devices)


def enrollment_mode(device, enrollment, registry, transmitter):
    identity = device['device_id']
    entry = registry['devices'].get(identity, {})
    if device != device_config(identity) or (entry.get('target'), entry.get('alias')) != ('ht1', LABEL):
        raise ValueError('HT1-1 device configuration and registry identity disagree')
    if identity == OFFLINE_ID:
        if transmitter != OFFLINE_ID or enrollment != FIXTURE or len(registry['devices']) != 1:
            raise ValueError('HT1 offline identity requires the isolated synthetic fixture')
        return FIXTURE_MODE
    review_registry(registry, identity)
    if (OFFLINE_ID in registry['devices'] or enrollment['group_id'] == OFFLINE_ID or
            enrollment['psk'].lower() == FIXTURE['psk']):
        raise ValueError('The offline fixture cannot be used for a device-bound HT1 build')
    return BOUND_MODE
