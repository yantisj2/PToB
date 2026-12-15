# PToB Time Card · HT1

A GNSS-backed BLE grandmaster and relay clock for the **Heltec Mesh Node T1**.
The 160 × 80 landscape display puts the time, source, and reception at a glance.

[Group setup](../../docs/GETTING_STARTED.md) ·
[Build HT1](../../docs/ht1/build.md) ·
[Controls and screens](../../docs/ht1/operation.md#controls-and-screens) ·
[Troubleshoot timing](../../docs/t096/diagnostics.md#events-and-interpretation) ·
[Shared firmware changelog](../t096/CHANGELOG.md)

![Time Card in Grandmaster mode with a digital clock, analog dial, and PPS lamp](../../docs/ht1/images/grandmaster.png)

*Firmware preview with illustrative readings.*

## Get started

1. Set up [private enrollment and a shared registry](../../docs/GETTING_STARTED.md#2-create-private-enrollment-and-a-shared-map), then follow the [HT1 device-bound build guide](../../docs/ht1/build.md#device-bound-review).
2. Hold a front button for 2.5 seconds to open the menu and choose **GM** or **RC**.
3. Check source and PPS on **Precision**. In RC mode, check the BLE parent on **Clock**.

| Mode | What it does |
| --- | --- |
| **GM · Grandmaster** | Serves BLE time from qualified GNSS PPS. [GM7 roles and operation](../../docs/t096/gm-operations.md) |
| **RC · Relay clock** | Follows and can relay authenticated BLE time, with USB export and passive LoRa display fallback. [RC parent selection](../../docs/ht1/operation.md#mobile-rc-selection) · [USB timing contract](../../clients/macos/usb/README.md) · [LoRa timing](../../docs/t096/lora-protocol.md) |

### GM startup and recovery

HT1 surveys BLE channel energy during cold acquisition. Initial qualification
takes 60 continuous healthy seconds. After physical admission the same GM
can requalify in 15 healthy seconds if its timing context is intact. A ready
HOT standby skips the survey on takeover. See [GM operation](../../docs/t096/gm-operations.md)
for the separate election and source checks.

### When RC can serve time

RC advertises to clients only after eight one-second samples average at
least 90% usable time. Service also requires a live authenticated parent,
a valid fit and a continuously tracking PLL. Accumulated correction age must
stay below 250 ms, except on an HT1 receiving through exactly one admitted
relay, where the limit is 300 ms. Fresh corrections take effect immediately.
The limit includes upstream age and cannot extend source or admission expiry. A relay must show a rooted path before selection.
An idle relay can start its timing train on demand.

An RC receiving through two or more relays can show an estimated clock labeled
**EST** while its continuous clock map and authenticated source and parent
permission are current. The accumulated correction age must stay below 750 ms.
This display mode has no known UTC accuracy bound. BLE relay and USB timing
continue to use the precision requirements above.

A held clock can still drive the display. During an outage, an existing BLE
train may carry packets with zero corrections while clients wait for recovery.
Neither the display nor the train alone establishes timing authority. A lock
does not establish an absolute UTC error bound.

## On the card

Tap to cycle the screens. The clock and analog saver show reception bars
beside the dial when following a source. The four-segment battery meter sits
in the top-right corner of the regular headers. BLE Proximity shows the card’s
role. In RC it adds the timing parent, up to four observed timing devices, and
the selected stream’s RSSI and packet loss. System shows UTC and the current
timing path, with the most recent loss and its diagnostic counters.
[Controls and screens](../../docs/ht1/operation.md#controls-and-screens) ·
[HT1 USB status and controls](../../docs/ht1/build.md#exact-device-usb-controls)

![Active GM status with the HOT lamp lit beside Precision showing HOT PEER SELECTED](../../docs/ht1/images/diagnostics.png)

## BLE proximity and LoRa minimap

| BLE proximity | Optional LoRa minimap |
| --- | --- |
| <img src="../../docs/ht1/images/proximity.png" width="320" alt="HT1 receiving directly from TC-03 as RC1, with nearby devices, RSSI and packet loss"> | <img src="../../docs/ht1/images/minimap.png" width="320" alt="Fictional minimap with a river, a TX diamond and a cyan receiver marker"> |
| Illustrative RC role, timing parent, nearby devices and stream reception. | Fictional terrain and positions show the transmitter, receiver fix and LoRa reception. |

[Create a private map](../../docs/ht1/minimap.md#ask-an-agent-to-make-a-private-map)

[Shared T096 timing implementation](../../docs/t096/gm7-implementation.md) ·
[Screenshot reproduction](../../docs/ht1/minimap.md#reproduce-the-readme-screenshots)

Copyright (c) 2026 Jonathan Yantis. [MIT](../../LICENSE).
