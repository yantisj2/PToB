#!/usr/bin/env python3
"""Run simulated Nordic correction histories without opening a device.

python3 firmware/t096/tools/rc_history_fuzz.py --deps artifacts/deps --out artifacts/history
"""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
import json
import os
from pathlib import Path
import re
import subprocess

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--deps', type=Path, required=True)
parser.add_argument('--out', type=Path, required=True)
parser.add_argument('--ht1', action='store_true', help='Use HT1 lock limits')
parser.add_argument('--seed', type=int, default=74731)
parser.add_argument('--cases', type=int, default=100000)
args = parser.parse_args()
if not (1 <= args.seed <= 0xffffffff and 1 <= args.cases <= 10000000):
    parser.error('Expected nonzero uint32 seed and 1 to 10000000 cases')
app = Path(__file__).resolve().parents[1]
tiny = args.deps.resolve() / 'modules/crypto/tinycrypt/lib'
out = args.out.resolve()
out.mkdir(parents=True, exist_ok=False)
service = (app / 'src/rc_dynamic_service.c').read_text()
# Both static owner gates are radio independent. Compile their actual bodies
# against the fixture state, as in rc_source_wait_tests.py.
parts = []
for pattern in (r'^#define RC_FIELD_HOLD_TICKS .*$', r'^  reset_local_fit\(own_depth .*?;$',
                r'^static bool parent_receive_packet\([^;]+?\{[\s\S]*?^\}',
                r'^static bool precision_map_at\([^;]+?\{[\s\S]*?^\}'):
    matches = re.findall(pattern, service, re.M)
    if len(matches) != 1:
        raise RuntimeError('Review changed owner code: ' + pattern)
    parts.append(matches[0])
parts[1] = 'static void select_hold(unsigned own_depth) {\n' + parts[1] + '\n}'
(out / 'owner.h').write_text('\n'.join(parts) + '\n')
sources = [app / 'tests/rc_history_fuzz.c', app / 'src/rc_boundary.c',
           app / 'protocol/rc_dynamic.c', app / 'protocol/group_auth.c',
           *(tiny / 'source' / n for n in ('hmac.c', 'sha256.c', 'utils.c'))]
exe = out / 'test'
cmd = [os.environ.get('CC', 'clang'), '-std=c11', '-O1', '-g', '-Wall', '-Wextra',
       '-Werror', '-Wno-default-const-init-var-unsafe', '-fsanitize=address,undefined',
       '-fno-sanitize-recover=all', '-DR2_TZ_WIRE=1', '-DR2_RC_PROFILE=1',
       *('-I' + str(d) for d in (app / 'include', app / 'protocol', tiny / 'include', out)),
       *sources, '-o', exe]
if args.ht1:
    cmd.insert(1, '-DR2_HT1=1')
subprocess.run(cmd, check=True, timeout=60)
report = subprocess.check_output([exe, str(args.seed), str(args.cases)], text=True, timeout=120)
result = json.loads(report)
result['target'] = 'ht1' if args.ht1 else 't096'
result['ring_wraps'] = (args.cases + 7) // 8
(out / 'receipt.json').write_text(json.dumps(result, indent=2) + '\n')
print(json.dumps(result))
