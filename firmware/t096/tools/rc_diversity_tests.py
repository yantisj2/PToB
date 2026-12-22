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
for mode in ('standard','diversity','t096','ht1'):
    target = args.out / mode
    subprocess.run([os.environ.get('CC', 'clang'), '-std=c11', '-Wall', '-Wextra',
                    '-Werror', '-Wno-default-const-init-var-unsafe', '-fsanitize=address,undefined',
                    '-fno-sanitize-recover=all', '-I', app/'include', '-I', app/'protocol',
                    '-I', tiny/'include', *(['-DR2_RC_DIVERSITY=1'] if mode=='diversity' else []),
                    *(['-DR2_RC_PROFILE=1','-DR2_HT1=1'] if mode=='ht1' else ['-DR2_RC_PROFILE=1'] if mode=='t096' else []),
                    app/'tests/rc_diversity_test.c', app/'src/rc_boundary.c',
                    app/'protocol/group_auth.c',
                    *(tiny/'source'/n for n in ('hmac.c', 'sha256.c', 'utils.c')),
                    '-o', target], check=True, timeout=30)
    subprocess.run([target], check=True, timeout=10)
