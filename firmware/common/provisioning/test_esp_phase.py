"""Check the nominal ESP relay endpoint across common and existing profiles.

Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


class EspRelayPhase(unittest.TestCase):
    def test_endpoint(self):
        here = Path(__file__).resolve().parent
        profiles = [
            (11697, 'N30', 'ESP_P1'),
            (0, 'N30'),
            (0, 'N30', 'ESP_P1', 'TWATCH'),
            (4026, 'W12_SYNC_WATCHDOG', 'ESP_P1'),
            (4026, 'W12_SYNC_WATCHDOG'),
            (0,),
        ]
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / 'phase'
            for expected, *flags in profiles:
                with self.subTest(profile=flags):
                    subprocess.run([
                        os.environ.get('CXX', 'c++'), '-std=c++20',
                        '-Wall', '-Wextra', '-Werror', f'-DEXPECTED_NS={expected}',
                        *['-DPTOB_' + name for name in flags],
                        '-I', here.parents[1] / 'w12/main',
                        here / 'esp/tests/relay_phase.cpp', '-o', exe,
                    ], check=True)
                    subprocess.run([exe], check=True)

    def test_gate_accounting(self):
        source = Path(__file__).resolve().parent / 'esp/tests/qualification_time.cpp'
        with tempfile.TemporaryDirectory() as tmp:
            exe = Path(tmp) / 'gate'
            subprocess.run([os.environ.get('CXX', 'c++'), '-std=c++20',
                            '-Wall', '-Wextra', '-Werror', source, '-o', exe], check=True)
            subprocess.run([exe], check=True)
