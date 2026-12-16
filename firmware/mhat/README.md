# Particle M-HAT B504e receiver

Copyright (c) 2026 Jonathan Yantis. Original adapters use MIT.

Experimental **nRF52840 / B504e (`b5som`, platform 25)** leaf firmware for the
Raspberry Pi 5 gateway. It reuses the current T096 RC receiver and authenticated
codecs in this repository: GM7 coarse revision 4, JOIN revision 5 and RC control
revision 8, with G1/RC7 periodic precision reception. It discovers sources locally
and performs fresh admission; no mesh or parent is pinned into the image.
Direct-GM admission includes the reciprocal R2G1 GATT reply service as well as
the RC7 relay service. Replies enter the shared owner's exact-connection,
authenticated JOIN exchange; exposing the characteristic grants no clock access.

The optional [switchable bridge](../../docs/pi5/reverse.md) adds a runtime
selector. An unattended boot is passive. In GM preparation GPIO16 carries
measurement markers and must be isolated from chrony. Only the separate
operator-key build supports a finite GM trial or monitored continuous
service for the current boot and source epoch. Both require a fresh USB grant. The receiver behavior
below applies to ordinary reception.

Supply `--registry FILE` to compile this module's display name from its
verified 64-bit factory ID. The `mhat` alias must fit five characters and use
letters, digits, underscore, dot or hyphen. The private registry stays on the
build host. Firmware receives only its own alias.

The commissioned bridge uses GM7 priority 254 so ordinary clocks at 128
win. A signed standby join binds the current authenticated leader and its
publication boot. A fresh owner must qualify its source and earn nomination
before HOT takeover. A later eligible preferred clock can receive a planned
handover. Neither discovery nor a saved bridge direction authorizes GM service.

For supervised standby, use the matching Pi feed. It defaults to 140 ms
between markers during commissioned service and 200 ms during passive
monitoring. The map expires at 300 ms. Check both local HOT state and the
leader's [fresh confirmation](../../docs/pi5/reverse.md#wired-renewal-and-standby-diagnostics)
before a planned handover.

The outer context supervisor allows the native owner's bounded discovery and
longest RC7 acquisition trial to finish before rediscovery (currently 690 s
without valid time). A proved stopped owner recovers separately. This recovery
budget never extends timing admission, source expiry or PPS permission.

The firmware replaces Particle's system region with a Zephyr application. It
does not run Particle Device OS or use its BLE API. The existing Particle MBR,
SoftDevice bytes, user partition, bootloader, external flash and factory data
must be preserved. Stock Device OS is the recovery image, not the timing engine.

## PPS wiring and validity

| Signal | nRF52840 | B504e / M-HAT | Raspberry Pi |
| --- | --- | --- | --- |
| PPS output, 10 ms rising pulse | P1.02 | D2 / RTS, M.2 pin 42 | GPIO16, physical pin 36 |
| Bus switch enable | P0.03 | A0 / SEL, M.2 pin 23 | Internal HAT switch |
| Diagnostic TX | P0.06 | D9 / TXD, M.2 pin 36 | GPIO15 RX, physical pin 10 |
| Diagnostic RX | P0.08 | D10 / RXD, M.2 pin 38 | GPIO14 TX, physical pin 8 |
| Ground | GND | Shared HAT ground | Shared ground |

No jumper is needed for this route. Hardware UART flow control cannot use D2
while it carries PPS. GPIO4 / module D8 is Pi power control and is not PPS.
The board needs a BLE antenna on its BT connector and a suitable existing power
arrangement; the firmware does not change PMIC, boost or Pi power controls.

RADIO ADDRESS is captured by PPI into the dedicated 16 MHz TIMER3. The shared
receiver associates authenticated originals and follow-ups, then publishes an
immutable clock offer with its original source, session and lock deadlines. PPS is
scheduled with TIMER3 compare channels 4/5 through PPI and GPIOTE SET/CLR. The
falling event disables both routes, making each pulse a hardware one-shot.

Hold the pin low during discovery, authenticated admission and settling. Require
eight complete listening windows averaging at least 90% usable time with the
last two each at least 90%. After qualification, the live RF gate closes
when the rolling average falls below 75%. Listening interruptions, observation pauses
over 250 ms and receiver context resets clear qualification. The RF gate alone
never grants permission. Live lock on an admitted dynamic route requires an
accumulated correction age **below 300 ms**, including upstream age. This
is independent of the packet rate. A parallel 250 ms calculation in
`age_policy` only measures availability.

The local pin can finish a pulse or bridge a correction gap on the last
admitted continuous map, with **less than two seconds of total age** at
both edges. Holdover uses the saved frequency and phase slew. It requires
the original map, fit, path, capture epoch, uninterrupted listening,
parent sync and unexpired session. The original source must be valid at
hold entry. If its timestamp envelope subsequently ends, only the local
pin can continue, using a UTC anchor frozen at the last discipline. This
estimate retains the original two-second accumulated age deadline. Source
stamps cease at source expiry. The hold cannot begin on an expired source.
Replayed estimates and lease changes cannot renew an old map. A shortened
permission or a source already marked as held gets no extra time.
Any hard withdrawal forces the pin low. Local projection has unknown error.
It does not assert live lock, grant PTP service or change relay admission.

After qualification the pin can also track new authenticated corrections
during an RF score dip. The prior projection must still be usable, the
listening window must remain full, and each new map must pass all immediate
live checks on the same path and session. A score dip alone cannot start a
clock or restore an expired one. The pin can alternate between this tracking
mode and bounded holdover while the live gate waits for the score to recover.

