"""Board defaults for Fixed500 builds. No per-device calibration database."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
from pathlib import Path


def event_delay_ns(target, override=None):
    board = {'t096': 't096_r2', 'ht1': 'ht1'}[target]
    if override is None:
        path = Path(__file__).resolve().parents[1]/'boards/heltec'/board/'fixed500_delay_ns.txt'
        override = int(path.read_text().strip())
    if type(override) is not int or abs(override) > 1_000_000_000:
        raise ValueError('Fixed500 correction must be signed nanoseconds within one second')
    return override
