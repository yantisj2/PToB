#!/usr/bin/env python3
"""Nordic mesh selection, JOIN isolation and real profile drain with fake radio."""
# Copyright 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess

app = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--deps', required=True, type=Path)
parser.add_argument('--out', required=True, type=Path)
args = parser.parse_args()
out = args.out.resolve()
out.mkdir(parents=True, exist_ok=False)
tiny = args.deps.resolve() / 'modules/crypto/tinycrypt/lib'
dispatcher = app / 'src/rc_profile_service.c'
source = dispatcher.read_text()
(out / 'profile.inc').write_text(
    source[source.index('static int transition('):source.index('int r2_service_profile(')] +
    source[source.index('void r2_service_supervise('):source.index('int r2_service_name(')])
inputs = [app/'tests/rc_mesh_test.c', app/'protocol/group_auth.c', app/'protocol/group_join.c',
          *[tiny/'source'/n for n in ('hmac.c', 'sha256.c', 'utils.c')]]
cmd = [os.environ.get('CC', 'clang'), '-std=c11', '-Wall', '-Wextra', '-Werror',
       '-Wno-default-const-init-var-unsafe', '-fsanitize=address,undefined',
       '-fno-sanitize-recover=all',
       *[f'-I{p}' for p in (out, app/'include', app/'protocol', tiny/'include')],
       *map(str, inputs), '-o', str(out/'test')]
files = [*inputs, Path(__file__), dispatcher, app/'include/rc_mesh.h', app/'tests/rc_mesh_profile.h']
passed = False
try:
    subprocess.run(cmd, check=True, timeout=45)
    subprocess.run([out/'test'], check=True, timeout=15)
    passed = True
finally:
    (out/'receipt.json').write_text(json.dumps(dict(passed=passed, hardware=False, command=cmd,
        sources={str(p): hashlib.sha256(p.read_bytes()).hexdigest() for p in files}), indent=2)+'\n')
