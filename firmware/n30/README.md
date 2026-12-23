# N30 · BLE clock with optional LoRa fallback

The **Meshnology N30 / Heltec WiFi LoRa32 V3** displays mesh time in portrait.
The PToB 1.0 Standard BLE receiver is **experimental** (BLE100). Separate RC profiles
offer passive LoRa and estimated relay TX. N30 has no GNSS or GM mode.
Wi-Fi is disabled. P1 stores the display orientation.

[Install and configure the firmware](../../docs/firmware-setup.md) ·
[Build and set up](../../docs/n30/build.md) ·
[Group setup](../../docs/GETTING_STARTED.md) ·
[RC9 fallback](../../docs/n30/rc9.md) · [Changelog](CHANGELOG.md)

[<img src="../../docs/images/n30-clock-preview.png" width="128" alt="N30 portrait clock dashboard">](../../docs/images/n30-clock-preview.png)
[<img src="../../docs/images/n30-rf-preview.png" width="128" alt="Independent BLE and LoRa clock readouts">](../../docs/images/n30-rf-preview.png)
[<img src="../../docs/images/n30-precision-preview.png" width="128" alt="N30 precision preview with internal causal RMS, relative drift and counter details">](../../docs/images/n30-precision-preview.png)
[<img src="../../docs/images/n30-lora-preview.png" width="128" alt="N30 LoRa receive status">](../../docs/images/n30-lora-preview.png)

*Production-renderer previews, not hardware photographs. The precision image's
RMS is a recorded internal prediction statistic; other values are illustrative.
These values are not specifications or independent output accuracy.
[Image provenance](../../docs/images/README.md#n30-precision-preview).*

## Capabilities and specifications

| Area | Current configuration |
| --- | --- |
| Hardware | ESP32-S3, **8 MiB flash** build configuration, **SX1262 LoRa** radio. Fixed board routes; no GNSS profile. |
| Display | **64 × 128** portrait monochrome OLED with clockwise/counterclockwise mount selection, digital/analog clock and moving savers. |
| BLE receiver | Authenticated **G1/RC7**. **BLE100** is standard; **BLE50** is client-only. Optional BLE100 relays can extend an admitted path through RC4 with estimated TX timing and unknown RF/UTC bounds. An RC4 parent can serve a receiver only. |
| Fine clock | Optional continuous **80 MHz counter**, **12.5 ns ticks**, delivered on a **50 ns grid**. Requires N30-specific capture routing and calibration; unconfigured builds retain the **20 MHz** backend. |
| LoRa | Passive **wire 3 / schedule 8**, fixed **922.4 MHz**, SF11/BW500 kHz/CR4/8 with SX1262 boosted RX gain, discovering authenticated field transmitters. Independent **80 MHz MCPWM group0** HeaderValid capture/model. |
| Functional fallback | **RC9** direct-client UTC. The BLE100 relay profile can also publish time from its own authenticated passive LoRa input. RC9 has unknown transport and precision bounds. |
| Time zone | Clock and savers retain the latest learned authenticated BLE/LoRa time-zone offset in RAM until reboot. New metadata updates it. Timing diagnostics remain UTC. |
| Power and console | GPIO0 page/menu controls and bounded deep-sleep request. UART diagnostic console, not a T096 USB timing source. |

## Get started

1. Verify the factory MAC, board revision, wiring and display rotation.
   Follow [group setup](../../docs/GETTING_STARTED.md) for enrollment and a
   compatible T096 grandmaster or relay.
2. Use the [P1 procedure](../../docs/firmware-setup.md#w12-and-n30-on-existing-p1-storage)
   for a matching OTA layout. For device-bound profiles and both portrait
   previews, follow the [build guide](../../docs/n30/build.md).
3. Verify recovery before an app-only update and check readback afterward.
   Confirm the selected parent and fresh timing before reading RMS.
4. For passive LoRa, match the T096 transmitter’s profile. N30 only listens.

## Timing and recovery

The dial prefers BLE, then direct LoRa (**LOR**), then RC9 on compatible
builds. During a grandmaster change, **HOLD** can show a local estimate
for up to 30 seconds after the last observation.

When a fresh authenticated BLE correction arrives, the dial follows it
immediately. A dip in precision quality alone does not switch to LoRa.
The padlock shows relative lock separately.

**TX** indicates the relay is ready to send. It cannot confirm a downstream
receiver got the packet. **R** means relay-only upstream selection.

LoRa **AUTO** and **KEEP ON** listen even while BLE works. **KEEP OFF**
stops reception. Restarting restores **AUTO**. See
[receiver recovery](../../docs/n30/dual-timing-state-machines.md#receiver-timing-limits)
for parent selection, correction age and reconnect behavior.

## Screens and controls

Tap GPIO0 to cycle **Clock → BLE + LoRa → Precision → LoRa**. A tap
on the screensaver wakes the display. Hold **2 seconds** to open the
menu, then release. Tap to move and hold again to apply a setting.

| Menu row | Action |
| --- | --- |
| UPSTR AUTO / UPSTR RLY | Choose automatic or relay-only reception while BLE is on. |
| POWER OFF | Shut down after releasing the button. |
| BLE RX OFF / ON | Stop or restart BLE without changing LoRa settings. |
| LoRa RX OFF / ON | Override reception on equipped builds. Use `lora auto` or reboot to restore AUTO. |
| EXIT | Return to the previous page. The menu also closes after 5 seconds idle. |

With BLE off, only fresh LoRa can supply time. Turning BLE back on
requires fresh admission. **REQUESTED** means the device accepted a
setting. Check the source label to confirm reception.

Release the button after choosing **Power Off**. The radio and display
must stop before deep sleep. Press again to restart.

## Precision and limits

Signal bars show the parent’s signal strength and expire after two seconds
without a packet. **Precision** follows the source on the dial. For BLE it
shows the path, RMS, relative drift and lock duration. For **LOR** it shows
the transmitter and root. **PRED RMS** summarizes the last eight available
prediction errors.

LoRa can show an estimate during acquisition or signal loss. Check the
pair age and metadata age. The assumed 99.328 ms LoRa delay has no
independent calibration. Neither a low prediction error nor a fine counter
establishes absolute UTC accuracy.

[Relative pulse measurements](../../evidence/s3/2026-10-22-fine/README.md) ·
[Calibration and diagnostics](../../docs/n30/build.md) ·
[Source provenance](../../docs/n30/source-provenance.json) · [Notices](NOTICE.md)

Copyright (c) 2026 Jonathan Yantis. Original documentation: [MIT](../../LICENSE).
Preserved dependency notices apply.
