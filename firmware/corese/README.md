# CoreS3-SE · precision diagnostics instrument

The **M5Stack CoreS3-SE (K128-SE)** shows receiver quality, the timing path,
mesh roles and the GM's reported GNSS reference. For PToB 1.0 Standard BLE,
build with `--standard-ble`. CoreSE receives timing through RC4 and never
acts as a GM or relay.

[Set up and build](../../docs/corese/build.md) ·
[Understand the readouts](../../docs/corese/diagnostics.md) ·
[Group setup](../../docs/GETTING_STARTED.md) · [Changelog](CHANGELOG.md)

| Clock and receiver precision | Shadow holdover |
| :---: | :---: |
| [<img src="../../docs/images/corese-instrument.png" width="320" alt="CoreS3-SE clock with local time, internal causal RMS and sampled P99 hold duration">](../../docs/images/corese-instrument.png) | [<img src="../../docs/images/corese-shadow.png" width="320" alt="Shadow diagnostics with sampled duration, error percentiles, witness counts and gaps">](../../docs/images/corese-shadow.png) |

*Recorded on-device frames from the production renderer using the live model.
They are framebuffer captures, not photographs or calibrated accuracy results.
[Capture identities and provenance](../../docs/images/corese-provenance.json).*

## Capabilities and specifications

| Area | Current configuration |
| --- | --- |
| Board | M5Stack CoreS3-SE K128-SE; ESP32-S3, **16 MiB flash**, **8 MiB quad PSRAM**. |
| Display | **320 × 240** landscape ILI9342C color LCD with FT6336U touch; instrument, time register, Reference Watch and Epoch Counter faces. |
| Timing inputs | Authenticated G1/RC7 BLE reception from a GM or RC1 through RC4. Optional RC9 functional UTC on separate builds, with unknown precision bounds. |
| Fine counter | **80 MHz**, **12.5 ns ticks**, delivered on a **50 ns grid**. Fixed GPIO6/7 route; both pads must be free on a bare board. |
| Mesh diagnostics | Passive GM7 ANN, STATUS, ROLE, GNSS and WITHDRAW reception; legacy GS/GD reports remain readable. |
| Holdover diagnostics | BLE-trained frozen shadow clocks; sampled P95/P99/MAX error and P99 sub-1 µs hold duration. Shadow trials do not steer delivered time. |
| Local time | Instrument and register follow fresh GM time-zone/DST metadata; missing or expired metadata falls back to UTC. Timing calculations and diagnostics stay UTC. |
| Backlight | Automatic adjustment when an LTR553 is detected; filtered raw light counts, readable minimum and manual override. Missing sensor retains brightness 150. |
| Runtime | LCD/touch and timing have separate owners; graphics and shadow workspace use PSRAM. No GM, relay, local GNSS, LoRa or Wi-Fi service. |

## Get started

1. Verify the board and leave GPIO6 and GPIO7 free. Use the
   [build guide](../../docs/corese/build.md) for dependencies and offline checks.
2. Match the factory ID to the [registry](../../registry/README.md).
   Keep enrollment keys and personalized firmware private.
3. Provide a compatible grandmaster or relay. An RC9 announcement alone
   cannot supply the group information needed at startup.
4. Follow the guide’s recovery, app-only installation and readback steps.
   Check the source and age of the latest correction on **Quality**.

## Explore the screens

Choose **PToB** or **DIAG** on the launcher. **PREV/NEXT** cycles the six diagnostic
pages; **FACE** changes the clock presentation and **HOME** returns to the launcher.

| Screen | What it answers |
| --- | --- |
| PToB / Time register | What time is available, from which source? The main face pairs causal RMS with sampled P99 hold seconds. |
| Reference Watch / face3 | Time, reported SV/FIX/PPS/QUAL, GNSS observation duration, HOT nominee and unchanged-selection timer, with independent report ages. |
| Epoch Counter / face4 | Time through milliseconds, modeled-phase vernier, sampled P99 sub-1 µs hold duration, mesh age and signed UTC birth/founder. |
| [Mesh](../../docs/images/corese-mesh.png) | Who is ACTIVE, who is nominated HOT, and what has that standby actually reported? Selection age and self-report freshness are separate. |
| Path | Which admitted root and relays lead to this receiver? Node boots, trains and epochs identify the path. |
| [Quality](../../docs/images/corese-quality.png) | How well does the local clock predict received timing? Shows RMS, signed relative offset, matched/refused packets, source age and remaining validity. |
| [Reference](../../docs/images/corese-reference.png) | What does the selected GM report about fix, PPS, qualification, satellites, HDOP and election quality? |
| Wire | Which management reports arrived or failed integrity checks? Shows signed epoch birth, elapsed time from matching current UTC and separate local uptime. |
| Shadow | How long have frozen clock trials stayed within the sampled error criterion? Shows duration, P95/P99/MAX, population and unmeasured gaps. |

Double-click the left power button within **500 ms** to request sleep. Timing
and Bluetooth must complete their bounded drain; a drain fault leaves the unit
awake. Power-on starts a new receiver session. Physical sleep/wake behavior
still needs exact-device validation.

## Automatic brightness

The display starts in **AUTO** at 150. With an LTR553 ambient light sensor,
brightness adjusts between 150 and 255. Without one it stays at 150.

Use `ui light` to check the sensor and brightness. Enter `ui brightness 32`
through `ui brightness 255` for a temporary manual level or `ui brightness auto`
to restore automatic control. These are device levels, not percentages.

## Interpret precision and history

- **Causal RMS** measures prediction error. **REL OFFSET** shows the latest
  signed error for the selected source. Neither measures absolute UTC accuracy.
- **HOLD** can show the last delivered clock in amber for up to 500 ms.
  **LAST REPORT**, **CACHED** and **LAST GM** identify older readings.
- **Reference** reports the grandmaster’s observations. HDOP describes
  satellite geometry. **ACC UNKNOWN** means timing accuracy is unavailable.
- **HOT** nomination and the standby’s own readiness report are separate.
  Check the age of each on **Mesh**.

On builds with [RC9](../w12/main/rc9/README.md), fallback time has no
fine RMS, relative offset or precision lock. In automatic mode a healthy
direct grandmaster takes priority. Switching sources requires fresh admission.

[Field definitions and expiry](../../docs/corese/diagnostics.md) ·
[Source notices](NOTICE.md)

Copyright (c) 2026 Jonathan Yantis. Original documentation: [MIT](../../LICENSE).
Preserved dependency notices apply.
