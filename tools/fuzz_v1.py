"""Fast offline PToB timing, renewal and relay checks. No device access."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parents[1]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('sdk', 'deps', 'out'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--gm', action='store_true', help='Include the longer GM owner and yield tests')
    args = parser.parse_args()
    sdk, deps, out = (path.resolve() for path in (args.sdk, args.deps, args.out))
    env = dict(os.environ, IDF_PATH=str(sdk), UBSAN_OPTIONS='halt_on_error=1')
    env.pop('PYTHONOPTIMIZE', None)
    history = ['firmware/t096/tools/rc_history_fuzz.py', '--deps', deps, '--cases', '1000000']
    jobs = {
        't096': history,
        'ht1': history + ['--ht1'],
        'renewal': ['firmware/w12/tools/g1_host_tests.py', '--selection', 'renewal'],
        'permissions': ['firmware/w12/tools/rc7_permission_e2e.py', '--tz', '--model-only',
                        '--fuzz', '--sdk', sdk, '--cc', env.get('CC', 'clang')],
    }
    if args.gm:
        jobs['owner'] = ['firmware/t096/tools/gm7_tests.py', '--deps', deps]
    out.mkdir(exist_ok=False, parents=True)
    started = time.monotonic()

    def run(name):
        log = out / (name + '.log')
        command = [sys.executable, '-B', *jobs[name], '--out', out / name]
        with log.open('wb') as stream:
            try:
                code = subprocess.run(command, env=env, cwd=ROOT, stdout=stream,
                                      stderr=subprocess.STDOUT, timeout=600).returncode
            except subprocess.TimeoutExpired:
                code = 124
        print(name, 'PASS' if not code else f'FAIL (see {log})', flush=True)
        return dict(exit=code, log_sha256=hashlib.sha256(log.read_bytes()).hexdigest())

    with ThreadPoolExecutor(max_workers=4) as pool:
        results = dict(zip(jobs, pool.map(run, jobs)))
    passed = all(row['exit'] == 0 for row in results.values())
    report = dict(hardware=False, passed=passed, checks=results,
                  seconds=round(time.monotonic() - started, 2))
    (out / 'receipt.json').write_text(json.dumps(report, indent=2) + '\n')
    return 0 if passed else 1


if __name__ == '__main__':
    sys.exit(main())
