# HT1 minimap

The optional north-up map is centered on a fixed LoRa transmitter. The default
view spans 0.75 miles north to south and about 1.875 miles east to west. The TX
diamond turns from green to amber when LoRa reception expires, and the readout
switches from bars to time since the last packet. The cyan arrow marks a fresh
local fix inside the map and points along the card’s estimated magnetic
heading in 16 directions. The map stays north-up. Hold the card flat with
the top of the displayed text pointing ahead, or upright with the screen
facing you. Without a usable heading, the marker becomes
a dot. Nearby metal and magnets can distort the reading. Magnetic declination
is not applied. Range can still appear outside the map.

In portrait the upper chart shows the center 80 × 64 pixels at native scale.
The smaller overview underneath spans the entire map at half scale, with a
square for TX and a cyan mark for a current in-bounds fix. Both stay north-up.

## USB chart prototype for offline testing

The standard common image retains its existing application partition.
Only the development build below reserves two 4 KiB pages at 0xD5000 and
0xD6000. Inspection also requires at least 4 KiB of unused application flash
below 0xD5000. The chart pages overlap the previous application envelope. Never install
the prototype or erase these addresses on a deployed card. Migration and
rollback across layouts require separate review.

Use the [pinned dependencies](../t096/build.md#prerequisites-and-dependencies).
The fixtures simulate setup, flash and reboot, and compare the rendered pixels
with and without a chart in both orientations.

```sh
artifacts/deps/venv/bin/python -B firmware/ht1/tools/build.py --deps artifacts/deps \
  --common-image --development --usb-minimap --out artifacts/chart-test
CC=clang artifacts/deps/venv/bin/python -B firmware/common/provisioning/usb_fixture.py artifacts/deps
CC=clang python3 -B firmware/ht1/tests/usb_chart.py
```

The HT1 setup response advertises `chart_format=1`. Only that variant accepts
chart updates. In the [P4 fixture](../../firmware/common/provisioning/usb_fixture.py),
`chart_payload` validates the asset and encodes complete rows with optional
previous-row copies. M starts replacement, W stages up to 64 bytes per frame,
and K echoes M to commit. D is a separate explicit cleanup operation. A new
boot selects the chart only when the enrollment generation still matches.
Missing, stale or unverified charts show the unloaded view. HT1 peer names
stay in the enrollment pages.

Each bank contains the following little-endian fields.

| Offset | Field |
|---|---|
| 0 | Eight bytes `PTOBCH01` |
| 8 | u32 compressed length, at most 4,032 bytes |
| 12, 20, 28 | u64 chart generation, silicon ID and enrollment generation |
| 36, 40 | i32 latitude and longitude in degrees × 10⁷ |
| 44, 48, 52 | u32 half spans in degrees × 10⁷ and full height in thousandths of a mile |
| 56 | Compressed 160 × 64 pixels, then erased padding |
| 4088 | CRC32 of the preceding bytes |
| 4092 | Separate commit word programmed last |

Keep location-bearing assets private. The fictional preview fixture uses
the demo credit and the card renderer retains OpenStreetMap attribution.

## Ask an agent to make a private map

Give the agent a local path to the intended transmitter’s verified WGS84 fix and
to offline OpenStreetMap XML extracts covering the area around it. Keep those
files under `artifacts/local/ht1/`. A fix recorded by the authorized local `clock`
query uses `{"position":{"valid":true,"lat_e7":...,"lon_e7":...}}`. The generator
also accepts decimal coordinates through `--lat` and `--lon`.

> Create an HT1 minimap centered on the transmitter in my local fix file. Use
> my local OSM extracts and start with a 0.75-mile north-to-south span. Save the
> asset and the firmware-rendered preview under `artifacts/local/ht1/`. Check that
> the TX marker sits at the center and the roads and shoreline are readable.
> Return the local file paths. Keep my coordinates, extracts, preview images,
> and map-bearing firmware bundles out of Git and shared messages. For any
> shareable screenshot, use the fictional demo.

The online mode requests a padded bounding box centered on the transmitter from
OpenStreetMap. Use `--osm` for a local-only run and ask before using the online
mode for someone else’s site. A map asset and any firmware bundle built from it
contain the center coordinates, even when the screen shows no street names.

## Generate and check the asset

From the repository root, set `tx_fix` to the local fix JSON and `osm_extract`
to an OSM XML file. You can pass several extracts after `--osm` if their combined
bounds cover the viewport. Run the preview in a fresh output directory.

```sh
python3 -m venv artifacts/local/ht1/map-venv
artifacts/local/ht1/map-venv/bin/python -m pip install 'Pillow>=10' 'shapely>=2,<3'
artifacts/local/ht1/map-venv/bin/python firmware/ht1/tools/minimap.py \
  --fix-json "$tx_fix" --osm "$osm_extract" --height-mi 0.75 \
  --out artifacts/local/ht1/site-map.json
python3 -B firmware/ht1/tools/preview.py \
  --minimap artifacts/local/ht1/site-map.json --out artifacts/local/ht1/site-preview
```

Open `map-preview.png` for the sample position and `map-states.png` for the
out-of-bounds, stale-fix, and stale-radio states. To adjust coverage, use
`--height-mi` from 0.05 to 5. The map must stay clear of the antimeridian and
within 85° latitude at its center. To highlight specific roads, repeat
`--road-ref` with route references that intersect the map. By default the
renderer highlights tertiary roads and larger roads, with local streets at
spans up to one mile.

Add `--minimap artifacts/local/ht1/site-map.json` to the appropriate HT1 build
command. A build without an asset shows `MAP NOT LOADED`. [Build and preview](build.md)

Site map data © OpenStreetMap contributors under ODbL 1.0. The generated asset
records the source extract hashes. [OpenStreetMap attribution and license](https://www.openstreetmap.org/copyright)

## Reproduce the README screenshots

The bundled fictional raster is original PToB artwork. Its coordinates are a
synthetic projection origin, and the position, radio, and clock readings come
from the HT1 preview fixture. The renderer labels the example `DEMO`. The sample
is for previews and is rejected as a device build input. [Fictional map asset](../../firmware/ht1/tools/sample-minimap.json)

With Clang and FFmpeg available, use a fresh output directory to render the
frames. The remaining commands assemble the README PNGs from those frames.

```sh
preview=artifacts/ht1-showcase-preview
python3 -B firmware/ht1/tools/preview.py --sample-map --out "$preview"
ffmpeg -i "$preview/clock-gm.ppm" -vf 'scale=640:320:flags=neighbor' \
  -frames:v 1 -update 1 docs/ht1/images/grandmaster.png
ffmpeg -i "$preview/ble-panel-gm.ppm" -i "$preview/precision-active.ppm" \
  -filter_complex '[0:v]scale=320:160:flags=neighbor[a];[1:v]scale=320:160:flags=neighbor[b];[a][b]hstack' \
  -frames:v 1 -update 1 docs/ht1/images/diagnostics.png
ffmpeg -i "$preview/map-live.ppm" -vf 'scale=640:320:flags=neighbor' \
  -frames:v 1 -update 1 docs/ht1/images/minimap.png
ffmpeg -i "$preview/proximity-direct.ppm" -vf 'scale=640:320:flags=neighbor' \
  -frames:v 1 -update 1 docs/ht1/images/proximity.png
```

Copyright (c) 2026 Jonathan Yantis. The fictional map and interface screenshots
are ordinary repository documentation under [MIT](../../LICENSE).
