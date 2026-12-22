#!/usr/bin/env python3
"""Build or check the initial T096 and HT1 offline storage matrix.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path.insert(0, str(ROOT / 'tools'))
from firmware_resources import audit

CASES = [('t096', 'RC', False), ('t096', 'RC', True),
         ('ht1', 'RC', True), ('ht1', 'GM', True)]


def build(deps, output):
    if (ROOT/'artifacts').resolve() not in output.parents:
        raise ValueError('Choose a fresh output directory under artifacts/')
    output.mkdir(parents=True, exist_ok=False, mode=0o700)
    bins = deps/'venv/bin'
    env = dict(os.environ, PATH=str(bins) + os.pathsep + os.environ['PATH'])
    bundles = []
    with tempfile.TemporaryDirectory(dir=output) as temp:
        device, enrollment = Path(temp)/'device.json', Path(temp)/'test.json'
        device.write_text(json.dumps(dict(board='heltec_t096_ht_n5262g',
            device_id='0000000000000001', label='TC-01', battery=-1)))
        enrollment.write_text(json.dumps(dict(group_id='0000000000000001',
            key_epoch=1, psk='ab'*32)))
        for target, profile, passive in CASES:
            dest = output/(target+'-'+profile+('-passive' if passive else ''))
            args = [bins/'python', ROOT/'firmware'/target/'tools/build.py',
                    '--deps', deps, '--out', dest, '--profile', profile, '--provisioning-fit']
            if target == 't096':
                args.extend(['--development','--device-config',device,'--enrollment',enrollment])
                if passive:
                    args.extend(['--lora-passive-slow','--lora-transmitter-factory','0000000000000001'])
            subprocess.run(args, cwd=ROOT, env=env, check=True, stdout=sys.stderr)
            bundles.append(dest)
    return bundles


def check(bundles):
    results = []
    if len(bundles) != len(CASES):
        raise ValueError('Expected the four initial Nordic profiles')
    for path, case in zip(bundles, CASES):
        r = audit(path)
        receipt = json.loads((path/'receipt.json').read_text())
        if ((r['target'], r['profile'], r['features']['lora_passive_slow']) != case
                or r['features'].get('provisioning_fit') is not True
                or r['ram']['unallocated'] < 1024):
            raise ValueError('Wrong profile, missing fit mode or insufficient RAM')
        if case[0] == 'ht1' and receipt['enrollment_mode'] != 'SYNTHETIC_OFFLINE_ONLY':
            raise ValueError('HT1 requires an isolated fixture')
        for name in ('store.c','store.h'):
            digest = hashlib.sha256((HERE/name).read_bytes()).hexdigest()
            relative = 'shared_provisioning/'+name
            if (receipt['sources'][relative] != digest or
                    (path/'source'/relative).read_bytes() != (HERE/name).read_bytes()):
                raise ValueError('Stale storage snapshot')
            if name == 'store.c' and receipt['compiled_sources']['generated/source/'+relative] != digest:
                raise ValueError('Wrong compiled storage implementation')
        results.append(r)
    return results


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--deps', type=Path)
    parser.add_argument('--out', type=Path)
    parser.add_argument('--check', nargs=4, type=Path,
                        metavar=('T096_RC','T096_PASSIVE','HT1_RC','HT1_GM'))
    args = parser.parse_args()
    if args.check:
        if args.deps or args.out:
            parser.error('Do not mix build and check arguments')
        paths = args.check
    elif args.deps and args.out:
        paths = build(args.deps.resolve(),args.out.resolve())
    else:
        parser.error('Supply --deps and --out, or --check with four native bundles')
    print(json.dumps(check(paths), indent=2))
