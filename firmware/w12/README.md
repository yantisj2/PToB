# W12 · BLE receiver and holdover clock

PToB firmware for the **Meshnology W12**: receive authenticated mesh time,
inspect clock quality on an OLED and retain a local clock estimate through
short source gaps. Optional LoRa reception provides coarse fallback for the
same local clock. W12 supports **RC (receiver/relay clock)**, with no GM
profile or USB timing stream.

[Build and set up](../../docs/w12/build.md) ·
[Understand holdover](../../docs/w12/holdover.md) ·
[Group setup](../../docs/GETTING_STARTED.md) · [Changelog](CHANGELOG.md)

[![W12 green and blue OLED screens shown side by side, with Clock, Precision, LoRa RX, and Menu](../../docs/images/w12-display-overview.png)](../../docs/images/w12-display-overview.png)

*Four firmware-rendered views of the two-color OLED, with illustrative values.
[Image provenance](../../docs/images/manifest.json).*

## Capabilities and specifications

| Area | Current configuration |
| --- | --- |
| Hardware | Meshnology W12 ESP32-S3 board with a **16 MiB flash** build configuration and a green-and-blue OLED in a **64 × 128** portrait layout. |
| BLE receiver | Authenticated **G1/RC7**, **BLE50** or **BLE100** listening. BLE50 is client-only; BLE100 can enable an estimated-TX relay. |
| Fine clock | Optional continuous **80 MHz counter**, **12.5 ns ticks**, timestamps rounded to a **50 ns grid**; W12-specific capture routing and calibration. |
| Holdover | BLE-only causal rate consensus and continuous entry/return. Local HOLD estimates do not extend authenticated source or relay permission. |
| Shadow diagnostics | **48** offset frozen clocks plus long probes; sampled P99 sub-1 µs duration. Temperature learning stays shadow-only. |
| Time zone | Clock and screensaver retain the last authenticated zone in RAM through brief reception gaps and radio fallback. A new zone or DST offset applies immediately. Timing diagnostics use UTC. |
| Optional LoRa | LR2021 passive wire3/schedule8 receiver at 922.4 MHz, SF11/BW500/CR4/8. Discovers authenticated transmitters and keeps a warm timing model for common-clock fallback. Disabled by default. |
| Optional GNSS | Explicit L76K indicator/PPS-shadow profile with verified RX39/PPS41 wiring. Disabled by default; it does not train the normal BLE clock or make W12 a GM. |
| Host interface | Diagnostic console; no T096-compatible USB timing stream. Wi-Fi and PTS are disabled. |

**BLE50/BLE100 are listening profiles.** Choose BLE100 for the optional relay;
its transmit timing is estimated and has unknown RF/UTC bounds. Consult the
[transmit reference](../../docs/w12/tx-reference.md) before using downstream timing.

With exactly one admitted RC7 relay upstream, corrected time qualifies only
while the mapped correction's accumulated age is below 300 ms, including age
inherited from the relay. A new mapped correction takes effect as soon as it
passes the signed source and admission checks. The receiver can remain in
functional FOLLOW while corrected time is too old for precision use. During
a brief correction-age gap on that route, the clock face keeps its parent
and advances on the local estimate for up to 250 ms. Precision lock expires
at the original deadline.

Relay-enabled W12 builds begin upstream RC7 renewal halfway through the granted
lease. A six-minute lease starts renewal at three minutes. When BLE100 is still
synchronized with the same relay, management has up to twelve seconds to connect
and up to two seconds after connection for the authenticated exchange. Both
windows end at the current lease expiry. Periodic timing keeps running during
these exchanges. A new relay connection has four seconds to connect.
A successful connection alone grants no timing permission.

## Get started

1. **Confirm the board and optional modules.** Use the fixed W12 board profile;
   enable L76K or LR2021 only after verifying the physical wiring. A display
   alias or enclosure does not establish GNSS capability.
2. **Prepare the group.** Arrange a compatible T096 GM or relay, private trust
   enrollment, verified factory binding and the [shared registry](../../registry/README.md).
   Keep credentials separate from runtime discovery and authenticate afresh
   after a mesh context change. Current W12 uses the
   [coarse TZ wire](../../docs/esp32-time-zones.md); match the source's profile.
3. **Build and check offline.** Follow the [build guide](../../docs/w12/build.md)
   for public dependencies, BLE50/BLE100 selection, optional modules and tests.
   Enrolled builds contain secrets and stay in ignored local output.