The planner re-projects the latest admitted map until the edge is within 20 ms;
it does not commit a one-second forecast while newer fits arrive. The final
compare uses the nearest attainable timer edge, avoiding always-late rounding.
A valid imminent pulse is still considered when the one-second search endpoint
is past expiry. Both edges must fit the applicable output deadline.
Repeated identical owner offers do not advance the arm revision; real map,
authority and expiry changes remain fenced, and revision saturation withdraws
permanently. The logical map keeps fractional phase; aggregate phase estimates can resolve
below a timer tick when their error/correlation model supports it.
Invalid or replaced contexts withdraw the output. Coarse UTC second numbering on the Pi
comes from NTP. The nRF uses the authenticated source's UTC translation to choose
the second boundary, without treating a host NTP packet as a radio observation.

This board has **no measured phase calibration**. It deliberately excludes the
T096-specific empirical phase correction. Timer quantization, RF detector delay,
HAT delay and Pi GPIO interrupt capture need independent measurement. A PPS
selection in chrony proves an operational path, not sub-microsecond accuracy.

UART telemetry distinguishes the current admitted timing root from the selected
BLE parent. It retains the last valid root, root boot and source epoch explicitly
as history after withdrawal. Passive signed GS announcements supply descriptive
GM/HOT reports with receipt age; they add no scans and cannot authorize timing.
Signatures do not independently establish current liveness or the age of a
previously unseen old report. Eight incarnation replay fences are retained per
HAT boot; a full diagnostic cache refuses further unseen incarnations instead
of evicting replay state. Timing acquisition remains independent of that cache.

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

After periodic sync ends, the receiver attempts once per monitoring scan
to restore the acquisition window before the next sync request. It leaves
active connections and pending sync requests alone. Bits 6 and 7 of
`transport[9]` indicate an active passive scan with the monitoring (8/32)
or acquisition (16/32) window respectively. These are controller requests.
Actual RF airtime and the cause of a sync loss are unknown.

The image embeds a trusted PSK and key epoch, not a runtime mesh ID or parent.
It discovers a local G1 context, derives its admission address, then runs current
authenticated JOIN/RC admission. Advertisements grant no clock authority.
Sustained loss drains the owner and withdraws PPS before repeating discovery
and fresh admission.

USB CDC and the HAT UART emit JSON once per second, at 115200 baud / 8N1 without
flow control. Data includes source/device/boot binding, acquisition/admission,
radio outcomes, validity, PPS counters, last arm lead/map age, route, fit and a
bounded event journal.
The legacy `pps_emitted` field counts observed TIMER3 compare events. Verify
physical delivery separately at D2/RTS or the Pi GPIO16 input.
UART uses interrupt buffering and a lower priority thread drains USB. Diagnostic
storage is static and the builder checks main-stack call margin.
The [Pi collector/dashboard](../../docs/pi5/timing.md) reads this stream without
a BLE connection. Presentation never grants timing permission.

`pps_trace` reports arm count, disarms while armed, pending rise flags at
disarm, plan refusals, late refusals, invalid projections and the longest
poll interval in 16 MHz ticks since the previous report. Refusals count
attempts and may occur more than once per second.

`pps_loss` starts checking one-second slots after the first observed rise.
It counts missing compares after 50 ms tolerance, with current and longest
runs, last expected TIMER3 tick, last observed rise tick, revision at detection,
pre-rise revocations, potential shortened pulses and skipped telemetry lines.
The latest incident persists through recovery until another miss or reboot.
`windows` and `total` give the sample count and sum of integer usable percentages.
`gate` describes the owner now. `last_flags` combines evidence near the missed
slot, so more than one bit can be set. Neither field establishes causality.

`pps_loss.hold.active` means the local output is retaining an age-expired
map. `entries` counts transitions and `pulses` counts observed rise compares
whose scheduled pulse needed holdover for either edge. A pulse with a live
rise and held fall is counted once. `last_tick`, `last_age_us` and
`peak_age_us` describe those rises, including inherited correction age.
`hard_stops` counts local budget exhaustion during a hold. Other withdrawals
still use the gate and missing-slot evidence. The top-level `offer_valid`
and `clock_valid` describe the live clock only.
`tracking_dip` indicates fresh local tracking below the live RF gate.
`dip_pulses` counts rises armed in that mode. A pulse whose fall needed
holdover can contribute to both counters.
`local_only_pulses` counts hold-assisted rises whose planned pulse crossed
the source envelope on the frozen UTC projection. `local_only_peak_us` is
the oldest such rise. No local estimate is an authenticated observation.

| Bit value | Observation |
| ---: | --- |
| 1 | No usable offer |
| 2 | RF window settling |
| 4 | Parent synchronization unavailable or count zero |
| 8 | Admission, scope or deadline changed |
| 16 | Expired hold or invalid projection |
| 32 | Fit or matching map unavailable |
| 64 | Planner could not cover a complete pulse |
| 128 | Insufficient lead |
| 256 | Final arm recheck failed or revision saturated |
| 512 | Armed rise canceled |
| 1024 | Poll gap above 20 ms |
| 2048 | Capture failure or epoch mismatch |
| 4096 | Unclassified |

Compare flags cannot verify passage through the switch, wiring or Pi input.
The receiver has no persistent crash journal. Save the serial stream and Pi
observer records with their boot identities for incident analysis.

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
