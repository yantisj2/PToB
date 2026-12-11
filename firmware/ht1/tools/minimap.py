#!/usr/bin/env python3
"""Turn an offline OpenStreetMap extract into a fixed HT1 LoRa minimap."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT

import argparse
from dataclasses import dataclass
from hashlib import sha256
import json
import math
from pathlib import Path
import sys
from urllib.parse import urlencode
from urllib.request import Request, urlopen
import xml.etree.ElementTree as ET

from PIL import Image, ImageDraw
from shapely import make_valid
from shapely.geometry import LineString, Point, Polygon, box
from shapely.ops import polygonize, unary_union

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / 't096/tools'))
from ht1_map_asset import DEFAULT_HEIGHT_MILLIMILES, E7, HEIGHT, MATERIALS, WIDTH, encode, header, map_spans

OSM_API = 'https://api.openstreetmap.org/api/0.6/map'
OSM_COPYRIGHT = 'https://www.openstreetmap.org/copyright'
FRAME = box(0, 0, WIDTH, HEIGHT)
MAJOR = {'motorway', 'trunk', 'primary', 'secondary', 'tertiary'}
LOCAL = {'tertiary', 'unclassified', 'residential', 'living_street'}
SCALE = 4


@dataclass(frozen=True)
class Projection:
    lat: int
    lon: int
    lat_span: int
    lon_span: int

    @property
    def bounds(self):
        return ((self.lon - self.lon_span) / E7, (self.lat - self.lat_span) / E7,
                (self.lon + self.lon_span) / E7, (self.lat + self.lat_span) / E7)

    def pixel(self, lon, lat):
        return ((1 + (lon * E7 - self.lon) / self.lon_span) * WIDTH / 2,
                (1 + (lat * E7 - self.lat) / self.lat_span) * HEIGHT / 2)


def fetch_extracts(directory, bounds):
    """Download small, reusable slices of the public area around the viewport."""
    west, south, east, north = bounds
    west, east = max(-180, west - 0.002), min(180, east + 0.002)
    south, north = south - 0.002, north + 0.002
    # The map API caps each response at 50,000 nodes. Smaller bounding
    # boxes also avoid downloading whole neighboring towns for a small map.
    columns, rows = math.ceil((east - west) / 0.022), math.ceil((north - south) / 0.022)
    directory.mkdir(parents=True, exist_ok=True)
    for row in range(rows):
        for col in range(columns):
            filename = directory / f'{columns}x{rows}-{row}-{col}.osm'
            dx, dy = (east - west) / columns, (north - south) / rows
            region = (west + dx * col, south + dy * row,
                      west + dx * (col + 1), south + dy * (row + 1))
            request = Request(OSM_API + '?' + urlencode({'bbox': ','.join(map(str, region))}),
                              headers={'User-Agent': 'PToB-HT1-Minimap/1.0'})
            with urlopen(request, timeout=60) as response:
                data = response.read()
            parse_extract(data)
            filename.write_bytes(data)
            yield filename


def parse_extract(data):
    root = ET.fromstring(data)
    if root.tag != 'osm' or root.find('bounds') is None:
        raise ValueError('Each OSM XML extract must include its geographic bounds')
    return root


def tags(element):
    return {tag.attrib['k']: tag.attrib['v'] for tag in element.findall('tag')}


def material(attrs):
    natural = attrs.get('natural')
    if natural == 'wood' or attrs.get('landuse') == 'forest':
        return 'WOOD'
    if natural == 'water' or attrs.get('waterway') == 'riverbank':
        return 'WATER'
    if natural == 'beach':
        return 'BEACH'
    return None


def polygons(geometry):
    if geometry.geom_type == 'Polygon':
        yield geometry
    elif hasattr(geometry, 'geoms'):
        for part in geometry.geoms:
            yield from polygons(part)


def lines(geometry):
    if geometry.geom_type == 'LineString' and not geometry.is_empty:
        yield geometry
    elif hasattr(geometry, 'geoms'):
        for part in geometry.geoms:
            yield from lines(part)


def load_geometry(paths, projection, refs, local_detail):
    nodes, ways, relations = {}, {}, {}
    bounds, provenance = [], []
    for path in paths:
        data = path.read_bytes()
        root = parse_extract(data)
        region = root.find('bounds').attrib
        bounds.append(box(*(float(region[key]) for key in ('minlon', 'minlat', 'maxlon', 'maxlat'))))
        provenance.append(dict(file=path.name, sha256=sha256(data).hexdigest()))
        nodes.update((n.attrib['id'], (float(n.attrib['lon']), float(n.attrib['lat']))) for n in root.findall('node'))
        ways.update((w.attrib['id'], w) for w in root.findall('way'))
        relations.update((r.attrib['id'], r) for r in root.findall('relation'))
    if not unary_union(bounds).buffer(1e-7).covers(box(*projection.bounds)):
        raise ValueError('The XML extracts must cover the full extent of the fixed map')
    groups = {key: [] for key in ('WOOD', 'WATER', 'BEACH', 'COAST', 'ROAD', 'LOCAL_ROAD')}
    relation_members = set()
    coords = {}

    def path_points(way_id):
        if way_id not in coords:
            points = []
            if way_id in ways:
                identities = [nd.attrib['ref'] for nd in ways[way_id].findall('nd')]
                if all(node in nodes for node in identities):
                    points = [projection.pixel(*nodes[node]) for node in identities]
            coords[way_id] = points
        return coords[way_id]

    for relation in relations.values():
        attrs = tags(relation)
        kind = material(attrs)
        if not kind or attrs.get('type') != 'multipolygon':
            continue
        rings = {'outer': [], 'inner': []}
        members = []
        for member in relation.findall('member'):
            role = member.attrib['role'] or 'outer'
            if member.attrib['type'] == 'way' and role in rings:
                identity = member.attrib['ref']
                points = path_points(identity)
                if len(points) >= 2:
                    rings[role].append(LineString(points))
                    members.append((kind, identity))
        islands = unary_union(list(polygonize(rings['outer'])))
        if not islands.is_empty:
            holes = unary_union(list(polygonize(rings['inner'])))
            groups[kind].append(islands.difference(holes))
            relation_members.update(members)

    found_refs = set()
    for identity, way in ways.items():
        attrs = tags(way)
        kind = material(attrs)
        road_refs = {ref.strip() for ref in attrs.get('ref', '').split(';')}
        selected = (attrs.get('highway') in MAJOR if not refs
                    else 'highway' in attrs and bool(road_refs & refs))
        local = local_detail and not selected and attrs.get('highway') in LOCAL
        if not (kind or selected or local or attrs.get('natural') == 'coastline'):
            continue
        points = path_points(identity)
        if (selected or local) and len(points) >= 2:
            road = LineString(points).intersection(FRAME)
            if road.length:
                groups['ROAD' if selected else 'LOCAL_ROAD'].append(road)
                if selected:
                    found_refs.update(road_refs & refs)
        if attrs.get('natural') == 'coastline' and len(points) >= 2:
            groups['COAST'].append(LineString(points))
        if kind and (kind, identity) not in relation_members and len(points) >= 4 and points[0] == points[-1]:
            groups[kind].extend(polygons(make_valid(Polygon(points))))
    if refs - found_refs:
        raise ValueError('Road references absent from the map extent: ' + ', '.join(sorted(refs - found_refs)))
    return groups, provenance


def coastal_water(coast):
    clipped = unary_union([path.intersection(FRAME) for path in coast])
    if not clipped.length:
        return clipped
    faces = list(polygonize(unary_union([FRAME.boundary, clipped])))
    # OSM coastline is directed with land to its left. Probe each side of
    # real segments after clipping, including closed islands and peninsulas.
    sea = set()
    for path in coast:
        for start, end in zip(path.coords, list(path.coords)[1:]):
            dx, dy = end[0] - start[0], end[1] - start[1]
            length = math.hypot(dx, dy)
            if not length:
                continue
            for part in lines(LineString([start, end]).intersection(FRAME)):
                point = part.interpolate(0.5, normalized=True)
                ex, ey = dy / length * 0.01, -dx / length * 0.01
                water = Point(point.x + ex, point.y + ey)
                land = Point(point.x - ex, point.y - ey)
                for i, face in enumerate(faces):
                    if face.covers(water) and not face.covers(land):
                        sea.add(i)
    if not sea and len(faces) == 1 and clipped.difference(FRAME.boundary).length > 1:
        raise ValueError('The coastline does not close across the map. Use adjoining OSM extracts.')
    return unary_union([faces[i] for i in sorted(sea)])


def draw_map(groups):
    """Pixel-first coastal styling. Color swatches live in ui_framebuffer.h."""
    size = (WIDTH * SCALE, HEIGHT * SCALE)
    image = Image.new('L', size, MATERIALS.index('LAND'))

    def points(coords):
        return [(round(x * SCALE), round((HEIGHT - y) * SCALE)) for x, y in coords]

    def region(geometry, kind):
        mask = Image.new('1', size)
        fill = ImageDraw.Draw(mask)
        for area in polygons(geometry.intersection(FRAME)):
            fill.polygon(points(area.exterior.coords), fill=1)
            for hole in area.interiors:
                fill.polygon(points(hole.coords), fill=0)
        image.paste(MATERIALS.index(kind), (0, 0), mask)

    def strokes(geometry, kind, width):
        brush = ImageDraw.Draw(image)
        for path in lines(geometry.intersection(FRAME)):
            brush.line(points(path.coords), fill=MATERIALS.index(kind), width=width, joint='curve')

    woodland = unary_union(groups['WOOD'])
    beach = unary_union(groups['BEACH'])
    water = unary_union([coastal_water(groups['COAST']), *groups['WATER']])
    region(woodland, 'WOOD')
    if not woodland.is_empty:
        strokes(woodland.boundary, 'WOOD_EDGE', 3)
    region(water, 'WATER')
    if not water.is_empty:
        strokes(water.boundary.difference(FRAME.boundary), 'SHORE', 4)
    # The narrow OSM beach polygons still register at 160 pixels across.
    region(beach.buffer(0.35) if not beach.is_empty else beach, 'BEACH')
    for road in groups['LOCAL_ROAD']:
        strokes(road, 'LOCAL_ROAD', 4)
    for road in groups['ROAD']:
        strokes(road, 'ROAD_EDGE', 12)
    for road in groups['ROAD']:
        strokes(road, 'ROAD', 6)
    return image.resize((WIDTH, HEIGHT), Image.Resampling.NEAREST).tobytes()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--lat', type=float, help='TX latitude in decimal degrees')
    parser.add_argument('--lon', type=float, help='TX longitude in decimal degrees')
    parser.add_argument('--fix-json', type=Path, help='JSON containing a valid local clock position')
    parser.add_argument('--osm', type=Path, nargs='+', help='Local OSM XML extracts. Defaults to fetching the area.')
    parser.add_argument('--road-ref', action='append', default=[], help='Highlight this OSM road ref. Can repeat.')
    parser.add_argument('--height-mi', type=float, default=DEFAULT_HEIGHT_MILLIMILES / 1000,
                        help='Full north-to-south span in miles (default: %(default)s)')
    parser.add_argument('--out', required=True, type=Path, help='Output JSON map asset')
    args = parser.parse_args()
    try:
        if args.fix_json:
            if args.lat is not None or args.lon is not None:
                raise ValueError('Select either a recorded fix or decimal coordinates')
            fix = json.loads(args.fix_json.read_text())['position']
            lat, lon = fix['lat_e7'], fix['lon_e7']
            if fix['valid'] is not True or type(lat) is not int or type(lon) is not int:
                raise ValueError('The recorded position must contain a valid GNSS fix')
        else:
            if args.lat is None or args.lon is None or not all(map(math.isfinite, (args.lat, args.lon))):
                raise ValueError('Provide both finite coordinates, or a recorded fix')
            lat, lon = round(args.lat * E7), round(args.lon * E7)
        if not math.isfinite(args.height_mi):
            raise ValueError('Map height must be finite')
        height_millimiles = round(args.height_mi * 1000)
        projection = Projection(lat, lon, *map_spans(lat, lon, height_millimiles))
        output = args.out.resolve()
        paths = args.osm or list(fetch_extracts(output.with_suffix('.osm-data'), projection.bounds))
        groups, sources = load_geometry(paths, projection, set(args.road_ref), height_millimiles <= 1000)
        asset = dict(schema=2, source='OpenStreetMap', license='ODbL 1.0', attribution=OSM_COPYRIGHT,
                     center_e7=[lat, lon], height_millimiles=height_millimiles, roads=args.road_ref, extracts=sources,
                     runs=encode(draw_map(groups)))
        rendered = json.dumps(asset, indent=2) + '\n'
        header(rendered)
        output.parent.mkdir(parents=True, exist_ok=True)
        output.write_text(rendered)
        print(f'Wrote {output}')
    except (OSError, ValueError, KeyError, TypeError, ET.ParseError) as error:
        parser.error(str(error))


if __name__ == '__main__':
    main()
