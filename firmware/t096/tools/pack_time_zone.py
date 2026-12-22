"""Generate the flash representation from the pinned TZ03 regional dataset.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct

DATA = Path(__file__).resolve().parents[1] / 'data'


def check(condition):
    if not condition:
        raise ValueError('Invalid or unsupported regional time zone data for TZ04')


def sha(data):
    return hashlib.sha256(data).hexdigest()


def changes(previous, row):
    """Emit constant runs, skipping unchanged columns at either end."""
    i = 0
    while i < len(row):
        if row[i] == previous[i]:
            i += 1
            continue
        j = i + 1
        while j < len(row) and row[j] == row[i]:
            j += 1
        while j > i + 1 and row[j-1] == previous[j-1]:
            j -= 1
        yield i, j-i, row[i]
        i = j


def grid(data, base, ids):
    _, _, height, width, scale, reserved = struct.unpack_from('<hh4B', data, base)
    check(height and width and scale in (1, 2) and not reserved)
    offsets = struct.unpack_from(f'<{height+1}H', data, base+8)
    block = bytearray(data[base:base+7]) + bytes(2*((height+15)//16))
    for y, (start, stop) in enumerate(zip(offsets, offsets[1:])):
        check(8+2*len(offsets) <= start < stop <= len(data)-base and (stop-start)%2)
        runs = data[base+start:base+stop-1] + bytes([width, data[base+stop-1]])
        row = bytearray()
        for end, zone in zip(runs[::2], runs[1::2]):
            check(len(row) < end <= width and (zone <= ids or zone == 255))
            row.extend([zone]*(end-len(row)))
        if y % 16 == 0:
            previous = bytes(width)
            struct.pack_into('<H', block, 7+2*(y//16), len(block)+2)
        patches = list(changes(previous, row))
        block.append(len(patches))
        for x, n, zone in patches:
            block.extend([x, (127 if zone == 255 else zone) | (128 if n > 1 else 0)])
            if n > 1:
                block.append(n)
        previous = row
    return struct.pack('<H', len(block)+2) + block


def pack(data, manifest):
    magic, start, end, count, calendars, records, tables, events, names, directory, grids, size, revision = (
        struct.unpack_from('<4sII10H', data))
    check(magic == b'TZ03' and revision == 3 and size == len(data))
    check(0 < count < 127 and count == len(manifest['zones']) and grids)
    check(0 < start < end <= 2147483647 and start == manifest['sources']['valid_from']
          and end == manifest['sources']['valid_until'])
    profiles, patterns, ids = [], [], bytearray()
    labels, descriptors = bytearray(), bytearray()
    for i, zone in enumerate(manifest['zones']):
        cal, label = struct.unpack_from('<BH', data, records+3*i)
        check(cal < calendars and zone['id'] == i+1 and cal == zone['calendar'])
        off, first, n = struct.unpack_from('<hHH', data, tables+6*cal)
        check(off == zone['initial_offset_min'] and -840 <= off <= 840 and off % 15 == 0)
        check(n == len(zone['transitions']) and (not n or off <= 780))
        ticks = []
        for j, (instant, value) in enumerate(zone['transitions']):
            minutes, quarters = struct.unpack_from('<3sb', data, events+4*(first+j))
            check(start < instant < end and (instant-start) % 1800 == 0)
            check(instant == start+60*int.from_bytes(minutes, 'little') and value == quarters*15)
            check(value == off+60*(1-j%2))
            ticks.append((instant-start)//1800)
        origin = ticks[0] if ticks else 0
        check(ticks == sorted(set(ticks)) and all((t-origin)%2 == 0 for t in ticks))
        delta = [(t-origin)//2 for t in ticks]
        if delta not in patterns:
            patterns.append(delta)
        check([o for o, _ in zone['labels']] == ([off, off+60] if n else [off]))
        check(data[names+label] == len(zone['labels']))
        for j, (offset, text) in enumerate(zone['labels']):
            check(0 < len(text) <= 4 and text.isprintable())
            check(struct.unpack_from('<h5s', data, names+label+1+j*7)
                  == (offset, text.encode('ascii').ljust(5, b'\0')))
        profile = (cal, zone['labels'])
        if profile not in profiles:
            profiles.append(profile)
            index = sum(map(len, patterns[:patterns.index(delta)]))
            descriptors.extend(struct.pack('<bHBBB', off//15, origin, index, len(labels)//5, n))
            for _, text in zone['labels']:
                labels.extend(text.encode('ascii').ljust(5, b'\0'))
        ids.append(profiles.index(profile))
    out = ids + descriptors
    pat = len(out)
    for group in patterns:
        for hours in group:
            out.extend(struct.pack('<H', hours))
    lab = len(out)
    out.extend(labels)
    geo = len(out)
    for base in struct.unpack_from(f'<{grids}H', data, directory):
        out.extend(grid(data, base, count))
    check(len(out) <= 16384)
    return bytes(out), (count, pat, lab, geo, start, end)


def generate(directory=DATA, write=False):
    manifest = json.loads((directory/'manifest.json').read_bytes())
    source = (directory/'time_zone_data.h').read_bytes()
    data = bytes.fromhex(''.join(re.findall(r'0x([0-9a-f]{2})', source.decode())))
    check(sha(source) == manifest['header_sha256'] and sha(data) == manifest['image_sha256'])
    packed, constants = pack(data, manifest)
    version = re.search(rb'#define R2_TZ_DB_VERSION "([^"]+)/3"', source)[1].decode() + '/4'
    header = ('/* Generated by tools/pack_time_zone.py from time_zone_data.h.\n'
              ' * Copyright (c) 2026 Jonathan Yantis. CC BY 4.0. See README.md. */\n'
              '#pragma once\n#include <stdint.h>\n'
              f'#define R2_TZ_DB_VERSION "{version}"\n'
              'enum { IDS=%d, PAT=%d, LAB=%d, GEO=%d, START=%d, END=%d };\n'
              'static const uint8_t r2_tz_data[]={\n') % constants
    header += ''.join(' '+','.join(map(str, packed[i:i+16]))+',\n' for i in range(0, len(packed), 16)) + '};\n'
    receipt = dict(format=version, canonical_sha256=sha(data), database_sha256=sha(packed),
                   image_bytes=len(packed), header_sha256=sha(header.encode()),
                   manifest_sha256=sha((directory/'manifest.json').read_bytes()))
    for filename, contents in [('time_zone_packed.h', header),
                               ('packed.json', json.dumps(receipt, indent=2, sort_keys=True)+'\n')]:
        path = directory/filename
        if write:
            path.write_bytes(contents.encode())
        elif not path.exists() or path.read_bytes() != contents.encode():
            raise ValueError(f'Stale {filename}. Run pack_time_zone.py --write')
    return receipt


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--write', action='store_true')
    print(generate(write=parser.parse_args().write))
