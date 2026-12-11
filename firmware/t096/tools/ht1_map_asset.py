"""Validate the offline HT1 map asset and convert it to a flash-only array."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT

import base64
import binascii
import itertools
import json
import math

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


def header(asset_bytes, *, sample=False):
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
    bits = 3 if legacy else 4
    for run in runs:
        material = run & ((1 << bits) - 1)
        width = (run >> bits) + 1
        if material >= len(MATERIALS):
            raise ValueError('Unknown map palette entry')
        x += width
        if x == WIDTH:
            x = 0
            rows += 1
        elif x > WIDTH:
            raise ValueError('Map run crosses a row boundary')
    if x or rows != HEIGHT:
        raise ValueError('Map must contain exactly 160 × 64 pixels')
    parameters = dict(WIDTH=WIDTH, HEIGHT=HEIGHT, LAT_E7=lat, LON_E7=lon,
                      LAT_SPAN_E7=lat_span, LON_SPAN_E7=lon_span)
    if not legacy:
        parameters.update(HEIGHT_MILLIMILES=height_millimiles, RUN_BITS=bits)
    if sample:
        parameters['SAMPLE'] = 1
    credit = ('Fictional PToB preview map.' if sample else
              'Locally generated minimap. Map data © OpenStreetMap contributors, ODbL.')
    return (
        f'/* {credit} */\n'
        + ''.join(f'#define HT1_MAP_{key} ({value})\n' for key, value in parameters.items())
        + 'static const uint8_t ht1_map_runs[] = {\n'
        + ''.join(' ' + ','.join(map(str, runs[i:i+20])) + ',\n' for i in range(0, len(runs), 20))
        + '};\n'
    )
