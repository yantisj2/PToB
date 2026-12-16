#!/usr/bin/env python3
"""Render native framebuffers at integer scale. MIT, Jonathan Yantis, 2026."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile
from PIL import Image

app = Path(__file__).resolve().parents[1]
core = app.parent / 'w12'
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--out', type=Path, required=True)
out = parser.parse_args().out
out.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory() as tmp:
    binary = Path(tmp) / 'hv4-preview'
    llvm = Path('/opt/homebrew/opt/llvm/bin/clang++')
    compiler = [os.environ.get('CXX', str(llvm) if llvm.exists() else 'c++'), '-std=c++20', '-O1',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                    '-I', core/'main/r2/r2-g1', '-I', core/'main/r2/rc7/include',
                    '-I', core/'legacy/reference', '-I', app/'main', '-I', core/'main', '-I', core/'legacy',
                    app/'tests/preview.cpp', '-o', binary]
    for defines in ([], ['-DPTOB_HV4_GM=1']):
        subprocess.run([compiler[0], '-std=c++17', '-fsanitize=address,undefined',
                        *defines, '-I', app/'main', app/'tests/menu.cpp', '-o', binary], check=True)
        subprocess.run([binary], check=True)
        subprocess.run(compiler + defines, check=True)
        subprocess.run([binary, out], check=True)
    for revision in (42, 43):
        subprocess.run([os.environ.get('CXX', str(llvm) if llvm.exists() else 'c++'), '-std=c++20', '-O1',
                        '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-DPTOB_HV4=1', '-DPTOB_W12_LORA_RX=1', f'-DHV4_FEM={revision}',
                        '-DR2_LORA_FIXED500_EVENT_DELAY_NS=99328000',
                        '-I', core/'tests/lora_fakes', '-I', core/'main', '-I', app/'main',
                        app/'tests/sx1262.cpp', '-o', binary], check=True)
        subprocess.run([binary], check=True)
for filename, pages in [('pages', ['clock', 'system', 'precision', 'shadow']),
                        ('sync', ['limit', 'sync', 'unknown', 'sync-saver']),
                        ('modes', ['gm-menu', 'rc-menu', 'gm-switch', 'rc-profile']),
                        ('gm', ['gm-search', 'gm-dwell', 'gm-ready', 'gm-peer']),
                        ('primary', ['gm-dwell', 'gm-hot', 'gm-active', 'gm-peer']),
                        ('service', ['gm-active', 'gm-precision', 'gm-service', 'gm-shadow']),
                        ('controls', ['opening', 'gm-ble', 'rc-ble', 'lora-menu']),
                        ('link', ['hop3', 'lora-live', 'lora-wait', 'requested']),
                        ('actions', ['power-menu', 'release', 'menu-exit', 'gm-sync']),
                        ('states', ['search', 'off', 'hold', 'menu'])]:
    sheet = Image.new('RGB', (268, 140), '#273140')
    for i, page in enumerate(pages):
        raw = (out / (page + '.bin')).read_bytes()
        assert len(raw) == 1024
        screen = Image.new('RGB', (128, 64), '#05080c')
        for y in range(64):
            for x in range(128):
                if raw[128*(y//8)+x] & (1 << (y%8)):
                    screen.putpixel((x, y), (82, 201, 255))
        if page in ('gm-active', 'clock', 'gm-menu', 'gm-service', 'shadow', 'gm-dwell'):
            screen.resize((512, 256), Image.NEAREST).save(out / (page + '.png'))
        sheet.paste(screen, (4+i%2*132, 4+i//2*68))
    sheet.resize((1072, 560), Image.NEAREST).save(out / (filename + '.png'))
