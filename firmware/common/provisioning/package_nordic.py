"""Stage inspected, unsigned Nordic application candidates for offline review.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import argparse
import hashlib
import json
from pathlib import Path
import tempfile


BASE = 0x26000
LAYOUTS = {'t096': ('T096_SPLIT', 0xd5000), 'ht1': ('HT1_COMBINED', 0xd7000)}


def candidate(bundle, board, row):
    layout, limit = LAYOUTS[board]
    receipt = json.loads((bundle/'receipt.json').read_text())
    inspection = json.loads((bundle/'inspection.json').read_text())
    expected = dict(status='BUILD_COMPLETE_PHYSICAL_UNKNOWN', profile='MESH',
                    flash_layout=layout, enrollment_mode='RUNTIME_STORAGE_V1',
                    runtime_modes=['GM', 'RC'], version=row['version'],
                    source_sha256=row['source_sha256'])
    if (receipt.get('common_image') is not True or receipt.get('source_dirty') is not False
            or any(receipt.get(k) != v for k, v in expected.items())
            or receipt.get('ble_channel_map') or row['target'] != board
            or inspection['executable_end_exclusive'] != limit):
        raise ValueError(f'{board} requires a clean standard common image')
    data = (bundle/'target/zephyr/zephyr.bin').read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    if (not data or len(data) != row['image_bytes'] or BASE + len(data) > limit
            or digest != row['image_sha256']):
        raise ValueError(f'{board} application does not match inspection')
    return dict(board=board, layout=layout, file=f'{board}.bin', sha256=digest,
                size_bytes=len(data), load_address=BASE, application_end_exclusive=limit,
                runtime_modes=['GM', 'RC']), data


def package(bundles, deps, output):
    from check_common import check
    if output.exists():
        raise FileExistsError(output)
    manifest = dict(format=1, status='unsigned-candidate', provisioning='P1',
                    release_approved=False, supported_upgrades=[], supported_downgrades=[],
                    images=[])
    with tempfile.TemporaryDirectory(dir=output.parent) as work:
        for board in LAYOUTS:
            bundle = bundles[board].resolve()
            row = check(bundle, board, deps.resolve())
            for key in ('version', 'source_sha256'):
                if manifest.setdefault(key, row[key]) != row[key]:
                    raise ValueError('Both images must use the same source and version')
            entry, data = candidate(bundle, board, row)
            (Path(work)/entry['file']).write_bytes(data)
            manifest['images'].append(entry)
        (Path(work)/'manifest.json').write_text(json.dumps(manifest, indent=2)+'\n')
        Path(work).rename(output)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--deps', required=True, type=Path)
    parser.add_argument('--out', required=True, type=Path)
    for name in LAYOUTS:
        parser.add_argument(name, type=Path)
    args = parser.parse_args()
    package({name: getattr(args, name) for name in LAYOUTS}, args.deps, args.out)
