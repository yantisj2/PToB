"""Offline review of a single ESP partition-table sector. No port access.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import hashlib
import struct

ENTRY = struct.Struct('<HBBII16sI')
SECTOR = 4096
BLANK = b'\xff' * SECTOR
LAYOUTS = {
    'n30': [
        ('nvs', 1, 2, 0x9000, 0x5000),
        ('otadata', 1, 0, 0xe000, 0x2000),
        ('app0', 0, 16, 0x10000, 0x330000),
        ('app1', 0, 17, 0x340000, 0x330000),
        ('spiffs', 1, 130, 0x670000, 0x180000),
        ('coredump', 1, 3, 0x7f0000, 0x10000),
    ],
    'w12': [
        ('nvs', 1, 2, 0x9000, 0x6000),
        ('phy_init', 1, 1, 0xf000, 0x1000),
        ('factory', 0, 0, 0x10000, 0x100000),
    ],
}


LAYOUTS['hv4'] = [
    ('nvs', 1, 2, 0x9000, 0x5000),
    ('otadata', 1, 0, 0xe000, 0x2000),
    ('app0', 0, 16, 0x10000, 0x140000),
    ('app1', 0, 17, 0x150000, 0x140000),
    ('spiffs', 1, 130, 0x290000, 0x160000),
    ('coredump', 1, 3, 0x3f0000, 0x10000),
]


LAYOUTS['corese'] = [
    ('nvs', 1, 2, 0x9000, 0x5000),
    ('otadata', 1, 0, 0xe000, 0x2000),
    ('factory', 0, 0, 0x10000, 0x700000),
]
LAYOUTS['ss3'] = [
    ('nvs', 1, 2, 0x9000, 0x6000),
    ('phy_init', 1, 1, 0xf000, 0x1000),
    ('factory', 0, 0, 0x10000, 0x531000),
    ('sys', 1, 129, 0x541000, 0x100000),
    ('vfs', 1, 129, 0x641000, 0x1be000),
]
LAYOUTS['twatch'] = [
    ('nvs', 1, 2, 0x9000, 0x5000),
    ('otadata', 1, 0, 0xe000, 0x2000),
    ('app0', 0, 16, 0x10000, 0x400000),
    ('app1', 0, 17, 0x410000, 0x400000),
    ('ffat', 1, 129, 0x810000, 0x7e0000),
    ('coredump', 1, 3, 0xff0000, 0x10000),
]


def encode(rows):
    entries = b''.join(ENTRY.pack(0x50aa, kind, sub, start, size, name.encode('ascii'), 0)
                       for name, kind, sub, start, size in rows)
    checksum = b'\xeb\xeb' + b'\xff' * 14 + hashlib.md5(entries).digest()
    return (entries + checksum).ljust(SECTOR, b'\xff')


def configuration_start(board):
    return 0x400000 if board in ('w12', 'hv4') else sum(LAYOUTS[board][2][3:]) - 6 * SECTOR


def review(board, original, candidate, reserved):
    """Require exact factory geometry, padding and flags. Caller verifies active slot."""
    rows = LAYOUTS[board].copy()
    if original != encode(rows):
        raise ValueError('Unexpected factory partition table')
    if reserved != BLANK * 6:
        raise ValueError('Configuration region is occupied or unreadable')
    offset = configuration_start(board)
    if board not in ('hv4', 'w12'):
        rows[2] = (*rows[2][:4], offset - 0x10000)
    rows.insert(len(rows) if board == 'hv4' else 3, ('ptob_cfg', 1, 0x40, offset, 6 * SECTOR))
    sector = encode(rows)
    if candidate != sector[:0xc00]:
        raise ValueError('Candidate changes protected layout')
    return sector