4. **Install and inspect.** Follow the guide's exact-device app-only procedure
   with verified recovery and readback. Start near a compatible source, confirm
   the selected parent and fresh timing, then inspect clock quality and holdover.
   Optional relay operation needs its own observed validation.

## Screens and controls

Tap GPIO0 to cycle the available pages. Hold for two seconds to open the menu,
then release. Tap to move through the available actions and hold for two
seconds to select. The menu offers parent selection, Power Off, BLE RX, LoRa
RX when configured, and Exit.

Power Off starts the two-second owner drain. Deep sleep requires the owners to
acknowledge shutdown and the button to be released. The next GPIO0 press
reboots the application.

## Read precision and holdover

**RMS** measures internal causal prediction quality, not independent UTC/output
accuracy. **P99 hold seconds** describes the supported duration at a sampled
absolute-error threshold of **1 µs**, with populations, failures and coverage
limits. `>=` is a lower bound; `--` means insufficient or stale evidence.
Witness gaps remain unmeasured, and overlapping trials are correlated.

LoRa **AUTO/KEEP ON** stays warm while the front clock follows qualified BLE.
One boot-local clock slews toward the LoRa model when BLE loses qualification.
BLE reacquisition requires fresh receiver qualification and **100 ms** of
advancing physical observations. If both sources expire, the clock enters
local **HOLD** with an unknown accuracy bound. RC7 timing and new relay
admissions require current BLE timing.

The LoRa page shows the authenticated transmitter and its independent receiver
model. `WAIT META` awaits authenticated source
metadata (nominally every 300 s); `WAIT PAIR` awaits a physical timing pair.
`TRAIN nnn/180s Nn` reports the span and count of actual fitting pairs, so waiting
without packets cannot advance it. A nominal 30 s pair cadence commonly needs
eight pairs to exceed the 180 s span. `FIT NOT READY` means that span alone has
not produced an accepted clock. Expiry, source withdrawal, stale worker status
and radio faults clear the LoRa digits. `FIT` is internal residual quality and
`UTC UNQUAL` means independently measured RF/UTC accuracy remains unknown.
The LoRa page omits the BLE/GNSS activity lamps; other pages retain their normal
indicator meanings.

When BLE timing is unavailable, optional RC9 serves functional UTC from the
currently received LoRa leader. Source loss or withdrawal revokes RC9 time
and closes new admissions. The LoRa fit and RC9 delivery have unknown RF/UTC
bounds. Passive-LoRa clients require support for RC9 TIME v2.

BLE has separate **15 s** no-progress recovery, using the original **2 s** owner
drain and fresh admission. Learned boot information or healthy LoRa reception
suppresses absence restarts while actual fault supervision continues.
`lora diag` exposes BLE refusal/dwell, parent history and watchdog evidence.
See the [recovery guide](../../docs/n30/dual-timing-state-machines.md) and
[radio ownership](../../docs/w12/ownership.md) for details.

Local HOLD preserves a BLE-trained estimate while ordinary source permission
expires independently. Temperature experiments never steer production HOLD.
Learned parents, models and retry history live in RAM; enrollment, names and
calibration are separate build inputs. Read the
[holdover guide](../../docs/w12/holdover.md) for the model, display and replay.

## Development and limits

[Holdover research and evidence](../../papers/mcxo-holdover-duration/README.md)
retain measured windows and their exact populations. Independent UTC/output
accuracy, calibrated relay delay, physical GM failover and continuous reliability
remain open. Host checks and native builds do not qualify later images or devices.
A generic public enrolled image and installer are not supplied.

| Explore further | Guide |
| --- | --- |
| Build, test and update | [Build guide](../../docs/w12/build.md) · [Fine-clock profile](../../docs/w12/build.md#fine-clock-test-profile) |
| Follow source recovery and fallback | [GM recovery](../../docs/w12/build.md#gm-successor-recovery) · [LR2021](../../docs/w12/lr2021.md) · [RC9](../../docs/w12/rc9.md) |
| Understand capture and relay paths | [Interactive ESP32-S3 timing schematic](https://ptob.dev/hardware/esp32-s3/timing/) · [Transmit reference](../../docs/w12/tx-reference.md) |
| Review changes and source origins | [Changelog](CHANGELOG.md) · [Import provenance](imports/2026-10-16.json) · [Cutover](../../docs/w12/cutover.md) · [Notices](NOTICE.md) |

Copyright (c) 2026 Jonathan Yantis. Original documentation: [MIT](../../LICENSE).
Preserved dependency notices apply.
