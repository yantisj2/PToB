#!/usr/bin/env python3
"""Assemble a standalone receiver component from an explicit source list."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
import hashlib
import json
from pathlib import Path
import shutil

ROOT = Path(__file__).resolve().parents[1]
RX = Path('02_minimal_receiver/components/ptob_rx')


def export(root, dest, *, staged=False):
    if not staged:
        dest.mkdir(parents=True, exist_ok=False)
    files = {'CMakeLists.txt': RX / 'CMakeLists.txt', 'LICENSE': Path('LICENSE'),
             'NOTICE.md': Path('NOTICE.md'), 'dependencies.lock.json': Path('dependencies.lock.json'),
             'sdkconfig.example': Path('02_minimal_receiver/sdkconfig.defaults')}
    for name in ('direct_wire', 'relay_wire', 'tracking', 'receiver_clock', 'ptob_rx',
                 'receive_stamp', 'rx_nimble', 'join_nimble', 'rx_port'):
        for ext in ('h', 'c'):
            if (name, ext) in (('rx_nimble', 'h'), ('rx_port', 'c')):
                continue
            filename = f'{name}.{ext}'
            files[filename] = RX / filename
    for name in ('ref_clock.c', 'ref_clock.h', 'ref_timebase.h'):
        files['shared/' + name] = Path('components/ref_clock') / name
    for name in ('counter.c', 'counter.h', 'radio_math.c', 'radio_math.h'):
        files['shared/' + name] = Path('01_wireless_softpll/ports/esp32s3') / name
    manifest = {}
    for name, relative in files.items():
        source, target = root / relative, dest / name
        if source.is_symlink() or not source.is_file():
            raise ValueError(f'Unexpected input {relative}')
        if source != target:
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, target)
        manifest[name] = hashlib.sha256(target.read_bytes()).hexdigest()
    (dest / 'manifest.json').write_text(json.dumps(manifest, indent=2, sort_keys=True) + '\n')
    return manifest


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True, help='new ptob_rx component directory')
    args = parser.parse_args()
    print(f'Exported {len(export(ROOT, args.out))} files to {args.out}')
