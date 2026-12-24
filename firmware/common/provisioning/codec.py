"""Offline payload encoders. No I/O or hardware authorization.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
from enum import IntEnum
from pathlib import Path
import re
import struct
import sys
import zlib

# Keep a single reference for the P1 record and strict schema-1 JSON loader.
ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT/'firmware/t096/provisioning'))
sys.path.insert(0, str(ROOT/'registry'))
from store_model import Record, encode, COMMIT_OFFSET
from registry import load as load_registry


class Target(IntEnum):
    T096 = 1
    HV4 = 2
    N30 = 3
    W12 = 4
    HT1 = 5
    SS3 = 6
    CORESE = 7
    TWATCH = 8


class Kind(IntEnum):
    ENROLL = 1
    MAP = 2
    PREFS = 3


def _rows(names):
    if type(names) is not dict or len(names) > 128:
        raise ValueError('Invalid map size')
    rows = bytearray()
    for key, alias in sorted(names.items()):
        if type(key) is not int or not 0 < key < 2**64:
            raise ValueError('Invalid factory ID')
        if type(alias) is not str or not re.fullmatch('[A-Za-z0-9 _.-]{1,24}', alias) or not alias.strip():
            raise ValueError('Invalid display alias')
        bits = sum(ord(c) << (7*i) for i, c in enumerate(alias))
        rows.extend(struct.pack('<Q', key) + bits.to_bytes(21, 'little'))
    return bytes(rows).ljust(128*29, b'\xff')


def projection(path):
    return {int(k, 16): v['alias'] for k, v in load_registry(path)['devices'].items()}


def _finish(data):
    if len(data) != COMMIT_OFFSET:
        raise ValueError('Wrong record length')
    struct.pack_into('<I', data, 124, zlib.crc32(data[:124] + data[128:]))
    return bytes(data)


def enrollment(target, record, *, names=None, lora=0, lora_profile='lr'):
    """P1 except for HT1, whose combined snapshot has its own magic and CRC."""
    target = Target(target)
    if record.role == 1 and target not in (Target.T096, Target.HT1, Target.HV4):
        raise ValueError('Receiver-only profile')
    data = bytearray(encode(record))
    if type(lora) is not int or lora not in range(4) or (lora and (
            target not in (Target.T096, Target.HT1, Target.HV4, Target.N30, Target.W12, Target.TWATCH) or record.kind != 1 or
            (lora == 2 and (record.role != 1 or target not in (Target.T096, Target.HT1))))):
        raise ValueError('Unsupported LoRa mode')
    if lora_profile not in ('lr', 'mr', 'sr', 'hf') or (lora_profile != 'lr' and not lora):
        raise ValueError('Unsupported LoRa profile')
    if lora:
        data[101] = {'lr': 0, 'mr': 9, 'sr': 10, 'hf': 11}[lora_profile]
        data[43] = lora
        struct.pack_into('<I', data, 124, zlib.crc32(data[:124]))
    if target != Target.HT1:
        if names is not None:
            raise ValueError('Use the separate map pair')
        return bytes(data)
    if names is None:
        names = {}
    if record.kind == 2 and names:
        raise ValueError('Tombstone cannot carry names')
    rows = _rows(names)
    struct.pack_into('<8sHH', data, 0, b'PTOBHT01', 1, COMMIT_OFFSET)
    data[100] = len(names)
    return _finish(data.ljust(380, b'\xff') + rows)


def display(target, kind, generation, device, enrollment_generation, *,
            names=None, rotation=0, battery=0):
    """Return uncommitted bytes. The device alone programs the final word."""
    target, kind = Target(target), Kind(kind)
    if target == Target.HT1 or kind == Kind.ENROLL or (kind == Kind.PREFS and target == Target.T096):
        raise ValueError('No such display pair')
    if not all(type(x) is int and 0 < x < 2**64 for x in (generation, device, enrollment_generation)):
        raise ValueError('Invalid generation or factory ID')
    if names is None:
        names = {}
    if kind == Kind.PREFS and names:
        raise ValueError('Separate map required')
    if type(rotation) is not int or rotation not in (0, 1) or (
            rotation and (target != Target.N30 or kind != Kind.PREFS)):
        raise ValueError('Unsupported rotation')
    if type(battery) is not int or battery not in (0, 1, 2) or (battery and target != Target.T096):
        raise ValueError('Unsupported battery preference')
    rows = _rows(names)
    data = bytearray(380)
    struct.pack_into('<8sHHQQQBBB', data, 0, b'PTOBDSP1', 1, COMMIT_OFFSET, generation,
                     device, enrollment_generation, target, kind, len(names))
    data[128:130] = bytes([rotation, battery])
    return _finish(data + rows)
