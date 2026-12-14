# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""Exercise the real rate fitter with intact and interrupted relay trains."""
import argparse
import os
from pathlib import Path
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument('--deps', type=Path, required=True)
parser.add_argument('--out', type=Path, required=True)
args = parser.parse_args()
args.out.mkdir(exist_ok=False)
app = Path(__file__).resolve().parents[1]
tiny = args.deps.resolve() / 'modules/crypto/tinycrypt/lib'
for enabled in (False, True):
    target = args.out / ('diversity' if enabled else 'standard')
    subprocess.run([os.environ.get('CC', 'clang'), '-std=c11', '-Wall', '-Wextra',
                    '-Werror', '-Wno-default-const-init-var-unsafe', '-fsanitize=address,undefined',
                    '-fno-sanitize-recover=all', '-I', app/'include', '-I', app/'protocol',
                    '-I', tiny/'include', *(['-DR2_RC_DIVERSITY=1'] if enabled else []),
                    app/'tests/rc_diversity_test.c', app/'src/rc_boundary.c',
                    app/'protocol/group_auth.c', app/'protocol/rc_dynamic.c',
                    *(tiny/'source'/n for n in ('hmac.c', 'sha256.c', 'utils.c')),
                    '-o', target], check=True, timeout=30)
    subprocess.run([target], check=True, timeout=10)
