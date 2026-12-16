#!/usr/bin/env python3
"""Offline reverse bridge checks with synthetic radio events. MIT Jonathan Yantis."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

tests = Path(__file__).resolve().parent
repo = tests.parents[2]
mhat = repo/'firmware/mhat'
t = repo/'firmware/t096'
p = t/'protocol'


def markers(path):
    if path is None:
        for i in range(96):
            tick = 4200000000+i*3200000+(80000000 if i>=48 else 0)
            yield tick, 1800000000000000000+tick*125//2, tick+320000
        return
    pending = None
    for line in path.open():
        row = json.loads(line)
        if row['kind'] == 'label':
            if pending:
                raise ValueError('unacknowledged label')
            pending = (row['seq'], row['tick'], row['tai_ns'])
        if row['kind'] == 'status' and pending:
            r = row['receiver']
            if not row['ack'] or pending != (r['seq'],r['edge_tick'],r['tai_ns']):
                raise ValueError('label mismatch')
            yield r['edge_tick'], r['tai_ns'], r['tick']
            pending = None
    if pending:
        raise ValueError('trailing label')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--deps', type=Path, required=True)
    parser.add_argument('--jsonl', type=Path, help='private feed log, default is synthetic')
    a = parser.parse_args()
    tiny = a.deps.resolve()/'modules/crypto/tinycrypt/lib'
    flags = [os.getenv('CC','clang'), '-std=c11','-Wall','-Werror',
             '-Wno-default-const-init-var-unsafe','-fsanitize=address,undefined',
             '-fno-sanitize-recover=all','-DR2_RC_AUTO=1','-DMHAT_PTP_OBSERVER=1',
             '-DR2_TZ_WIRE=1', *['-I'+str(d) for d in (mhat/'include',t/'include',p,tiny/'include')]]
    common = [p/'group_auth.c',p/'group_join.c',
              *(tiny/'source'/f for f in ('hmac.c','sha256.c','utils.c'))]
    cases = {
        'permit':[tests/'reverse_permit.c',*common],
        'map':[mhat/'tests/shadow_test.c'],
        'owner':[tests/'reverse_owner.c',*common,p/'gm7_owner.c',p/'gm7_codec.c',p/'gm7_control.c'],
        'standby':[tests/'reverse_standby.c',*common,p/'gm7_codec.c',p/'gm7_control.c'],
        'client':[tests/'reverse_client.c',*common,p/'precision_codec.c',p/'relay_codec.c',
                  p/'group_precision.c',t/'src/precision.c',t/'src/rc_boundary.c',t/'src/rc_gm_adapter.c']}
    with tempfile.TemporaryDirectory() as d:
        for name, sources in cases.items():
            binary = Path(d)/name
            subprocess.run([*flags,*sources,'-o',binary],check=True,timeout=60)
            rows = ''.join(f'{e} {a} {b}\n' for e,a,b in markers(a.jsonl)) if name=='client' else ''
            subprocess.run([binary],input=rows,text=True,check=True,timeout=60)


if __name__ == '__main__':
    main()
