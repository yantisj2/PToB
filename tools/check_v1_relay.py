#!/usr/bin/env python3
"""Exchange actual locator, control and timing bytes between three firmware codecs."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
import os
from pathlib import Path
import subprocess
import tempfile


def build(out, target, sdk, firmware):
    crypto = sdk / 'components/bt/host/nimble/nimble/ext/tinycrypt'
    base = firmware / target
    rc = base if target == 't096' else base / 'main/r2/rc7'
    group = rc / 'protocol' if target == 't096' else base / 'main/r2/r2-g1'
    sources = [rc / 'protocol/rc_dynamic.c', rc / 'src/rc_boundary.c',
               group / 'group_auth.c', crypto / 'src/sha256.c', crypto / 'src/utils.c',
               crypto / 'src/hmac.c' if target == 't096' else base / 'main/g1_hmac.c']
    exe = out / target
    subprocess.run([os.getenv('CC', 'clang'), '-std=c11', '-DR2_TZ_WIRE=1',
                    *(['-DW12'] if target == 'w12' else []),
                    *(['-DSHALLOW_ONLY'] if target == 'ss3' else []),
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                    *['-I' + str(p) for p in (rc / 'protocol', rc / 'include', group,
                                              crypto / 'include', base / 'main')],
                    Path(__file__).with_name('v1_relay.c'), *sources, '-o', exe],
                   check=True, timeout=60)
    if target != 't096':
        cxx = os.getenv('CXX', str(Path(os.getenv('CC', 'clang')).with_name('clang++')))
        flags = (['-DPTOB_SS3_SERVO'] if target == 'ss3' else
                 ['-DPTOB_W12_BLE_RECOVERY', '-DPTOB_W12_FINE_CLOCK'])
        test = out / 'forwarding'
        subprocess.run([cxx, '-std=c++17', '-DR2_TZ_WIRE=1', *flags,
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-I' + str(base / 'main'), '-I' + str(group),
                        Path(__file__).with_name('v1_forwarding.cpp'), '-o', test],
                       check=True, timeout=60)
        subprocess.run([test], check=True, timeout=15)
        print('PASS local forwarding age <500000 us and signed grant', target, *flags)
    return exe


def run(out, args):
    limits = {'t096': 4, 'w12': 4, 'ss3': 2}
    apps = {k: build(out, k, args.sdk, args.firmware) for k in limits}
    for depth in range(1, 5):
        records = {}
        for sender, exe in apps.items():
            if depth <= limits[sender]:
                records[sender] = subprocess.check_output([exe, 'emit', str(depth)], timeout=15)
            else:
                print(f'D{depth} UNSUPPORTED {sender} producer ->',
                      ', '.join(k for k in apps if k != sender))
        if len(set(records.values())) != 1 or len(next(iter(records.values()))) != 1176:
            raise ValueError(f'depth {depth} encoder disagreement or malformed output')
        for sender, wire in records.items():
            for receiver, exe in apps.items():
                if sender == receiver:
                    continue
                subprocess.run([exe, 'read', str(depth)], input=wire, check=True, timeout=15)
                outcome = 'accepted' if depth <= limits[receiver] else 'unsupported depth rejected'
                print(f'D{depth} {sender} -> {receiver} {outcome}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk', required=True, type=Path)
    parser.add_argument('--firmware', type=Path, default=Path(__file__).resolve().parents[1] / 'firmware')
    with tempfile.TemporaryDirectory() as directory:
        run(Path(directory), parser.parse_args())
