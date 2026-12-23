# W12 · BLE receiver and holdover clock

The **Meshnology W12** receives authenticated mesh time and keeps a local
estimate through short gaps. The PToB 1.0 Standard BLE image is a BLE100
receiver. Separate profiles offer estimated relay TX and LoRa fallback.
W12 has no GM profile or USB timing stream.

[Install and configure the firmware](../../docs/firmware-setup.md) ·
[Build and set up](../../docs/w12/build.md) ·
[Understand holdover](../../docs/w12/holdover.md) ·
[Group setup](../../docs/GETTING_STARTED.md) · [Changelog](CHANGELOG.md)

[<img src="../../docs/images/w12-clock-preview.png" width="128" alt="Portrait clock with digital time, analog dial, lock RMS and green status strip">](../../docs/images/w12-clock-preview.png)
[<img src="../../docs/images/w12-precision-preview.png" width="128" alt="Precision page with separate BLE and LoRa UTC and quality readings">](../../docs/images/w12-precision-preview.png)
[<img src="../../docs/images/w12-lora-preview.png" width="128" alt="LoRa receive page with transmitter, UTC, pair count, fit span and age">](../../docs/images/w12-lora-preview.png)
[<img src="../../docs/images/w12-menu-preview.png" width="128" alt="GPIO0 menu with upstream, power, radio and exit actions">](../../docs/images/w12-menu-preview.png)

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

A receiver can still show **FOLLOW** after precision lock expires.
See [receiver timing limits](../../docs/n30/dual-timing-state-machines.md#receiver-timing-limits)
for correction age and relay renewal.

## Get started

1. Check the board and wiring before enabling L76K or LR2021. The device
   name alone cannot tell you whether GNSS is fitted.
2. Set up a compatible T096 grandmaster or relay. Verify the factory ID
   against the [registry](../../registry/README.md) and match the
   [time-zone profile](../../docs/esp32-time-zones.md).
3. Use the [P1 procedure](../../docs/firmware-setup.md#w12-and-n30-on-existing-p1-storage)
   for existing P1 boards. The [build guide](../../docs/w12/build.md)
   covers device-bound profiles. Keep enrolled images private.
4. Check recovery before an app-only update and verify readback afterward.
   Start near the source and check the parent and fresh timing on Clock.

## Screens and controls

The green strip shows client count, temperature and signal strength.
The left column of lamps shows received packets and the right shows
transmissions. From top to bottom the rows indicate timing originals,
corrections, joins and grants. Dashes mean a reading is unavailable.

| Page | What to read |
| --- | --- |
| Clock | Local time, parent, source and lock duration. The padlock marks relative lock. After 250 ms of HOLD, elapsed hold time replaces the dial. |
| Precision | Separate BLE and LoRa UTC readings, BLE causal RMS and LoRa fit residual. The source line identifies the clock driving the front page. |
| LoRa RX | Transmitter, receiver state, model UTC, fitting pair count and span, and age of the latest pair. |
| GNSS | PPS and receiver diagnostics on the explicitly configured L76K profile. [PPS shadow screenshot](../../docs/images/w12-gnss-shadow-preview.png). |

[See RC3 and RC4 on Clock and Precision, plus WAIT and HOLD](../../docs/images/w12-deep-chain.png).

A brief gap can leave the dial on screen for up to **250 ms** after the
padlock goes out. This local estimate cannot extend relay service.
A drop in precision quality alone does not switch the clock to LoRa.

Tap GPIO0 to advance through available pages. Hold **2 s** to open the menu,
then release. Tap to move through the upstream policy, Power Off, BLE RX, LoRa
RX and Exit actions available on the profile. Hold **2 s** again to apply the
highlighted action once. Exit or **5 s** idle returns to the invoking page.

The [screensaver](../../docs/images/w12-screensaver.png) starts after five
idle minutes with a locked BLE or fitted LoRa clock. Tap once to wake it.

**Upstream** selects automatic or relay-only reception. For **Power Off**,
release GPIO0 and allow two seconds for shutdown. Press again to restart.

## Read precision and holdover

**RMS** shows how well the receiver predicted incoming timing. **P99 hold
duration** reports how long sampled errors stayed below 1 µs at the 99th
percentile. `>=` indicates a lower bound and `--` means too few fresh samples.
Neither reading measures absolute UTC accuracy.

With optional LoRa enabled, **AUTO** and **KEEP ON** listen in the
background. The receiver needs authenticated metadata and timing pairs
spanning at least 180 seconds to fit a clock. **UTC UNQUAL** means the
radio delay and absolute accuracy remain unknown.

If both sources expire, **HOLD** keeps time using the local estimate.
Its accuracy is unknown. RC7 relay service requires fresh BLE timing.
[RC9](../../docs/w12/rc9.md) can provide basic time from a live LoRa source
on compatible builds.

[Holdover measurements](../../evidence/w12/2026-10-30-holdover/README.md) ·
[Long relay chains](../../docs/w12/long-timing-chains.md) ·
[Radio recovery](../../docs/w12/ownership.md) · [LoRa setup](../../docs/w12/lr2021.md) ·
[Notices](NOTICE.md)

Copyright (c) 2026 Jonathan Yantis. Original documentation: [MIT](../../LICENSE).
Preserved dependency notices apply.
