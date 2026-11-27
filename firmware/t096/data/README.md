# T096 regional time zone image

Dataset copyright (c) 2026 Jonathan Yantis, **CC BY 4.0**.
This ordinary guide uses MIT. [Terms, public inputs and reproducible generation](../../../tools/time_zones/README.md).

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

The runtime reads little-endian bytes with checked offsets. No native struct
layout, heap, polygon engine, timezone interpreter or network request is needed.
Mutable selector state is separate from this image. The 32-byte header is:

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
unsupported, 255 is ambiguous and 1–254 selects a zone record. Lookup floors
signed coordinates and scans at most the selected grid's column count.
