#!/usr/bin/env python3
"""Exercise the production monitor with a synthetic clock. Jonathan Yantis, MIT."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--deps', type=Path, required=True)
tiny = parser.parse_args().deps.resolve() / 'modules/crypto/tinycrypt/lib'
app = Path(__file__).resolve().parents[1]
protocol = app.parent / 't096/protocol'
vectors = json.loads((app.parents[1] / 'protocol/gm7_simplified_s2/vectors.json').read_text())
raw, = [bytes.fromhex(v['hex']) for v in vectors['vectors'] if v['name'] == 'announce']
import sys
sys.path.insert(0, str(app.parent / 't096/tests'))
from gm7_fixture import current_wire
raw = current_wire(raw, bytes.fromhex(vectors['public_key_hex']))
llvm = Path('/opt/homebrew/opt/llvm/bin')
cc = os.environ.get('CC', str(llvm / 'clang') if (llvm / 'clang').exists() else 'clang')
cxx = os.environ.get('CXX', str(llvm / 'clang++') if (llvm / 'clang++').exists() else 'clang++')
with tempfile.TemporaryDirectory() as tmp:
    out = Path(tmp)
    (out / 'announce.h').write_text('const uint8_t announce[]={' + ','.join(map(str, raw)) + '};')
    (out / 'freertos').mkdir()
    (out / 'freertos/FreeRTOS.h').write_text(
        'using portMUX_TYPE = int;\n#define portMUX_INITIALIZER_UNLOCKED 0\n'
        '#define portENTER_CRITICAL(p) (++*(p))\n#define portEXIT_CRITICAL(p) (--*(p))\n')
    (out / 'esp_timer.h').write_text('int64_t esp_timer_get_time();')
    flags = ['-DR2_TZ_WIRE=1', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
             '-I.', '-I' + str(app / 'main'), '-I' + str(protocol), '-I' + str(tiny / 'include')]
    sources = [protocol / name for name in ('gm7_codec.c', 'gm7_control.c', 'gm7_owner.c', 'group_auth.c')]
    sources.extend(tiny / 'source' / name for name in ('hmac.c', 'sha256.c', 'utils.c'))
    subprocess.run([cc, '-std=c11', *flags, '-c', *sources], cwd=out, check=True)
    subprocess.run([cxx, '-std=c++17', *flags, app / 'main/gm7_monitor.cpp',
                    app / 'tests/gm7.cpp', *out.glob('*.o'), '-o', 'test'], cwd=out, check=True)
    subprocess.run(['./test'], cwd=out, check=True, timeout=15)

    core = app.parent / 'w12'
    flags[:0] = ['-I' + str(core / 'main/gm7'), '-I' + str(core / 'main/r2/r2-g1')]
    flags += ['-DPTOB_HV4_PRIMARY=1', '-DPTOB_W12_FINE_CLOCK=1',
              '-I' + str(core / 'legacy'), '-I' + str(core / 'main')]
    subprocess.run([cc, '-std=c11', *flags, '-c', *sources], cwd=out, check=True)
    subprocess.run([cxx, '-std=c++17', *flags, app / 'main/gm7_monitor.cpp',
                    app / 'tests/primary.cpp', *out.glob('*.o'), '-o', 'primary'], cwd=out, check=True)
    subprocess.run(['./primary'], cwd=out, check=True, timeout=15)

    subprocess.run([cxx, '-std=c++17', *flags, app / 'tests/journal.cpp',
                    '-o', 'journal'], cwd=out, check=True)
    subprocess.run(['./journal'], cwd=out, check=True, timeout=15)
