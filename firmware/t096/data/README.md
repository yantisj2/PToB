# T096 and HT1 regional time zones

Dataset copyright (c) 2026 Jonathan Yantis, **CC BY 4.0**.
This ordinary guide uses MIT. [Terms, public inputs and reproducible generation](../../../tools/time_zones/README.md).

## Firmware format TZ04

The two Nordic boards use the same 3,240-byte `time_zone_packed.h` in flash.
The original TZ03 dataset stays available for reproducible generation and
comparison. The UTC window, public IDs, labels and geographic coverage are
unchanged. An expired window still yields unknown time-zone information.

The [packer](../tools/pack_time_zone.py) verifies the original manifest, decodes
the pinned records and rejects calendars that cannot be represented exactly.
Every native time-zone build checks the generated header and `packed.json`
against those inputs. Native inspection verifies the linked table hash.
After regenerating TZ03, update and test the derivative from the repository root.

```sh
python3 -B firmware/t096/tools/pack_time_zone.py --write
python3 -B firmware/t096/tools/pack_time_zone.py
CC=clang python3 -B firmware/t096/tools/packed_time_zone_tests.py
CC=clang python3 -B firmware/t096/tools/auto_time_zone_tests.py --out artifacts/tz-oracle
```

The generated constants define section boundaries and the UTC validity window.
A byte per ID selects one of 26 calendar and label combinations. Six-byte
descriptors store the signed initial offset in quarter hours, the first event
in half hours from the start (little-endian u16), a pattern index, a label
index and an event count. Each event alternates between initial offset plus
60 minutes and the initial offset. Patterns store u16 hour deltas from the
first event. Labels occupy five NUL-padded bytes each.

Each grid starts with a little-endian u16 byte length, the first seven TZ03
grid header bytes and a u16 offset per 16-row block. Each block starts from
unsupported cells. A row contains a patch count followed by start column,
zone ID and an optional width. Bit 7 signals an explicit width, otherwise
the patch covers one column. ID 127 means ambiguous. Lookup only follows the
requested column, so it needs no decompression buffer.

## Canonical input TZ03

`time_zone_data.h` contains **5,242 bytes** of read-only packed data with 119
public zone records, 23 shared offset calendars, 147 offset transitions,
display labels and four geographic grids. Its SHA-256 as packed bytes is
`b2c09cd7859ba259ff440081211830082d53f5813bb46729e0074e9dc590f478`.
The selected window is `2026-01-01T00:00:00Z <= UTC < 2032-01-01T00:00:00Z`.
Expiry produces unknown; firmware does not extrapolate seasonal rules.

`manifest.json` binds archive pins, generator/mapping/dependency hashes, section
offsets, IANA names, exact calendars and classification populations. `coverage.json` retains
all 118 IANA principal-location results, including 62 ambiguous cases. Public
zone names sharing a calendar retain distinct IDs. Manual-zone mode supports
every record; geographic lookup resolves only explicitly mapped cells.

The canonical 32-byte header uses little-endian fields.

| Byte | Encoding | Field |
| --- | --- | --- |
| 0 | 4 ASCII bytes | `TZ03` |
| 4, 8 | u32 each | Inclusive start and exclusive end, POSIX seconds |
| 12, 14 | u16 each | Zone and calendar counts |
| 16, 18, 20, 22 | u16 each | Zone, calendar, transition and label section offsets |
| 24, 26 | u16 each | Grid directory offset and grid count |
| 28, 30 | u16 each | Total bytes and format revision 3 |

A three-byte zone record is indexed by public ID minus one. It holds the u8
calendar index and a u16 offset from the label section to the label list.
Each label list starts with a u8 count, then a signed i16 offset in minutes
and a five-byte NUL-padded label per entry. Identical lists share storage.
A six-byte calendar header holds signed initial minutes, first transition index
and count. Each four-byte transition holds u24 minutes from the validity start
and a signed i8 offset in 15-minute units. The generator verifies that every
transition is exactly representable. Transitions are strictly ordered and lie
inside the window.

The grid directory stores absolute u16 grid offsets. Each grid has signed i16
latitude/longitude starts in degrees, u8 row and column counts, u8 cells per
degree and a zero byte. Its `rows+1` u16 offsets are relative to the grid start.
Each row contains `(exclusive_end_column, zone_id)` byte pairs and a final
zone ID whose run ends at the grid width. ID 0 is
unsupported, 255 is ambiguous and 1–254 selects a zone record. Grid coordinates use mathematical floor for signed values.
