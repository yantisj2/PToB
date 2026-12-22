"""Validate the offline HT1 map asset and convert it to a flash-only array."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT

import base64
import binascii
from collections import Counter
import itertools
import json
import math
import struct
import zlib

WIDTH, HEIGHT = 160, 64
MATERIALS = ('LAND', 'WOOD', 'WOOD_EDGE', 'WATER', 'SHORE', 'BEACH', 'ROAD_EDGE', 'ROAD', 'LOCAL_ROAD')
DEFAULT_HEIGHT_MILLIMILES = 750
E7 = 10_000_000
MILE_METERS = 1609.344
EARTH_METERS = 6_371_008.8


def map_spans(lat_e7, lon_e7, height_millimiles):
    if type(height_millimiles) is not int or not 50 <= height_millimiles <= 5000:
        raise ValueError('Map height must be between 0.05 and 5 miles')
    if abs(lat_e7) > 85 * E7:
        raise ValueError('The HT1 projection requires a center within 85° of the equator')
    half_height_meters = MILE_METERS * height_millimiles / 2000
    lat_span = round(math.degrees(half_height_meters / EARTH_METERS) * E7)
    lon_span = round(lat_span * WIDTH / HEIGHT / math.cos(math.radians(lat_e7 / E7)))
    if abs(lon_e7) + lon_span >= 180 * E7:
        raise ValueError('The HT1 map extent must stay on one side of the antimeridian')
    return lat_span, lon_span


def encode(pixels):
    runs = bytearray()
    for row in range(HEIGHT):
        for material, group in itertools.groupby(pixels[row * WIDTH:(row + 1) * WIDTH]):
            length = sum(1 for _ in group)
            while length:
                span = min(16, length)
                runs.append((span - 1) * 16 + material)
                length -= span
    return base64.b64encode(runs).decode('ascii')


def pack_pairs(runs):
    """Use the unused four-bit palette entry 15 for frequent pairs of runs."""
    pairs = [pair for pair, _ in Counter(zip(runs, runs[1:])).most_common(16)]
    indices = {pair: index for index, pair in enumerate(pairs)}
    packed = bytearray()
    offset = 0
    while offset < len(runs):
        pair = tuple(runs[offset:offset + 2])
        if pair in indices:
            packed.append(indices[pair] * 16 + 15)
            offset += 2
        else:
            packed.append(runs[offset])
            offset += 1
    if len(packed) + 2 * len(pairs) >= len(runs):
        return runs, []
    return packed, [first | second << 8 for first, second in pairs]


def pack_rows(pixels):
    """Encode spans from the previous row, including small horizontal shifts."""
    packed = bytearray()
    references = ((0, 9, 48), (-1, 12, 16), (1, 13, 16), (-2, 14, 16), (2, 15, 16))
    for y in range(HEIGHT):
        start = y * WIDTH
        row = pixels[start:start + WIDTH]
        above = pixels[start - WIDTH:start] if y else None
        costs = [0] * (WIDTH + 1)
        moves = [(0, 1)] * WIDTH
        for x in range(WIDTH - 1, -1, -1):
            span = 1
            while span < 16 and x + span < WIDTH and row[x + span] == row[x]:
                span += 1
            choices = [(costs[x + n], -n, (n - 1) * 16 + row[x]) for n in range(1, span + 1)]
            if above is not None:
                for shift, tag, limit in references:
                    span = 0
                    while (span < limit and x + span < WIDTH and 0 <= x + shift + span < WIDTH
                           and row[x + span] == above[x + shift + span]):
                        span += 1
                    choices.extend((costs[x + n], -n, ((n - 1) % 16) * 16 + tag + (n - 1) // 16)
                                   for n in range(1, span + 1))
            cost, negative_span, token = min(choices)
            costs[x] = cost + 1
            moves[x] = token, -negative_span
        x = 0
        while x < WIDTH:
            token, span = moves[x]
            packed.append(token)
            x += span
    return packed


def _decode(asset_bytes, sample):
    source = 'PToB fictional preview' if sample else 'OpenStreetMap'
    asset = json.loads(asset_bytes)
    if not isinstance(asset, dict) or asset.get('schema') not in (1, 2) or asset.get('source') != source:
        raise ValueError(f'Expected a schema 1 or 2 {source} minimap asset')
    lat, lon = asset.get('center_e7', [None, None])
    if type(lat) is not int or type(lon) is not int:
        raise ValueError('Expected integer WGS84 coordinates in degrees × 10⁷')
    legacy = asset['schema'] == 1
    height_millimiles = 2000 if legacy else asset.get('height_millimiles')
    lat_span, lon_span = map_spans(lat, lon, height_millimiles)
    try:
        runs = base64.b64decode(asset['runs'], validate=True)
    except (KeyError, ValueError, TypeError, binascii.Error) as error:
        raise ValueError('Missing or invalid map pixels') from error
    x = rows = 0
    pixels = bytearray()
    bits = 3 if legacy else 4
    for run in runs:
        material = run & ((1 << bits) - 1)
        width = (run >> bits) + 1
        if material >= len(MATERIALS):
            raise ValueError('Unknown map palette entry')
        pixels.extend([material] * width)
        x += width
        if x == WIDTH:
            x = 0
            rows += 1
        elif x > WIDTH:
            raise ValueError('Map run crosses a row boundary')
    if x or rows != HEIGHT:
        raise ValueError('Map must contain exactly 160 × 64 pixels')
    return lat, lon, lat_span, lon_span, height_millimiles, legacy, runs, pixels


def chart_payload(asset_bytes, device, generation, enrollment, *, sample=False):
    """Build an HT1 chart body. Firmware programs the separate commit word."""
    lat, lon, dy, dx, height, _, _, pixels = _decode(asset_bytes, sample)
    runs = bytes(pack_rows(pixels))
    if len(runs) > 4032:
        raise ValueError('Compressed chart exceeds one HT1 bank')
    if not all(type(x) is int and 0 < x < 2**64 for x in (device, generation, enrollment)):
        raise ValueError('Invalid device or chart generation')
    body = struct.pack('<8sIQQQiiIII', b'PTOBCH01', len(runs), generation, device,
                       enrollment, lat, lon, dy, dx, height)
    body = (body + runs).ljust(4088, b'\xff')
    return body + struct.pack('<I', zlib.crc32(body))


def header(asset_bytes, *, sample=False):
    lat, lon, lat_span, lon_span, height_millimiles, legacy, runs, pixels = _decode(asset_bytes, sample)
    bits = 3 if legacy else 4
    parameters = dict(WIDTH=WIDTH, HEIGHT=HEIGHT, LAT_E7=lat, LON_E7=lon,
                      LAT_SPAN_E7=lat_span, LON_SPAN_E7=lon_span)
    if not legacy:
        parameters.update(HEIGHT_MILLIMILES=height_millimiles, RUN_BITS=bits)
        runs, pairs = pack_pairs(runs)
    else:
        pairs = []
    row_runs = pack_rows(pixels)
    if len(row_runs) < len(runs) + 2 * len(pairs):
        runs, pairs = row_runs, []
        parameters.update(ROW_COPY=1, RUN_BITS=4)
    elif pairs:
        parameters['PAIR_TAG'] = 15
    if sample:
        parameters['SAMPLE'] = 1
    credit = ('Fictional PToB preview map.' if sample else
              'Locally generated minimap. Map data © OpenStreetMap contributors, ODbL.')
    return (
        f'/* {credit} */\n'
        + ''.join(f'#define HT1_MAP_{key} ({value})\n' for key, value in parameters.items())
        + ('static const uint16_t ht1_map_pairs[] = {' + ','.join(map(str, pairs)) + '};\n' if pairs else '')
        + 'static const uint8_t ht1_map_runs[] = {\n'
        + ''.join(' ' + ','.join(map(str, runs[i:i+20])) + ',\n' for i in range(0, len(runs), 20))
        + '};\n'
    )
