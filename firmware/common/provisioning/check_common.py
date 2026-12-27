"""Re-inspect one offline image per Nordic board and exercise its radio owner on the host.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import argparse
import contextlib
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
sys.path[:0] = [str(ROOT/'tools'), str(ROOT/'firmware/t096/tools')]
from firmware_resources import audit
from nordic_budget import check_budget
from inspect_build import inspect
from fixed500 import RX_DEFAULTS


from usb_fixture import setup


def radio(app, deps, board):
    tiny = deps/'modules/crypto/tinycrypt/lib'
    with tempfile.TemporaryDirectory() as directory:
        owner = Path(directory)/'owner.c'
        owner.write_text(re.sub(r'^#include[^\n]*\n', '',
                                (app/'src/lora_passive_service.c').read_text(), flags=re.M))
        hw = (app/'src/lora_hw.c').read_text()
        start = hw.index('static struct r2_lora_hw_rejection rejected;')
        admission = Path(directory)/'admission.c'
        admission.write_text(hw[start:hw.index('\n#endif\nstatic int ',start)])
        binary = Path(directory)/'radio'
        subprocess.run([os.getenv('CC','cc'), '-std=c11', '-O1', '-Wall', '-Werror',
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-Wno-default-const-init-var-unsafe', '-Wno-unused-function', '-Wno-unused-parameter', '-Wno-unused-variable',
                        '-DR2_LORA_DUAL_PROFILE=1', '-DR2_COMMON_IMAGE=1', '-DR2_LORA_PASSIVE_SLOW=1', '-DR2_LORA_BOOT_RX=1',
                        '-DR2_LORA_FIXED500_RX_REFINEMENT=1', '-DR2_LORA_FIXED500_EXPERIMENT=1',
                        '-DR2_LORA_FIXED500_EVENT_DELAY_NS=0', '-DR2_LORA_LR62=1',
                        '-DR2_LORA_MR_DELAY_NS='+str(RX_DEFAULTS[board]['mr']),
                        '-DR2_LORA_SR_DELAY_NS='+str(RX_DEFAULTS[board]['sr']),
                        f'-DR2_PASSIVE_SERVICE_BODY="{owner}"', f'-DR2_HW_ADMISSION_BODY="{admission}"',
                        *['-I'+str(app/d) for d in ('include','protocol','tests')],
                        '-I'+str(tiny/'include'), HERE/'test_common_radio.c',
                        *([app/'src/lora_hf_watch.c',app/'src/core.c'] if (app/'src/lora_hf_watch.c').exists() else []),
                        app/'src/lora_passive_core.c', app/'src/lora_receiver_watch.c',
                        app/'protocol/lora_passive.c', app/'src/lora_rc8_policy.c',
                        app/'protocol/lora_rc8.c', app/'protocol/group_auth.c',
                        *[tiny/'source'/(n+'.c') for n in ('hmac','sha256','utils')],
                        '-o', binary], check=True)
        for rc in map(str, range(11)):
            subprocess.run([binary,rc], check=True, timeout=10)


def check(bundle, board, deps):
    r = audit(bundle)
    receipt = json.loads((bundle/'receipt.json').read_text())
    if (r['target'] != board or r['profile'] != 'MESH' or not r['features'].get('common_image')
            or r['ram']['unallocated'] < 1024 or receipt['runtime_modes'] != ['GM','RC']):
        raise ValueError('Expected a common Nordic mesh development bundle')
    for name in ('store.c','store.h','runtime.h'):
        key = 'shared_provisioning/'+name
        digest = hashlib.sha256((HERE/name).read_bytes()).hexdigest()
        if receipt['sources'][key] != digest or (name == 'store.c' and
                receipt['compiled_sources']['generated/source/'+key] != digest):
            raise ValueError('Mismatched shared provisioning source')
    with contextlib.redirect_stdout(sys.stderr):
        inspect(bundle,allow_development=True)
    budget = check_budget(bundle,board,r['flash']['image_bytes'],r['ram']['linked_span'])
    setup(bundle/'source',board,deps)
    radio(bundle/'source',deps,board)
    return dict(target=board, budget=budget, version=r['version'], image_bytes=r['flash']['image_bytes'],
                flash_free=r['flash']['slack_bytes'], static_ram_free=r['ram']['unallocated'],
                image_sha256=receipt['artifacts']['target/zephyr/zephyr.bin'],
                source_sha256=receipt['source_sha256'], simulated_radio_modes=['GM','RC'],
                simulated_setup_states=[1,2,3], hardware=False)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--deps',type=Path,required=True)
    parser.add_argument('t096',type=Path)
    parser.add_argument('ht1',type=Path)
    args = parser.parse_args()
    rows = [check(getattr(args,b).resolve(),b,args.deps.resolve()) for b in ('t096','ht1')]
    if rows[0]['source_sha256'] != rows[1]['source_sha256']:
        raise ValueError('Use the same source snapshot for both boards')
    print(json.dumps(rows,indent=2))
