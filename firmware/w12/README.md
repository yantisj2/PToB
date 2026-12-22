# W12 · BLE receiver and holdover clock

[Install and configure the firmware](../../docs/firmware-setup.md)

The **Meshnology W12** receives authenticated mesh time and keeps a local
estimate through short gaps. The PToB 1.0 Standard BLE image is a BLE100
receiver. Separate profiles offer estimated relay TX and LoRa fallback.
W12 has no GM profile or USB timing stream.

[Build and set up](../../docs/w12/build.md) ·
[Understand holdover](../../docs/w12/holdover.md) ·
[Group setup](../../docs/GETTING_STARTED.md) · [Changelog](CHANGELOG.md)

| Clock | Precision | LoRa RX | Menu |
| :---: | :---: | :---: | :---: |
| [<img src="../../docs/images/w12-clock-preview.png" width="128" alt="Portrait clock with digital time, analog dial, lock RMS and green status strip">](../../docs/images/w12-clock-preview.png) | [<img src="../../docs/images/w12-precision-preview.png" width="128" alt="Precision page with separate BLE and LoRa UTC and quality readings">](../../docs/images/w12-precision-preview.png) | [<img src="../../docs/images/w12-lora-preview.png" width="128" alt="LoRa receive page with transmitter, UTC, pair count, fit span and age">](../../docs/images/w12-lora-preview.png) | [<img src="../../docs/images/w12-menu-preview.png" width="128" alt="GPIO0 menu with upstream, power, radio and exit actions">](../../docs/images/w12-menu-preview.png) |

