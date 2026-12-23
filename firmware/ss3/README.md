# StickS3 · mesh health and relay diagnostics

The **M5Stack StickS3 (K150)** starts as a receiver after P4 enrollment.
Device-bound builds start in passive **Time Diagnostics (TD)**. You can
survey nearby clocks and GNSS quality in TD and switch back to RC. For PToB 1.0
Standard BLE, build with `--standard-ble` to receive through RC2 without
estimated transmit timing. Deeper routes require a receiver with RQ9 admission support.

[Build and set up](../../docs/ss3/build.md) ·
[Group setup](../../docs/GETTING_STARTED.md) ·
[Development history](../../CHANGELOG.md)

<a href="../../docs/images/ss3-health-preview.png"><img src="../../docs/images/ss3-health-preview.png" width="135" alt="StickS3 illustrative network-health screen with delivery, signal and source status"></a>
<a href="../../docs/images/ss3-epoch-preview.png"><img src="../../docs/images/ss3-epoch-preview.png" width="135" alt="StickS3 Epoch preview with signed mesh birth UTC, estimated elapsed time and separate local uptime"></a>
<a href="../../docs/images/ss3-reference-preview.png"><img src="../../docs/images/ss3-reference-preview.png" width="135" alt="StickS3 Reference preview with reported fix, PPS, satellites, HDOP and election quality"></a>

*Production-renderer previews with illustrative inputs; the health image uses
an earlier layout. These are not hardware captures or accuracy measurements.
[Image provenance](../../docs/images/README.md) ·
[Epoch/Reference preview identities](../../docs/images/ss3-diagnostics-provenance.json).*

## Capabilities and specifications

| Area | Current configuration |
| --- | --- |
| Hardware | M5Stack StickS3 **K150**, ESP32-S3; **8 MiB flash** build configuration and PSRAM-backed LCD storage. |
| Display | **135 × 240** portrait color LCD with main/side-button navigation. |
| Profiles | **RC at BLE100** and passive TD startup. The default build includes experimental relay TX with unknown bounds. No GM or local election. |
| Diagnostics | Nine TD pages: receiver/relay health, stream quality, RF, sample detail, source health, epoch and reference. |
| Management wire | Receive-only **GM7 revision 4 with TZ** plus legacy GS/GD1/GD2. The selected codec is fixed by [provenance](contracts/gm7_diagnostics_provenance.json). |
| Reference inputs | Remote GM reports only. No local GNSS, external PPS, LoRa, Wi-Fi or PTS service. |
| USB | Diagnostic CDC console; not the T096 UTS1 timing interface required by the macOS client. |

The receiver uses fresh [time-zone data](../../protocol/time-zone-v1/README.md)
from its parent and returns to UTC when that data expires. Diagnostic pages
always use UTC.

## Get started

1. Follow the [K150 build guide](../../docs/ss3/build.md) for dependencies,
   offline checks and the installation procedure. Verify the factory ID
   against the [registry](../../registry/README.md). Keep enrolled images private.
2. Use **Time Diagnostics** to check reception and the age of nearby reports.
3. To receive time, hold the main button on **Health** for **1.5 s**.
   Check the selected parent and lock after the receiver authenticates.

## Screens and controls

A side-button press or main-button tap advances the page. TD provides:

| Page | What it shows |
| --- | --- |
| Health | Delivery, signal and source-permission summary; a held LCD view never extends permission. |
| Stream Quality | Timing-stream diagnostics and selectable chart views. |
| Relay Test | Four strongest observed relays by fresh smoothed RSSI; expired entries leave the list. |
| RF Health | Radio reception and signal diagnostics. |
| Sample Detail | Received sample detail for diagnosis. |
| Source Health | Reported source and observed GM/HOT state. |
| Epoch | Signed mesh birth UTC date/time, elapsed estimate, original report freshness and separate local uptime. |
| Reference | Reported GM fix, PPS, qualification, satellites, HDOP and election quality. |
| Time Zone | Signed GM zone ID, offset in minutes, remaining lease, accepted reports and rejected management packets; explicit unknown/expired fallback. |

Hold the main button for **1.5 s** on Health to leave TD for Relay Client.
On the receiver's front page, subsequent holds cycle **Relay Client → Relay Only
→ Time Diagnostics**. In TD, the same hold on Stream Quality changes chart view;
on Relay Test it toggles the test request when a fresh relay is available.
Other TD pages have no hold action. Receiver mode has clock/system pages.

A startup-held button or overlapping main/side press is suppressed until release.
The hardware power-button configuration is preserved; these navigation gestures
do not request a firmware sleep operation.

## Understand freshness and timing

- **ELAPSED EST** estimates mesh age from a signed announcement. In passive
  mode it does not mean the StickS3 has synchronized its clock.
- **LIVE / LAST** refers to the original report deadline. A brief display
  hold cannot renew a stale report.
- **Reference** shows the grandmaster’s measurements. StickS3 has no local
  GNSS receiver. HOT status alone cannot confirm continuous standby readiness.

Estimated relay transmission time and absolute UTC accuracy remain unverified.
See the [build guide](../../docs/ss3/build.md) for profile compatibility and
[notices](NOTICE.md) for dependencies.

Copyright (c) 2026 Jonathan Yantis. Original documentation: [MIT](../../LICENSE).
Preserved dependency notices apply.
