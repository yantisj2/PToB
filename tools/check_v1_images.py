#!/usr/bin/env python3
"""Audit Standard BLE image inputs and linked codecs. Never opens a device."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
import hashlib
import json
from pathlib import Path
import re
import shlex
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
TARGETS = {
    'PTOB_HT1_GMRC': 'ht1', 'PTOB_T096_RC7': 't096', 'PTOB_W12_RC': 'w12', 'PTOB_N30_RC': 'n30',
    'CORESE_LIVE_CLIENT': 'corese', 'PTOB_SS3_RC': 'ss3',
}
REQUIRED = {'gm7_ad_decode', 'r2_group_join_decode', 'r2_group_relay_decode3', 'rc7_decode'}
RETIRED = {'r2_group_precision_encode', 'r2_group_precision_decode', 'r2_precision_encode',
           'r2_precision_decode', 'r2_group_relay_decode', 'r2_group_relay_encode',
           'r2_group_relay_decode2', 'r2_group_relay_encode2', 'r2_relay_decode', 'r2_relay_encode',
           'r2_relay_origin_sign', 'r2_relay_parse_authenticated', 'r2_relay_validate',
           'r2_precision_parse_authenticated', 'r2_group_origin_sign', 'r2_group_origin_sign2'}
EXCLUDED = {'PTOB_RC9', 'PTOB_N30_RC9_SERVER', 'R2_RC_DIVERSITY'}


def source_problems(root=ROOT):
    # Scan before preprocessing so a host-only guard cannot hide a retired codec.
    issues = []
    for target in ('w12', 'ss3', 'n30'):
        app = root / 'firmware' / target / 'main'
        selectors = (app / 'CMakeLists.txt').read_text()
        if any(token in selectors for token in ('r2-p1', 'r2-a5', 'r2/precision_codec.c')):
            issues.append(f'{target}: retired profile selector')
        if any((app / 'r2').glob('precision_codec.*')):
            issues.append(f'{target}: retired fallback codec')
    for directory in ('t096/protocol', 'w12/main/r2/r2-g1', 'ss3/main/r2/r2-g1'):
        base = root / 'firmware' / directory
        for path in sorted(base.rglob('*')):
            if path.suffix not in ('.c', '.h', '.inc', '.cpp', '.hpp'):
                continue
            identifiers = set(re.findall(r'\w+', path.read_text()))
            for symbol in sorted(RETIRED & identifiers):
                issues.append(f'{path.relative_to(root)}: retired {symbol}')
    return issues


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
    if name in ('ss3', 'w12', 'n30') and r.get('profile') != 'RC':
        problems.append('expected receiver build')
    esp_receiver = name in ('w12', 'n30')
    if esp_receiver:
        if (r.get('standard_ble') is not True or r.get('common_image') is not True
                or r.get('listening_percent') != 100 or r.get('runtime_modes') != ['RC']
                or any(r.get(k) is not False for k in ('estimated_relay', 'rc9', 'lora_rx'))):
            problems.append('expected Standard BLE100 receiver without estimated TX or LoRa')
        manifest = folder / 'manifest.json'
        if sha(manifest) != r['artifacts']['manifest.json']:
            raise ValueError('manifest receipt mismatch')
        m = json.loads(manifest.read_text())
        if (m.get('provisioning') != 'P1' or m.get('release_approved') is not False
                or m.get('status') != 'commissioning-candidate' or r.get('commissioning') is not True
                or not re.fullmatch('[0-9a-f]{64}', m.get('configuration_sha256', ''))
                or len(m.get('supported_upgrades', [])) != 1
                or not re.fullmatch('[0-9a-f]{64}', m['supported_upgrades'][0])
                or m.get('registry_sha256') != r.get('registry_sha256')):
            problems.append('missing device-bound P1 commissioning evidence')
        if sha(folder / 'registry.json') != r['artifacts']['registry.json'] or (
                r.get('registry_sha256') != r['artifacts']['registry.json']):
            raise ValueError('registry receipt mismatch')
    for f in (base + '.elf', base + '.bin', 'target/compile_commands.json'):
        if sha(folder / f) != r['artifacts'][f]:
            raise ValueError('receipt mismatch for ' + f)
    rows = json.loads((folder / 'target/compile_commands.json').read_text())
    units = {'rc_dynamic.c', 'group_join.c', 'gm7_codec.c', 'group_precision.c',
             'precision_codec.c', 'relay_codec.c'}
    if esp_receiver:
        for row in rows:
            src = Path(row['file']).name
            command = row['command']
            if src in ('rc9.cpp', 'w12_lora_radio.cpp', 'lora_core.c', 'lora_passive.c') or any(
                    flag in command for flag in ('-DV12_R2_RC7_TX_ESTIMATE_LAB',
                                                 '-DPTOB_W12_LORA_RX', '-DPTOB_N30_LORA_RX_ONLY')):
                problems.append('excluded receiver implementation in ' + src)
            if src == 'native_lora.cpp' and '-DV12_LORA_FORCED_OFF=1' not in shlex.split(command):
                problems.append('LoRa stub must be disabled')
    seen = set()
    for row in rows:
        src = Path(row['file']).name
        if (src in ('precision_codec.c', 'relay_codec.c') and
                Path(row['file']).parent.name != ('protocol' if nordic else 'r2-g1')):
            problems.append('unexpected codec source ' + row['file'])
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
    source_issues = source_problems()
    ok = not dirty and not source_issues and all(not row['problems'] for row in results)
    print(json.dumps(dict(scope='supplied Standard BLE images only', revision=revision,
                          dirty=dirty, source_problems=source_issues, passed=ok, images=results), indent=2))
    return 0 if ok else 1


if __name__ == '__main__':
    sys.exit(main())
