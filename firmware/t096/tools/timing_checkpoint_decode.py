#!/usr/bin/env python3
"""Decode a T096 timing checkpoint page or a sequence of raw USB record chunks."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT

import argparse
import json
from pathlib import Path
import struct
import zlib


RECORD = struct.Struct('<QQQII10HB3sI4s')
COUNTERS = ('losses', 'input', 'device', 'unknown', 'correction_expiries', 'sync_losses',
            'admission_timeouts', 'renewal_timeouts', 'internal_faults', 'permission_expiries')
CAUSES = ('none', 'correction expiry', 'BLE sync loss', 'admission', 'renewal',
          'internal fault', 'unknown', 'local GNSS loss', 'parent roam')


def decode_page(page):
    if not page or len(page) % RECORD.size or len(page) > 4096:
        raise ValueError('Readout must contain between 1 and 64 complete 64-byte chunks')
    records, invalid, empty = [], [], []
    for slot, offset in enumerate(range(0, len(page), RECORD.size)):
        raw = page[offset:offset + RECORD.size]
        if raw == b'\xff' * RECORD.size:
            empty.append(slot)
            continue
        generation, boot, loss_ms, duration_ms, fault, *rest = RECORD.unpack(raw)
        counts = rest[:len(COUNTERS)]
        basis, flags, crc, commit = rest[len(COUNTERS):]
        if commit != b'HDT2' or zlib.crc32(raw[:56]) != crc:
            invalid.append(slot)
            continue
        state = basis & 3
        path = (basis >> 5) & 3
        cause = ((basis >> 2) & 7) | ((basis >> 4) & 8)
        if not generation or not boot or state > 2 or path > 2 or cause >= len(CAUSES):
            invalid.append(slot)
            continue
        records.append({
            'slot': slot,
            'generation': f'{generation:016x}',
            'boot': f'{boot:016x}',
            'state': ('waiting', 'live', 'lost')[state],
            'path': ('none', 'BLE', 'GNSS')[path],
            'last_cause': CAUSES[cause],
            'last_loss_boot_ms': loss_ms,
            'last_duration_ms': duration_ms,
            'last_fault_code': f'{fault:08x}',
            'last_gap_flags': f'{int.from_bytes(flags, "little"):06x}',
            'counts': dict(zip(COUNTERS, counts)),
        })
    return {'records': records, 'empty_slots': empty, 'invalid_slots': invalid}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('readout', type=Path)
    args = parser.parse_args()
    try:
        decoded = decode_page(args.readout.read_bytes())
    except (OSError, ValueError) as error:
        parser.error(str(error))
    print(json.dumps(decoded, indent=2))


if __name__ == '__main__':
    main()
