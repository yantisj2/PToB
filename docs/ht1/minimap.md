# HT1 minimap

The optional north-up map is centered on a fixed LoRa transmitter. The default
view spans 0.75 miles north to south and about 1.875 miles east to west. The TX
diamond turns from green to amber when LoRa reception expires, and the readout
switches from bars to time since the last packet. The cyan arrow marks a fresh
local fix inside the map and points along the card’s estimated magnetic
heading in 16 directions. The map stays north-up. Hold the card flat with
the top of the displayed text pointing ahead, or upright with the screen
facing you. Near portrait or without a usable heading, the marker becomes
a dot. Nearby metal and magnets can distort the reading. Magnetic declination
is not applied. Range can still appear outside the map.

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
