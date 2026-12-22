#!/usr/bin/env python3
"""Exercise W12 and SS3 cold SID13 discovery with Example 02, without hardware."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

FW = Path(__file__).resolve().parents[2]
RX = FW / 'examples/esp32-ref/02_minimal_receiver/components/ptob_rx'


def check(target, crypto, out, sanitize):
    main = FW / target / 'main'
    native = (main / 'native_g1.cpp').read_text()
    service, = (line for line in native.splitlines() if line.startswith('const ble_uuid128_t rc_service='))
    relay = (main / 'rc7_relay_native.inc').read_text()
    start = relay.index('bool relay_cap_update(')
    end = relay.index('bool relay_configure(', start)
    (out / 'publisher.inc').write_text(service + '\n' + relay[start:end])
    flags = ['-DR2_TZ_WIRE=1',
             *['-I' + str(p) for p in (out, main, main / 'r2/rc7/include', main / 'r2/r2-g1',
                                        crypto / 'include', RX)]]
    if sanitize:
        flags.extend(['-fsanitize=address,undefined', '-fno-sanitize-recover=all'])
    objects = []
    for source in (main / 'r2/r2-g1/group_auth.c', main / 'r2/rc7/protocol/rc_dynamic.c',
                   main / 'r2/rc7/src/rc_boundary.c', main / 'g1_hmac.c',
                   crypto / 'src/sha256.c', crypto / 'src/utils.c',
                   RX / 'direct_wire.c', RX / 'relay_wire.c'):
        obj = out / (source.stem + '.o')
        subprocess.run([os.getenv('CC', 'clang'), '-std=c11', *flags, '-c', source, '-o', obj], check=True)
        objects.append(obj)
    exe = out / 'discovery'
    subprocess.run([os.getenv('CXX', 'clang++'), '-std=c++20', *flags,
                    FW / 'w12/tests/rc7_discovery.cpp', *objects, '-o', exe], check=True)
    subprocess.run([exe], check=True, timeout=15)
    print(target, 'PASS 185-byte locator and authenticated request')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--sdk', type=Path, required=True)
    parser.add_argument('--sanitize', action='store_true')
    args = parser.parse_args()
    for name in ('w12', 'ss3'):
        with tempfile.TemporaryDirectory() as tmp:
            check(name, args.sdk / 'components/bt/host/nimble/nimble/ext/tinycrypt', Path(tmp), args.sanitize)
