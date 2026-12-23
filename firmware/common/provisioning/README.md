# Shared provisioning storage model

Copyright (c) 2026 Jonathan Yantis. MIT.

T096 and HT1 common images include [USB setup and persistent writes](../../../tools/ptobctl/README.md)
in a dedicated startup mode. N30, W12, HV4, SS3, CoreSE and T-Watch have experimental [ESP startup
and storage adapters](#esp-development-images). Development images require separate review before installation.

The [HT1 USB chart prototype](../../../docs/ht1/minimap.md#usb-chart-prototype-for-offline-testing)
uses a separate development layout. Its chart banks contain pixels and projection
metadata. HT1 name-map rows remain in enrollment. Standard builds do not reserve
the chart pages.

## Configure a clock

Copy [node.example.toml](node.example.toml) to an ignored local directory.
Only the name is required. Omit any option whose default suits the clock.

```toml
# Other clocks see this name.
name = "Roof clock"

# RC follows mesh time. Choose GM to offer a GNSS reference.
boot_mode = "RC"
```

| Option | Meaning | If omitted |
| --- | --- | --- |
| `name` | Advertised name, 1–24 UTF-8 bytes | Required |
| `boot_mode` | `"RC"` on all targets, `"GM"` on T096, HT1 and dual-role HV4 | `"RC"` |
| `battery_installed` | T096 only, `true` or `false` | Unknown |
| `screen_rotation` | N30 only, `"clockwise"` or `"counterclockwise"` | `"clockwise"` |

HT1 honors an existing saved menu role before the boot preference. T096
uses the preference on each boot. Switching modes requires fresh admission.
The board supplies Fixed500 receive correction. GM selection alone never
grants permission to transmit LoRa.

Check a file with Python 3.11 or newer. The command prints effective options
as JSON and accepts an optional [name map](../../../registry/README.md).
It runs offline and creates no enrollment or firmware.

```sh
python3.11 -B firmware/common/provisioning/node_config.py t096 \
  firmware/common/provisioning/node.example.toml --name-map registry/example.json
```

On T096 and HT1, the compact clock header shows up to five ASCII characters
of the configured name. It stops at `>` or a non-ASCII character and uses
the USB label if no prefix fits. The full advertised name stays intact.
The USB serial and console `unit` remain stable when the clock is renamed.

A name map gives local display aliases for peers. Authenticated names take
priority, then aliases, then short IDs. Keep group credentials private and separate.
Each clock reads its factory ID and discovers the local mesh. Leave identity,
mesh IDs, credentials, timing offsets and generations out of the TOML.
The host adapter `node_config.stage` accepts trusted inputs separately
and encodes uncommitted records in memory for offline tests.

## One image per Nordic board

Use the [pinned SDK](../../../docs/t096/build.md#prerequisites-and-dependencies)
and fresh ignored output directories. No registry, group, mode, device,
or calibration input is accepted by these builds. Use a clean source tree
for hardware candidates. Add `--development` for offline testing in a
modified tree. Development images are excluded from USB writes.

```sh
artifacts/deps/venv/bin/python firmware/t096/tools/build.py --common-image \
  --deps artifacts/deps --out artifacts/mesh-t096
artifacts/deps/venv/bin/python firmware/ht1/tools/build.py --common-image \
  --deps artifacts/deps --out artifacts/mesh-ht1
python3 -B tools/firmware_resources.py artifacts/mesh-t096 artifacts/mesh-ht1
```

Recheck both retained bundles with the SDK virtual environment and a host
Clang with AddressSanitizer and UndefinedBehaviorSanitizer. The test runs
the shared Fixed500 owner in both modes with a simulated radio, no designated
transmitter and each board’s default correction. It also checks the actual
linked images, protected ranges and enrollment-free headers. A console
fixture runs the setup owner with simulated flash, reset and USB calls.
It checks replacement, reboots, stale mappings, interruption and recovery.
These tests give no evidence of physical RF reception, flash behavior or timing.

```sh
CC=clang artifacts/deps/venv/bin/python -B firmware/common/provisioning/check_common.py \
  --deps artifacts/deps artifacts/mesh-t096 artifacts/mesh-ht1
```

The paired check enforces [Nordic budgets](nordic_budget.py) for the entire
image, linked RAM span, read-only data and selected UI, mesh and LoRa objects.
It checks stack walking, exception information, stack protection and the
speed-oriented Bluetooth controller setting. The object groups cover linked
code in the named files and exclude merged link-time optimization output.
Static RAM headroom does not measure peak stack use.

To stage the two application binaries for web flasher review, use a new
output directory under ignored local artifacts. This runs the paired
checks again and rejects dirty builds, alternate layouts and map overrides.

```sh
CC=clang artifacts/deps/venv/bin/python -B firmware/common/provisioning/package_nordic.py \
  --deps artifacts/deps --out artifacts/local/nordic-candidate \
  artifacts/mesh-t096 artifacts/mesh-ht1
```

The directory contains only `manifest.json`, `t096.bin` and `ht1.bin`.
Each binary starts at the manifest load address and ends after its stated
byte count. The exclusive application limit bounds the partition. Never
pad a write to this limit. Preserve bytes outside the application, including
the rest of the last erase page. The unsigned manifest has no approved
upgrade or downgrade paths. It cannot authorize a write. Hardware review
must bind the exact board, layout, recovery image and application hash.
Keep enrollment, name maps, diagnostics and any bootloader or transport
conversion separate from this package.

The common console uses one dictionary for USB templates and diagnostic
field names. It expands both directly into the bounded reply. Each compact
field descriptor uses four bytes. Check templates against the host C library
and field names against literal JSON at every truncation boundary with the
same sanitizer-capable compiler. The clock query shares one stack slot between
sequential snapshots. Native inspection caps the serializer frame at 512 bytes.

```sh
CC=clang artifacts/deps/venv/bin/python -B firmware/t096/tools/console_formats_tests.py
```

Both images include GM and RC, Fixed500 schedule 8 with RX at startup and
USB timing support. The node reads enrollment before starting services.
Without active enrollment, after a drained USB setup request or with the primary button held at startup,
setup runs before mesh, diagnostic flash or timing owners start. Use
`identify` followed by LF on CDC for status. Each mutation requires a fresh
USB commit and verified readback. Use `restart` to enter normal operation.
The five-character USB label uses the board prefix and the last two factory
ID digits. Identify the device by the full 16-digit suffix. Existing USB serial
pins may need updating after migration.
An active snapshot holds a compact index into immutable flash, with no heap
or RAM copy of the name map. Reboot before using a replacement snapshot.
The ordinary source integrity checks still apply. Neither successful
linking nor offline tests establish hardware operation or upgrade safety.

## Ownership

Each pair consists of two 4,096-byte pages. Only the storage owner may program
the inactive bank or erase its predecessor. All ranges are half-open.

| Target | Enrollment | Map | Preferences |
| --- | --- | --- | --- |
| T096 | 0xDF000–0xE1000 | 0xD5000–0xD7000 | Battery indicator in map record |
| HT1 | 0xDF000–0xE1000 | Within HT1 enrollment snapshot | Existing 0xE4000–0xE5000 append-only owner |
| HV4 base, N30, W12 | Relative 0–0x2000 | Relative 0x4000–0x6000 | Relative 0x2000–0x4000 |

The ESP offsets require a separately verified dedicated ptob_cfg partition.
The model does not establish that such a partition exists. Do not substitute
NVS, OTA slots, diagnostics, an application tail or unassigned space. The
Nordic fit overlays preserve the passive ledger, diagnostic and recovery areas.
Keep HT1 menu settings, calibration and fault handling with their existing
owners. All HT1 updates must follow the host update_firmware sequence in
[the HT1 guide](../../../docs/ht1/build.md), including verified journal
archival, exact-device cleanup when occupied, and empty checks before and
after installation. This library has no diagnostic cleanup interface.

## Web flasher

[Stage selected GitHub release assets](../../../docs/web-flasher-releases.md)
or [replay T096 setup in simulation](web_p4.md). Both workflows run offline.

## ESP public review

Use the pinned [ESP-IDF environment](../../../docs/w12/build.md) in a clean
checkout. Choose one of `w12`, `n30` or `hv4` and a fresh output directory.

```sh
board=hv4
python -B firmware/common/provisioning/esp/build.py "$board" --standard-ble \
  --public-review --out "artifacts/local/review-$board"
```

This produces a BLE100 RC application with P4 setup and P1 runtime storage.
It accepts no registry, credential or predecessor inputs. The receipt status
is `PUBLIC_REVIEW_ONLY`. Check the manifest's build ID against the P4
`source`, and check the full 4096-byte partition sector digest separately
from the 3072-byte table digest. Only the application is a candidate release
asset. Keep compiler outputs, logs, table, bootloader and local receipts out
of distribution. Review builds authorize no installation or upgrade.

For the N30 or W12 dual-radio RC profiles, omit `--standard-ble` and
provide `--radiolib /path/to/RadioLib` for W12 only. These include RC9 and
experimental estimated relay. For HV4 V4.3 GM/RC replace `--standard-ble`
with [`--hv4-gm-v43`](../../../docs/hv4/build.md#dual-role-p1-image).

The three additional RC receivers use the same public-review restrictions.
CoreSE needs full Git history for its pinned receiver overlay and the two
[locked display libraries](../../corese/dependencies.lock.json).

```sh
builder=firmware/common/provisioning/esp/build.py
python -B "$builder" ss3 --public-review --out artifacts/local/review-ss3
python -B "$builder" corese --corese-deps artifacts/corese-deps --public-review --out artifacts/local/review-corese
python -B "$builder" twatch --public-review --out artifacts/local/review-twatch
```

SS3 (target 6), CoreSE (7) and T-Watch (8) reserve the last six sectors of the original factory or app0 slot for configuration.
The [SS3](esp/ss3.csv), [CoreSE](esp/corese.csv) and [T-Watch](esp/twatch.csv)
layouts keep the application start, filesystems and any OTA data in place.
The public application limit is 2 MiB. They accept an RC name, group enrollment and a separate name map.
Only N30 accepts display rotation. Common T-Watch keeps dynamic LoRa reception
with per-device fine capture and calibrated dual-clock delivery disabled.
Ordinary updates never write partition tables. A one-time migration requires separate authorization, verified recovery, an exact original layout and six erased sectors.
Check the exact reviewed application identity and partition sector before
considering any update. A matching version string alone is insufficient.

The [HV4 S3R2](../../../docs/hv4/build.md) profile requires 16 MiB flash,
its native OLED and power routing, and GPIO16 free for fine capture. It
disables battery measurement, GNSS, SX1262 and the primary fault journal.
There is no GM or HOT role. Keep primary builds separate. The OTA layout preserves the
[diagnostic partition](../../../docs/hv4/diagnostics.md) but this RC image
does not append to it. Verify the actual flash geometry and active slot
before maintenance. A build-time table cannot identify installed partitions.

## ESP development images

Build a Standard BLE100 receiver in the pinned [N30](../../../docs/n30/build.md)
or [W12](../../../docs/w12/build.md) ESP-IDF environment. Use a fresh output
directory and a nonempty [registry](../../../registry/README.md). For an
offline example, use synthetic entries.

```sh
python -B firmware/common/provisioning/esp/build.py n30 --standard-ble \
  --name-map registry/example.json --out artifacts/local/common-n30
python -B firmware/common/provisioning/esp/build.py w12 --standard-ble \
  --name-map registry/example.json --out artifacts/local/common-w12
```

These commands produce development images with no upgrade path. Standard BLE
excludes estimated relay TX, RC9 and LoRa. Omit RadioLib. Enrollment, name,
map and N30 rotation come from P1. The saved registry snapshot supports
offline comparison and does not provision the device.

For an [existing P1 installation](../../../docs/firmware-setup.md#w12-and-n30-on-existing-p1-storage),
use the actual registry and `--p1-upgrade-from` with the installed catalog
on a clean commit. Verify the sole supported predecessor, board, table,
application readback, recovery and all six configuration sectors. Reject
mismatched aliases or settings. A commissioning candidate still requires
exact-device review.

Without `--standard-ble`, the experimental relay build requires
`--radiolib "$RADIOLIB"` on W12 (7.8.1). N30 applies a provisional
11,697 ns estimated TX adjustment unless an explicit legacy total replaces
it. Neither profile establishes calibrated accuracy.

For builds with those diagnostics, read `N30_DUAL_CONTRACT` on N30 or the
`lora diag` status row on W12. On images with cumulative counters,
`gate_us` is the time of the last main-loop observation and `gate_down`
counts microseconds spent unqualified. For two observations in the same
boot and verified path, calculate `1 - Δgate_down / Δgate_us` over a
positive interval. Check `gate_losses`, `gate_open` and the boot-wide
maximum observation interval `gate_gap`. Discard windows with a clock
reversal or uncertain lineage. Totals survive event-ring overwrite but
cannot recover individual outage times or verify physical PPS accuracy.

**Only use the matching partition table.** All three boards enforce a 1 MiB
image limit at 0x10000. The configuration store occupies six 4 KiB sectors.

| Target | Selected application | Store start | Layout requirement |
|---|---|---|---|
| [N30](esp/n30.csv) | app0 | 0x33A000 | Requires app0 shortened by 24 KiB. Preserve both OTA starts, app1, OTA selection, SPIFFS and coredump. |
| [HV4 RC](esp/hv4.csv) | app0 | 0x400000 | Append the store after coredump. Preserve NVS, OTA selection, both slot boundaries, app1, SPIFFS and the entire journal. |
| [W12](esp/partitions.csv) | factory | 0x400000 | Preserve the single application, NVS and PHY data. |

The adapter checks the full partition set and factory MAC. A missing
partition stops startup. An app-only update cannot install the table.
The [offline layout check](../../../tools/ptobctl/esp_migration.py) accepts
exact original sectors and erased configuration space only. Migration
requires separate authorization, verified recovery, exact active slot and
readback of all affected sectors. Preserve the original table for recovery.

Future ESP32 targets must account for SD-card image swapping during layout
design. Require an app-only payload, explicit compatible slot and size,
retained configuration and a tested return to the previous image. Verify
the loader's partition and erase behavior before declaring compatibility.
Neither a merged full-flash image nor an arbitrary third-party partition
table is supported. These builds have no SD loader or slot-switch control.

For common applications whose verified manifest has `setup_entry` equal
to `enter_setup`, request `v12 status <nonce>` and verify the complete V3
response, including the source commit, build ID, device, session and faults.
Use `v12 do <ticket> <nonce> <factory> <session> prepare_update`. Require
the original two-second drain to reach `update_stage=2` and
`application_drained=1`. Poll with fresh status requests as needed. Use
the latest ticket, a new nonce and the same device and boot with action
`enter_setup`. Expect `action=ENTER_SETUP accepted=1 reason=P4_REBOOT`.
The one-shot software reboot requires the matching V3 frame and drained
transmit driver within 1.5 seconds. It leaves ROM boot, installation and
partition selection untouched. Reconnect and send `identify` followed by LF.
Verify the P4 source equals the reviewed build ID before transferring any
records. On refusal, timeout or ambiguous reset, stop and inspect. This
sequence has offline coverage only.

Before starting radio services, an enrolled image listens for
`identify` followed by LF for two seconds. An unenrolled image enters
setup directly. The console is UART0 on N30 and USB Serial/JTAG on the other five ESP boards.
Setup restarts after three minutes. The experimental P4 client supports
enrollment, replacement of the name map, N30 preferences, revocation,
abort and reboot. Each staged write has a 60-second deadline. Check
generation and state after reboot before treating a change as durable.
Stop for inspection on an uncertain result or a cleanup-required state.

The firmware binds a request to the device, setup boot and sequence.
The serial owner cannot reliably detect a cable change. Re-identification
cancels a staged transaction. Treat access to the port as privileged.
Host fixtures exercise the protocol and simulated flash. Physical serial
transport, power interruption, recovery and browser installation still
require hardware validation. No ESP target is enabled in the live CLI.

## Encoding and boot

[codec.py](codec.py) constructs staging bytes. [store.c](store.c) consumes
little-endian records directly from stable read-only mappings. The factory ID
must come from the target identity adapter. Never select a destination by name.
T096, HT1 and the [dual-role HV4](../../../docs/hv4/build.md#dual-role-p1-image) accept GM or RC intent. Other ESP profiles require RC.
DC is separate. No record authorizes timing, persists admission or pins mesh
selection. Require fresh authenticated admission in each new context.

* Enrollment follows [P1](../../../docs/t096/provisioning-design.md) on
  T096 and ESP. The final word at byte 4092 is programmed to zero last.
* Display magic is PTOBDSP1. Bytes 8–27 follow the P1 version, length
  (4092), generation and device fields. Bytes 28–35 bind the enrollment
  generation. Bytes 36–38 are target, kind and count. Bytes 39–123 are zero.
  CRC32 at 124 covers bytes 0–123 and 128–4091. Byte 128 is N30 rotation
  (0 clockwise, 1 counterclockwise). Byte 129 is T096 battery indication
  (0 unknown, 1 absent, 2 present). Inapplicable fields and remaining bytes
  through 379 are zero. A preference-only record has zero names. Enrollment
  replacement invalidates older display generations. Reapply the map after
  rotation. Removing a name never revokes a member.
* Rows at byte 380 contain sorted nonzero 64-bit IDs and 24 seven-bit
  ASCII characters packed least-significant bits first, zero padded.
  Unused rows are erased. A maximum of 128 rows occupies 3712 bytes.
  Schema-1 UUIDs and target metadata remain on the host.
* HT1 has no space for the two extra T096 map pages under its existing
  application envelope. Its experimental PTOBHT01 snapshot uses the P1
  fields with length 4092, count at 100, zero at 101–123 and erased
  128–379. CRC and rows follow the display format. Tombstones have no
  rows. A map change here rewrites the enrollment bank. Resubmit the full snapshot from the trusted host.
  The device never returns a key. Existing HT1 menu preferences remain
  independent of this snapshot.

PS_ACTIVE is a storage result only. PS_EMPTY includes committed tombstones.
PS_STALE means a display record no longer matches enrollment. PS_CLEANUP
requires a separately confirmed recovery action. PS_QUARANTINE blocks
mutation and use. An invalid display pair does not invalidate enrollment.
Use factory ID fallback when display lookup fails. ps_lookup checks both
banks on each call. Keep it outside timing-critical paths.

The caller must enforce exclusive ownership, verified layout, device and boot
binding, explicit USB confirmation, bounded maintenance and drained radio/USB
owners. Call ps_replace only with an immutable validated source and coherent
readback mappings. Callbacks must return within their deadline and never log
data. The 128-byte scratch buffer is cleared on exit. Even on failure,
reconcile fresh state before leaving maintenance. ps_reconcile is explicit
and never retries an erase. Torn or ambiguous committed pages quarantine the
store. CRC detects accidental corruption. Physical access to plaintext flash
can expose secrets.

## Offline checks

Run from the repository root with a C11 compiler and Python 3. The suite uses
synthetic pages and compares the T096 implementation with the P1 fault model.

```sh
python3 -B firmware/common/provisioning/test_store.py
python3.11 -B firmware/common/provisioning/test_node_config.py
python3.11 -B firmware/common/provisioning/test_common_inputs.py
python3 -B -m unittest discover -s firmware/t096/provisioning -p 'test_*.py'
python3 -B tools/test_firmware_resources.py
python3 -B tools/test_firmware_artifacts.py
```

For native sizing, use the locked SDK and a fresh ignored output directory.
Add --provisioning-fit to the [T096 development build](../../../docs/t096/build.md)
with --development and synthetic inputs. Test both standard and passive RC.
Use --provisioning-fit on [both HT1 profiles](../../../docs/ht1/build.md)
without device-bound arguments. Run tools/firmware_resources.py on the
resulting directories. The option retains the entire portable core at link
time, verifies its symbols, and constrains the application envelope. No storage
API is called at boot. The result cannot establish hardware acceptance,
runtime stack safety, a working upload protocol or safe upgrade compatibility.

To run the initial Nordic matrix with isolated synthetic inputs and the same
native retention lifecycle, supply a fresh ignored output location and the
[T096 pinned dependency directory](../../t096/README.md). The command runs
standard T096 RC, passive T096 RC, HT1 RC and HT1 GM in that order.

```sh
python3 -B firmware/common/provisioning/check_fit.py --deps artifacts/deps --out artifacts/provisioning-fit-01
```

Use --check followed by four retained bundle directories in that same order
to verify resources and the shared source snapshots without rebuilding.

### Nordic LoRa boot preference

Enrollment byte 43 is covered by the record checksum. Zero preserves the
board default. Values 1, 2 and 3 request RX, GM-only TX and off respectively.
Only active T096 and HT1 enrollments accept a nonzero value. Older readers
reject these records. Upgrade the application before provisioning a radio
preference. ESP32, revocation and map-only formats are unchanged.
