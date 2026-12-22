#!/usr/bin/env python3
"""Audit Standard BLE image inputs and linked codecs. Never opens a device."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
import hashlib
import json
from pathlib import Path
import shlex
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
TARGETS = {
    'PTOB_HT1_GMRC': 'ht1', 'PTOB_T096_RC7': 't096', 'PTOB_W12_RC': 'w12',
    'CORESE_LIVE_CLIENT': 'corese', 'PTOB_SS3_RC': 'ss3',
}
REQUIRED = {'gm7_ad_decode', 'r2_group_join_decode', 'r2_group_relay_decode3', 'rc7_decode'}
RETIRED = {'r2_group_precision_encode', 'r2_group_precision_decode', 'r2_precision_encode',
           'r2_precision_decode', 'r2_group_relay_decode', 'r2_group_relay_encode',
           'r2_group_relay_decode2', 'r2_group_relay_encode2', 'r2_relay_decode', 'r2_relay_encode',
           'r2_relay_origin_sign', 'r2_relay_parse_authenticated', 'r2_relay_validate',
           'r2_precision_parse_authenticated'}
EXCLUDED = {'PTOB_RC9', 'PTOB_N30_RC9_SERVER', 'R2_RC_DIVERSITY'}


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def audit(folder, nm, revision):
    receipt = folder / 'receipt.json'
    r = json.loads(receipt.read_text())
    name = TARGETS[r.get('artifact_class', r.get('kind'))]
    nordic = name in ('ht1', 't096')
    base = 'target/zephyr/zephyr' if nordic else 'target/ptob_' + name
    problems = []
    complete = 'BUILD_COMPLETE' if name == 'corese' else 'BUILD_COMPLETE_PHYSICAL_UNKNOWN'
    if r['status'] != complete or r.get('source_dirty') is not False or r.get('repository_dirty'):
        problems.append('development, dirty or incomplete build')
    if r['public_commit'] != revision:
        problems.append('source revision mismatch')
    if nordic and (r.get('profile') != 'MESH' or r.get('common_image') is not True):
        problems.append('expected common GM/RC build')
    if name == 'corese' and not r.get('standard_ble'):
        problems.append('Standard BLE option missing')
    if name in ('ss3', 'w12') and r.get('profile') != 'RC':
        problems.append('expected receiver build')
    for f in (base + '.elf', base + '.bin', 'target/compile_commands.json'):
        if sha(folder / f) != r['artifacts'][f]:
            raise ValueError('receipt mismatch for ' + f)
    rows = json.loads((folder / 'target/compile_commands.json').read_text())
    units = {'rc_dynamic.c', 'group_join.c', 'gm7_codec.c', 'group_precision.c'}
    seen = set()
    for row in rows:
        src = Path(row['file']).name
        command = row['command']
        if src not in units and not any(flag in command for flag in EXCLUDED):
            continue
        tokens = shlex.split(command)
        flags = {s[2:].split('=')[0] for s in tokens if s.startswith('-D')}
        if flags & EXCLUDED:
            problems.extend(sorted(flags & EXCLUDED))
        if src not in units:
            continue
        if '-DR2_TZ_WIRE=1' not in tokens or src in seen:
            problems.append('missing current wire selection or duplicate ' + src)
        seen.add(src)
    problems.extend('missing compilation of ' + f for f in sorted(units - seen))
    output = subprocess.check_output([nm, '--defined-only', str(folder / (base + '.elf'))], text=True)
    symbols = {line.split()[-1].split('.')[0] for line in output.splitlines() if line.split()}
    required = REQUIRED | ({'rc7_control_decode', 'rc7_capability_decode'} if name == 'ss3'
                           else {'rc7_control_decode_scoped_tz', 'rc7_locator_decode_tz'})
    problems.extend('missing ' + s for s in sorted(required - symbols))
    problems.extend('retired ' + s for s in sorted(RETIRED & symbols))
    return dict(target=name, commit=r['public_commit'], receipt_sha256=sha(receipt),
                image_sha256=sha(folder / (base + '.bin')), problems=sorted(set(problems)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--nm', default='llvm-nm')
    parser.add_argument('builds', type=Path, nargs='+')
    args = parser.parse_args()
    revision = subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=ROOT, text=True).strip()
    dirty = bool(subprocess.check_output(['git', 'status', '--porcelain'], cwd=ROOT))
    results = []
    for folder in args.builds:
        try:
            results.append(audit(folder, args.nm, revision))
        except (OSError, ValueError, KeyError, subprocess.CalledProcessError) as error:
            results.append(dict(problems=[str(error)]))
    ok = not dirty and all(not row['problems'] for row in results)
    print(json.dumps(dict(scope='supplied Standard BLE images only', revision=revision,
                          dirty=dirty, passed=ok, images=results), indent=2))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
