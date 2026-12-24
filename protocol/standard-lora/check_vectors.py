"""Offline interoperability checks for the Standard LoRa candidate.
Copyright (c) 2026 Jonathan Yantis. MIT.
"""
import argparse
import hashlib
import hmac
import json
import os
from pathlib import Path
import struct
import subprocess
import tempfile

HERE = Path(__file__).resolve().parent
APP = HERE.parents[1] / 'firmware/t096'


def tag(domain, body):
    group = struct.pack('<BQI', 1, 11, 1)
    return hmac.digest(bytes([1, 2, 3]).ljust(32, b'\0'), domain + group + body, hashlib.sha256)[:16]


def vectors(schedule):
    # Public synthetic group, no identity or enrollment input.
    header = lambda kind: bytes([76, 3, kind, schedule])
    identity = struct.pack('<6Q3I', 3, 2, 3, 2, 0, 0, 1, 1, 17)
    context = tag(b'PTL3CTX1', header(2) + identity + bytes([1, 0, 0, 0]))
    rows = []
    for flags, delay in [(0xc2, {8: 622, 9: 658, 10: 137}[schedule]), (0x42, 0), (2, 0)]:
        meta = header(flags) + identity + struct.pack('<IIQHhHB9x', 0, 1, 10**12, 0, -32768, delay, 1)
        rows.append(meta + tag(b'PTL3MET1', meta))
    for kind, domain in [(3, b'PTL3SYN1'), (4, b'PTL3FOL1')]:
        body = header(kind) + bytes(4)
        if kind == 4:
            body += struct.pack('<Q', 10**12 + (1500000000 if schedule == 10 else 7*10**9))
        rows.append(body + tag(domain, context + body))
    return [row.hex() for row in rows]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--deps', required=True, type=Path)
    args = parser.parse_args()
    expected = json.loads((HERE / 'vectors.json').read_text())
    assert expected == {'LR': vectors(8), 'MR': vectors(9), 'SR': vectors(10)}
    tiny = args.deps / 'modules/crypto/tinycrypt/lib'
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / 'vectors'
        subprocess.run([os.getenv('CC', 'cc'), '-std=c11', '-DR2_LORA_PASSIVE_SLOW',
                        '-DR2_LORA_FIXED500_EXPERIMENT', '-DR2_LORA_DUAL_PROFILE',
                        '-I', APP / 'protocol', '-I', tiny / 'include', HERE / 'vectors.c',
                        APP / 'protocol/lora_passive.c', APP / 'protocol/group_auth.c',
                        *(tiny / 'source' / (name + '.c') for name in ('hmac','sha256','utils')),
                        '-o', exe], check=True)
        subprocess.run([exe, *expected['LR'], *expected['MR'], *expected['SR']], check=True)
    print('PASS LR, MR and SR reference tags, packet bytes, profile isolation and mutations')


if __name__ == '__main__':
    main()