*Screenshots from the production renderer using synthetic inputs. The colors
approximate the fixed green and blue sections of the OLED.
[Reproduction and image provenance](../../docs/images/README.md#w12-portrait-oled).*

## Capabilities and specifications

| Area | Current configuration |
| --- | --- |
| Hardware | Meshnology W12 ESP32-S3 board; **16 MiB flash** build configuration, two-color OLED with a **64 × 128** portrait view. Board profiles have fixed, reviewed pin routes. |
| BLE receiver | Authenticated **G1/RC7**, **BLE50** or **BLE100** listening. BLE50 is client-only. BLE100 can enable an estimated-TX relay. RC3 and RC4 remain bench candidates. |
| Fine clock | Optional continuous **80 MHz counter**, **12.5 ns ticks**, timestamps rounded to a **50 ns grid**; W12-specific capture routing and calibration. |
| Holdover | BLE-only causal rate consensus and continuous entry/return. Local HOLD estimates do not extend authenticated source or relay permission. |
| Shadow diagnostics | **48** offset frozen clocks plus long probes; sampled P99 sub-1 µs duration. Temperature learning stays shadow-only. |
| Time zone | Clock and saver remember the last authenticated zone in RAM through reception gaps and radio fallback. A new zone or DST offset applies immediately. Explicit unknown, a new mesh or parent context, and reboot require a fresh zone. Timing and diagnostic pages use UTC. |
| Optional LoRa | LR2021 passive wire3/schedule8 receiver at 922.4 MHz, SF11/BW500/CR4/8. Discovers authenticated transmitters and keeps a warm timing model for common-clock fallback. Disabled by default. |
| Optional GNSS | Explicit L76K indicator/PPS-shadow profile with verified RX39/PPS41 wiring. Disabled by default; it does not train the normal BLE clock or make W12 a GM. |
| Host interface | Diagnostic console; no T096-compatible USB timing stream. Wi-Fi and PTS are disabled. |

**BLE50/BLE100 are listening profiles.** Choose BLE100 for the optional relay;
its transmit timing is estimated and has unknown RF/UTC bounds. Consult the
[transmit reference](../../docs/w12/tx-reference.md) before using downstream timing.

With exactly one admitted RC7 relay upstream, corrected time qualifies only
below 300 ms of accumulated age during acquisition. The common image
allows up to 500 ms once a fresh correction maps to a frequency-trained
clock in the same capture epoch. A missed correction does not restart
training. The signed source deadline and relay lease still apply.
Both limits include age inherited from the relay. A new mapped correction takes effect as soon as it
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
these exchanges.

## Get started

1. **Confirm the board and optional modules.** Use the fixed W12 board profile;
   enable L76K or LR2021 only after verifying the physical wiring. A display
   alias or enclosure does not establish GNSS capability.
2. **Prepare the group.** Arrange a compatible T096 GM or relay, private trust
   enrollment, verified factory binding and the [shared registry](../../registry/README.md).
   Keep credentials separate from runtime discovery and authenticate afresh
   after a mesh context change. Current W12 uses the
   [coarse TZ wire](../../docs/esp32-time-zones.md); match the source's profile.
3. **Build and check offline.** Use the [P1 procedure](../../docs/firmware-setup.md#w12-and-n30-on-existing-p1-storage)
   for an existing P1 board. For device-bound profiles use the [build guide](../../docs/w12/build.md).
   P1 updates preserve all six configuration sectors on the device.
   Keep enrolled images private.
4. **Install and inspect.** Follow the guide's exact-device app-only procedure
   with verified recovery and readback. Start near a compatible source, confirm
   the selected parent and fresh timing, then inspect clock quality and holdover.
   Optional relay operation needs its own observed validation.

## Screens and controls

The firmware renders the 128 × 64 OLED in a **64 × 128 portrait orientation**.
The leftmost 16 columns are green and stay in place as the blue page changes.
Of the eight unlabeled packet lamps, the left column shows receive activity
and the right column shows transmit activity. From top to bottom, the rows show
timing originals, timing corrections, joins and grants. Each packet lights its
lamp for 30 ms. Packets arriving during that pulse or its 25 ms dark interval
coalesce. At the normal 16 Hz cadence, each packet can blink separately. The
strip also shows the downstream RC client count, CPU die temperature in °C and
upstream BLE signal strength. Dashes mark unavailable readings.

| Page | What to read |
| --- | --- |
| Clock | Unit and immediate parent, source badge (BLE, RC1 through RC4, LoRa or RC9), and local time. A locked BLE clock shows the analog dial and timing cadence. The padlock marks causal RMS under relative lock, and the timer below reports how long the current timing origin has stayed locked. A continuous HOLD longer than 250 ms replaces the dial with HOLD and elapsed time. The clock keeps the last parent and RMS on screen while the digital time and packet lamps continue to update. |
| Precision | Separate BLE and LoRa UTC readings, BLE causal RMS and LoRa fit residual. The source line identifies the clock driving the front page. |
| LoRa RX | Transmitter, receiver state, model UTC, fitting pair count and span, and age of the latest pair. |
| GNSS | PPS and receiver diagnostics on the explicitly configured L76K profile. [PPS shadow screenshot](../../docs/images/w12-gnss-shadow-preview.png). |

[See RC3 and RC4 on Clock and Precision, plus WAIT and HOLD](../../docs/images/w12-deep-chain.png).

Automatic relay selection keeps the current parent through the same
correction deadline used by the dial. After expiry, a competing relay
must beat the bound parent by at least 16 score points (4 dB with equal
history). Explicit parent choices and loss of the binding take precedence.

The dial follows the receiver’s corrected-time deadline. A dip in precision
quality alone cannot switch the source to LoRa while the correction,
authenticated context and receiver snapshot are current. The padlock
reports precision lock separately.

After a real interruption shorter than **250 ms**, the clock can coast
on its last BLE rate. The padlock goes out while digital time advances.
The parent, RMS and dial stay in place. Switching parents or losing the
authenticated context ends this grace period. The local estimate grants
no extra permission to serve corrections. Longer gaps allow normal fallback.

Tap GPIO0 to advance through available pages. Hold **2 s** to open the menu,
then release. Tap to move through the upstream policy, Power Off, BLE RX, LoRa
RX and Exit actions available on the profile. Hold **2 s** again to apply the
highlighted action once. Exit or **5 s** idle returns to the invoking page.

After **5 minutes** idle on a locked BLE/RC source or a current, fitted LoRa
source, the display switches to an analog screensaver. The face and packet
lamps move every **30 seconds**. Only the eight lamps light the green strip.
One press wakes the previous page and consumes the gesture. A valid held clock
keeps the current saver position and contrast. A source change, fault or invalid
clock brings up Clock and restarts the idle interval.
[Compare the clock with two screensaver positions](../../docs/images/w12-screensaver.png).

The upstream setting selects automatic or relay-only reception. Power Off
starts the bounded **2 s** owner drain. Deep sleep requires owner
acknowledgement and a stable button release. The next GPIO0 press reboots the
application. See the [build guide](../../docs/w12/build.md) for the power path.

## Read precision and holdover

**RMS** measures internal causal prediction quality, not independent UTC/output
accuracy. The console’s **sampled P99 hold duration** describes the supported duration at a sampled
absolute-error threshold of **1 µs**, with populations, failures and coverage
limits. `>=` is a lower bound; `--` means insufficient or stale evidence.
Witness gaps remain unmeasured, and overlapping trials are correlated.

LoRa **AUTO/KEEP ON** stays warm while the front clock follows qualified BLE.
One boot-local clock slews toward the LoRa model when BLE loses qualification.
BLE reacquisition requires fresh receiver qualification and **100 ms** of
advancing physical observations. If both sources expire, the clock enters
local **HOLD** with an unknown accuracy bound. RC7 timing and new relay
admissions require current BLE timing.

LoRa first waits for authenticated source metadata (nominally every 300 s)
and a physical timing pair. The fitting span and count advance with actual
pairs. A nominal 30 s pair cadence commonly needs eight pairs to exceed the
180 s span. The fit must also pass its quality gates. Expiry, source withdrawal,
stale worker status and radio faults clear the LoRa digits. `UTC UNQUAL` means
independently measured RF/UTC accuracy remains unknown.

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

The [long-chain issue record](../../docs/w12/long-timing-chains.md) lists the RC3 and RC4 failure populations and the remaining bench checks. The Clock and Precision pages identify the selected relay depth through RC4. Packet lamps show activity independently of clock permission.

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
