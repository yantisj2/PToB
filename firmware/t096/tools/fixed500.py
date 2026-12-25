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


# Board estimates for display. Never treat them as a precision qualification.
RX_DEFAULTS = {
    't096': {'mr': 51363754, 'sr': 12815634},
    'ht1': {'mr': 51363846, 'sr': 12815636},
}


def profiles(target, lr62=True, *, historical=False):
    # Only archived receipts need schedule 8 or the older training fields.
    delays = RX_DEFAULTS[target]
    result = dict(wire=3, default='LR',
                LR=dict(schedule=12, sf=8, cr=5, bandwidth_hz=62500, channels=64,
                        first_hz=902400000, spacing_hz=400000, pair_s=30, meta_s=180,
                        meta_hz=922400000, meta_bandwidth_hz=500000, meta_sf=11, meta_cr=8,
                        train_s=180, fit_s=300, calibration='RAW_UNQUALIFIED', rx_delay_ns=0,
                        recovery='META_GRID_TWO_HOPS_PER_SLOT') if lr62 else
                   dict(schedule=8, sf=11, pair_s=30, meta_s=360, train_s=180, fit_s=300),
                MR=dict(schedule=9, sf=10, pair_s=15, meta_s=360, train_s=90, fit_s=150,
                        calibration='BOARD_ESTIMATE_UNQUALIFIED', rx_delay_ns=delays['mr']),
                HF=dict(schedule=11, sf=5, cr=7, pair_s=1, meta_s=60, train_s=6, fit_s=10,
                        calibration='BOARD_ESTIMATE_UNQUALIFIED', rx_delay_ns=1763750),
                SR=dict(schedule=10, sf=8, pair_s=5, meta_s=180, train_s=30, fit_s=50,
                        calibration='BOARD_ESTIMATE_UNQUALIFIED', rx_delay_ns=delays['sr']))

    if lr62 and not historical:
        lr = result['LR']
        del lr['fit_s'], lr['train_s']
        lr.update(min_pairs=4, early_prediction_limit_ns=10000, fit_pairs=5,
                  prediction_window=8, shadow_delay_ns=102500000, export_authority=False)
    return result
