# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""BLE Host Channel Classification bytes in HCI transmission order."""
import re


def channel_map(value):
    if not isinstance(value, str) or not re.fullmatch('[0-9a-f]{10}', value):
        raise ValueError('Expected five lowercase hex bytes in HCI order')
    bits = int.from_bytes(bytes.fromhex(value), 'little')
    if bits >> 37 or bits.bit_count() < 21:
        raise ValueError('Require at least 21 of channels 0 through 36 and clear reserved bits')
    return value
