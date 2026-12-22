"""Compare both HT1 orientations with static, runtime and absent charts.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/'tools'))
from preview import APP, FIXTURE, SAMPLE_MAP, REPO, load_registry, registry_header
from ht1_map_asset import header, chart_payload


def render(path, chart, dynamic):
    path.mkdir()
    (path/'ptob_registry.h').write_text(registry_header(load_registry(REPO/'registry/example.json')))
    flags = []
    if chart:
        flags.append('-DR2_HT1_MINIMAP=1')
        (path/'ht1_map_data.h').write_text(header(chart, sample=True))
    ui = APP/'src/ui_render.c'
    if dynamic:
        # The fixture supplies position examples from the static header. Only
        # the renderer reads the committed bank, exactly as on the card.
        prefix = '#define R2_USB_MINIMAP 1\n'
        if chart:
            payload = chart_payload(chart, 1, 1, 1, sample=True) + bytes(4)
            prefix += '#define HT1_MAP_SAMPLE 1\n'
            pointer = '(const uint8_t[]){' + ','.join(map(str, payload)) + '}'
        else:
            prefix += '#define R2_HT1_MINIMAP 1\n'
            pointer = 'NULL'
        (path/'dynamic.c').write_text(prefix + '#include "ui_render.c"\n'
                                     + f'const uint8_t *r2_chart={pointer};\n')
        ui = path/'dynamic.c'
    subprocess.run([os.getenv('CC', 'clang'), '-std=c11', '-O1', '-Wall', '-Werror',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                    '-DR2_HT1=1', '-DR2_TIMING_DIAGNOSTICS=1', '-DR2_GM7_NATIVE=1',
                    '-DR2_UI_PARTIAL_JOBS=1', '-DR2_LORA=1', '-DR2_LORA_PASSIVE_SLOW=1',
                    '-DR2_TZ_WIRE=1', '-DPTOB_NAME_REGISTRY=1', '-I'+str(path),
                    *['-I'+str(APP/name) for name in ('include','protocol','src')],
                    *flags, FIXTURE, ui, APP/'src/precision.c', '-o', path/'preview'], check=True)
    subprocess.run([path/'preview', path], check=True)
    return {p.name:p.read_bytes() for p in path.glob('*.ppm')}


if __name__ == '__main__':
    for chart in (None, SAMPLE_MAP.read_bytes()):
        with tempfile.TemporaryDirectory() as d:
            static = render(Path(d)/'static', chart, False)
            dynamic = render(Path(d)/'dynamic', chart, True)
            if not static or static != dynamic:
                raise AssertionError('Rendered frames differ')
            print('PASS', len(static), 'frames', 'with chart' if chart else 'without chart')
