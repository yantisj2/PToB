#!/usr/bin/env python3
"""Production LoRa diagnostics, framing and role changes; no hardware.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT.
"""
import argparse
import hashlib
import json
import os
import re
import subprocess
import zlib
from ht1_console_formats import generate
from pathlib import Path

APP = Path(__file__).resolve().parents[1]


def verify(stream, pages):
    """Decode the full wire stream independently of the firmware CRC and frame parser."""
    lines = iter(stream.splitlines())
    count = 0
    for line in lines:
        count += 1
        prefix = b'0000007b %08x' % count
        payload = next(lines)
        assert line == b'R2 %s %d %08x' % (prefix, len(payload), zlib.crc32(payload))
        assert next(lines) == b'R2 END ' + prefix
        data = json.loads(payload)
        assert data['source'] == '0123456789abcdef' * 4
        assert pages[(count - 1) % len(pages)] in data
    assert count == 3600 * len(pages)
    return count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--deps', type=Path, required=True)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    tiny = args.deps.resolve() / 'modules/crypto/tinycrypt/lib'
    sources = [APP / 'tests/lora_diagnostics_test.c', APP / 'src/core.c',
               APP / 'src/lora_passive_core.c', APP / 'src/lora_receiver_watch.c',
               APP / 'protocol/lora_passive.c', APP / 'src/lora_rc8_policy.c',
               APP / 'protocol/lora_rc8.c', APP / 'protocol/group_auth.c',
               *[tiny / 'source' / (name + '.c') for name in ('hmac', 'sha256', 'utils')]]
    inputs = [*sources, APP / 'src/main.c', APP / 'src/lora_passive_service.c',
              APP / 'src/lora_hw.c', APP / 'src/bounded_json.c',
              APP / 'tests/lora_ram_fixture.h', *sorted((APP / 'include').glob('*.h')),
              *sorted((APP / 'protocol').glob('*.h')), Path(__file__)]
    templates = sorted(p for p in (APP / 'src').iterdir() if p.suffix in ('.c', '.inc'))
    inputs.extend([*templates, APP / 'tools/ht1_console_formats.py'])
    sha = lambda path: hashlib.sha256(path.read_bytes()).hexdigest()
    before = {str(path): sha(path) for path in inputs}
    owner = out / 'owner.c'
    owner.write_text(re.sub(r'^#include[^\n]*\n', '',
                           (APP / 'src/lora_passive_service.c').read_text(), flags=re.M))
    hardware = (APP / 'src/lora_hw.c').read_text()
    start = hardware.index('static struct r2_lora_hw_rejection rejected;')
    admission = out / 'admission.c'
    admission.write_text(hardware[start:hardware.index('\n#endif\nstatic int ', start)])
    main_body = (APP / 'src/main.c').read_text()
    start = main_body.index('static void __attribute__((noinline)) lora_reply(')
    reply = out / 'lora_reply.c'
    send = main_body.index('static void __attribute__((noinline)) send_reply(')
    reply.write_text(main_body[send:main_body.index('static bool diagnostic_busy', send)] +
                     main_body[start:main_body.index('\n}\n#endif', start) + 3])
    compiler = os.environ.get('CC') or (
        '/opt/homebrew/opt/llvm/bin/clang'
        if Path('/opt/homebrew/opt/llvm/bin/clang').is_file() else 'clang')
    flags = [compiler,
             '-std=c11', '-O1', '-g', '-Wall', '-Wextra', '-Werror',
             '-Wno-unused-function', '-Wno-unused-parameter',
             '-Wno-default-const-init-var-unsafe', '-fsanitize=address,undefined',
             '-fno-sanitize-recover=all', '-DR2_LORA_PASSIVE_SLOW=1',
             '-DR2_LORA_FIXED500_EXPERIMENT=1', '-DR2_LORA=1', '-DR2_LORA_DUAL_PROFILE=1','-DR2_LORA_MR_DELAY_NS=51363754','-DR2_LORA_SR_DELAY_NS=12815634',
             '-DR2_PASSIVE_SERVICE_BODY="' + str(owner) + '"',
             '-DR2_HW_ADMISSION_BODY="' + str(admission) + '"',
             '-DR2_LORA_REPLY_BODY="' + str(reply) + '"',
             *['-I' + str(path) for path in (APP / 'include', APP / 'protocol',
                                            APP / 'tests', tiny / 'include')]]
    (out / 'ht1_console_formats_data.h').write_text(generate(
        '\n'.join(p.read_text() for p in templates)))
    passed = False
    results = {}
    lr = ['-DR2_LORA_LR62=1', '-DR2_LORA_FIXED500_RX_REFINEMENT=1']
    try:
        with (out / 'test.log').open('x') as log:
            for profile, options in [('fixed500', []), ('lr62', lr),
                                     ('lr62_trial', [*lr, '-DR2_T096_TIMING_TRIAL=1'])]:
                pages = ['diag', 'accepted', 'utc_job'] + (['generation', 'hf_watch'] if options else [])
                for packed in (False, True):
                    binary = out / (profile + ('-compact' if packed else '-plain'))
                    opts = ['-DR2_COMPACT_CONSOLE_FORMATS=1', '-I' + str(out)] if packed else []
                    subprocess.run([*flags, *options, *opts, *([APP/'src/lora_hf_watch.c'] if options else []), *map(str, sources), '-o', binary],
                                   stdout=log, stderr=subprocess.STDOUT, check=True, timeout=90)
                    frames = subprocess.run([binary], stdout=subprocess.PIPE, stderr=log,
                                            check=True, timeout=60).stdout
                    if not packed:
                        reference = frames
                    else:
                        assert frames == reference, f'{profile} compact replies changed on the wire'
                        results[profile] = dict(replies=verify(frames, pages), role_cycles=400,
                                                sha256=hashlib.sha256(frames).hexdigest())
        assert before == {str(path): sha(path) for path in inputs}, 'Test inputs changed'
        passed = True
    finally:
        (out / 'receipt.json').write_text(json.dumps({
            'passed': passed, 'hardware': False, 'comparisons': results,
            'source_hashes': before,
            'limits': 'Production owner, JSON, core framing and main LoRa reply bodies '
                      'with synthetic capture/radio/console boundaries. Does not exercise '
                      'the USB stack, prove a physical failure cause or qualify hardware.'
        }, indent=2) + '\n')
    print('PASS actual LoRa diagnostics/role/framing stress; no hardware')


if __name__ == '__main__':
    main()
