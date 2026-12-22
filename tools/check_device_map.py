#!/usr/bin/env python3
"""Compare a retained device-bound ESP build with a separate display registry."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
import hashlib
import json
from pathlib import Path
import sys

from firmware_artifacts import digest, verify_bundle

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'registry'))
from registry import header, load

TARGETS = {
    'CORESE_LIVE_CLIENT': 'corese',
    'PTOB_SS3_RC': 'ss3',
    'PTOB_HV4_RC': 'hv4',
    'PTOB_HV4_GM': 'hv4',
    'PTOB_TWATCH_RC': 'twatch',
}


def check(bundle, registry):
    if registry.resolve().is_relative_to(bundle.resolve()):
        raise ValueError('Supply the deployment registry outside the bundle')
    expected = load(registry)
    verified = verify_bundle(bundle)
    raw = (bundle/'receipt.json').read_bytes()
    if hashlib.sha256(raw).hexdigest() != verified['receipt_sha256']:
        raise ValueError('Receipt changed during verification')
    receipt = json.loads(raw)
    target = TARGETS.get(receipt.get('artifact_class') or receipt.get('kind'))
    if not target or verified['application'] != f'target/ptob_{target}.bin':
        raise ValueError('Unsupported device-bound application')
    inputs = bundle/'local'
    artifacts = receipt['artifacts']
    for path in ('local/device.json', 'local/registry.json', 'local/ptob_registry.h', verified['application']):
        if artifacts.get(path) != digest(bundle/path):
            raise ValueError('Unbound build input or application')
    device = json.loads((inputs/'device.json').read_text())
    identity = device['device_id']
    row = expected['devices'].get(identity, {})
    if (row.get('target') != target or row.get('alias') != device['label'] or
            identity != '0000'+device['factory_mac'].replace(':','')):
        raise ValueError('Registry target, alias or factory binding mismatch')
    if load(inputs/'registry.json') != expected:
        raise ValueError('Stale registry snapshot')
    generated = header(expected).encode()
    for name in artifacts:
        if Path(name).name == 'ptob_registry.h' and (bundle/name).read_bytes() != generated:
            raise ValueError('Stale registry header')
    # Current ESP builds retain all three little-endian lookup arrays.
    # Treat any compiler/layout change as requiring manual review.
    entries = sorted(expected['devices'].items())
    ids = b''.join(int(identity, 16).to_bytes(8, 'little') for identity, _ in entries)
    offsets = []
    aliases = bytearray()
    for _, entry in entries:
        offsets.append(len(aliases))
        aliases.extend(entry['alias'].encode('ascii') + b'\0')
    width = 1 if len(aliases) <= 256 else 2
    indices = b''.join(offset.to_bytes(width, 'little') for offset in offsets)
    image = (bundle/verified['application']).read_bytes()
    if hashlib.sha256(image).hexdigest() != verified['application_sha256']:
        raise ValueError('Application changed during verification')
    if any(table not in image for table in (ids, indices, aliases)):
        raise ValueError('Expected registry tables missing from application')
    return dict(target=target, aliases=len(entries), application_sha256=verified['application_sha256'],
                receipt_sha256=verified['receipt_sha256'], scope='OFFLINE_MAP_ONLY')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bundle', required=True, type=Path)
    parser.add_argument('--registry', required=True, type=Path)
    args = parser.parse_args()
    try:
        print(json.dumps(check(args.bundle, args.registry)))
    except (OSError, ValueError, KeyError, TypeError, AttributeError):
        parser.error('Device map verification failed. Check registry, device binding and retained build.')
