# Particle M-HAT B504e receiver

Copyright (c) 2026 Jonathan Yantis. Original adapters use MIT.

The Particle B504e receives authenticated BLE time and sends one pulse per
second (PPS) to a [Raspberry Pi 5](../../gateways/pi5/README.md). The Pi uses
the pulse for phase and NTP for the second number. This experimental receiver
uses the **nRF52840** on the M-HAT, platform **b5som**.

[Set up the Pi](../../docs/pi5/setup.md) · [Connect the HAT](../../docs/pi5/mhat-access.md) ·
[Timing and diagnostics](../../docs/pi5/mhat-timing.md)

The optional [switchable bridge](../../docs/pi5/reverse.md) starts passive.
During GM preparation, isolate GPIO16 from chrony because it carries test
markers. Serving time requires the operator-key build and a fresh USB grant
for the current boot and source.

The firmware replaces Particle's system region with a Zephyr application. It
does not run Particle Device OS or use its BLE API. The existing Particle MBR,
SoftDevice bytes, user partition, bootloader, external flash and factory data
must be preserved. Stock Device OS is the recovery image, not the timing engine.

## PPS wiring and validity

| Signal | nRF52840 and M-HAT | Pi 5 |
| --- | --- | --- |
| PPS out, 10 ms pulse | P1.02 → D2 / RTS, M.2 pin 42 | GPIO16, pin 36 |
| Switch enable | P0.03 → A0 / SEL, M.2 pin 23 | Internal HAT switch |
| UART TX | P0.06 → D9 / TXD, M.2 pin 36 | GPIO15 RX, pin 10 |
| UART RX | P0.08 ← D10 / RXD, M.2 pin 38 | GPIO14 TX, pin 8 |
| Ground | GND | Shared ground |

The Pi pin numbers refer to the physical header. The rising PPS edge marks the intended second boundary.
No jumper is needed for this route. Hardware UART flow control cannot use D2
while it carries PPS. GPIO4 / module D8 is Pi power control and is not PPS.
The board needs a BLE antenna on its BT connector and a suitable existing power
arrangement; the firmware does not change PMIC, boost or Pi power controls.

PPS stays low until the receiver authenticates a source and the clock
settles. During a short gap the pin can continue on a local estimate for
less than two seconds of total correction age, including upstream delay.
A hard withdrawal stops output. The board has no measured phase calibration.

See [PPS scheduling and holdover](../../docs/pi5/mhat-timing.md#pps-scheduling-and-holdover)
for the live and local output limits.

## Build and checks

Run `python3 firmware/mhat/tools/test_pps.py` for offline production-projection
and planner boundary checks with UndefinedBehaviorSanitizer. These synthetic
checks do not establish physical timing accuracy.

M-HAT uses its own public Zephyr 4.1 dependency lock. The shared acquisition
tool supports this lock.

```sh
python3 firmware/t096/tools/dependencies.py --lock firmware/mhat/dependencies.lock.json \
  --dest artifacts/mhat-deps
artifacts/mhat-deps/venv/bin/python firmware/mhat/tools/build.py \
  --deps artifacts/mhat-deps --out artifacts/mhat-rc-01 \
  --module /absolute/private/mhat.json --enrollment artifacts/local/enrollment.json
python3 -m unittest discover -s firmware/mhat/tests -v
```

The private module profile must contain its verified Particle `device_id` and
`platform: "b5som"`. The builder derives the Nordic identity using the inspected
Particle FICR mapping and Zephyr hwinfo byte order, checks it at startup, and
keeps keys, source snapshots and enrolled binaries in ignored owner-only output.
The shared firmware retention lifecycle retains the latest two successful
bundles plus installed/recovery pins. A build does not access hardware.

The output is a bootloader-compatible CRC32 module beginning at `0x30000`, with
vectors at that address and module-info at `+0x200`. It must fit below `0xb4000`.
Never use an arbitrary nRF52840 DK image or a whole-chip erase. Preserve and
compare all protected bytes around the system region and read back the actual
new image before leaving DFU. USB DFU recovery and the matching official Device
OS system image must be verified before installation.

## Discovery and diagnostics

The HAT discovers a local source and authenticates again when the source
changes. To set its display name, pass `--registry FILE` when building.
Use a verified factory ID and an alias of up to five letters, digits,
underscores, dots or hyphens.

USB CDC and the HAT UART report JSON once a second. Use **115200 8N1**
without flow control. Check the selected parent, admitted root and clock
validity in the [Pi dashboard](../../gateways/pi5/dashboard/README.md).
`pps_emitted` counts timer events. Verify physical pulses at D2 or GPIO16.

For missed pulses, see the [diagnostic fields and flags](../../docs/pi5/mhat-timing.md#discovery-and-diagnostics).
Save the serial stream with the boot identity because the HAT has no persistent
crash journal.

## Exact-device installation

Use the verified recovery manifest and the actually installed image:

```sh
node firmware/mhat/tools/dfu.cjs --source INSTALLED_FULL_SOURCE_SHA256 \
  --out artifacts/mhat-dfu.json
node firmware/mhat/tools/install.cjs --build artifacts/NEW-BUILD \
  --current-build artifacts/INSTALLED-BUILD \
  --module /absolute/private/mhat.json --recovery artifacts/RECOVERY/manifest.json \
  --out artifacts/mhat-install.json
```

The USB command binds factory identity, full installed source and current boot.
It withdraws PPS and proves owner closure before requesting the existing
bootloader through retained RAM. It is unavailable over UART, BLE and the web.
Older images require physical MODE/RESET until the LED blinks yellow.

The installer validates actual current bytes, exact DFU identity, candidate
bounds/CRC and recovery identity. It writes only the system window, verifies
new-image readback and compares both protected regions before startup. Failed
readback never automatically repeats a write; `--resume REPORT` only verifies
the bound previous write. No full-flash backup or protection change occurs.
Keep failures, receipts and enrolled images private.

[Pi preparation and services](../../gateways/pi5/README.md) ·
[M-HAT interfaces](../../docs/pi5/mhat-access.md).

The source reuses existing Apache-2.0 codec/controller adapters, Nordic/CMSIS and
Zephyr dependencies under their existing terms. Original new adapters and tests
are MIT. Zephyr's default USB VID/PID is used only for this local experiment;
shipping a USB product requires an assigned identity. No Particle firmware or
secret-bearing binary is distributed in this target. See [notices](NOTICE.md).
