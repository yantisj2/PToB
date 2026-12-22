# PToB Time Card · HT1

[Install and configure the firmware](../../docs/firmware-setup.md)

A GNSS-backed BLE grandmaster and relay clock for the **Heltec Mesh Node T1**.
The display shows time, source and reception in 160 × 80 landscape or
80 × 160 portrait. Hold the card upright with USB on the right or left for
one second to enter portrait.

[Group setup](../../docs/GETTING_STARTED.md) ·
[Build HT1](../../docs/ht1/build.md) ·
[Controls and screens](../../docs/ht1/operation.md#controls-and-screens) ·
[Troubleshoot timing](../../docs/t096/diagnostics.md#events-and-interpretation)

![Time Card in Grandmaster mode with a digital clock, analog dial, and PPS lamp](../../docs/ht1/images/grandmaster.png)

*Firmware preview with illustrative readings.*

## Get started

1. Set up [private enrollment and a shared registry](../../docs/GETTING_STARTED.md#2-create-private-enrollment-and-a-shared-map), then follow the [HT1 device-bound build guide](../../docs/ht1/build.md#device-bound-review).
2. Hold a front button for 3 seconds to open the menu. Tap to advance and hold for 1.5 seconds to select **GM**, **RC** or [settings](../../docs/ht1/operation.md#controls-and-screens).
3. Check source and PPS on **Precision**. In RC mode, check the BLE parent on **Clock**.

| Mode | What it does |
| --- | --- |
| **GM · Grandmaster** | Serves BLE time from qualified GNSS PPS. [GM7 roles and operation](../../docs/t096/gm-operations.md) |
| **RC · Relay clock** | Follows and can relay authenticated BLE time, with USB export and passive LoRa display fallback. [RC parent selection](../../docs/ht1/operation.md#mobile-rc-selection) · [USB timing contract](../../clients/macos/usb/README.md) · [LoRa timing](../../docs/t096/lora-protocol.md) |

The card remembers the mode, BLE reception and minimum hop, LoRa mode,
timezone, GNSS power, white LED timing source and both display timers across
power cycles. Settings offers automatic local time, 119 named zones with
seasonal rules, and fixed whole-hour offsets from UTC−12 to UTC+12. The default screensaver and panel-off delays are
5 and 15 minutes from the last interaction.

### When RC can serve time

RC advertises to clients only after eight one-second samples average at
least 90% usable time. Service also requires a live authenticated parent,
a valid fit and a continuously tracking PLL. An established RC3 path can
keep its qualification through a brief interruption if its last 16 complete
samples average at least 90% and its last eight stay at or above 75%.
This history cannot authorize output while any live timing check fails.

Direct acquisition requires corrections younger than **250 ms**. Once
direct continuity qualifies, the limit is **375 ms**. A route through one
admitted relay (RC2) uses **500 ms** and a route through two relays (RC3)
uses **625 ms**, including time already spent upstream. Each relay forwards the
actual age. A missed packet cannot restart the clock or extend a source or
session deadline. An empty relay packet withdraws precision service. Loss
of tracking or a failed usability window also ends continuity. Fresh
corrections take effect immediately.

A relay must show a rooted path before selection.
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

Tap to cycle the screens. Shadow PPS stays visible at full brightness until
you leave the page. The clock and analog saver show reception bars
beside the dial when following a source. The four-segment battery meter sits
in the top-right corner of the regular headers and in the lower-right
footer on the portrait clock. BLE Proximity shows the card’s
role. In RC it adds the timing parent, up to four observed timing devices, and
the selected stream’s RSSI and packet loss. Stability shows UTC and the current
timing path, with the most recent loss and its diagnostic counters.
[Controls and screens](../../docs/ht1/operation.md#controls-and-screens) ·
[HT1 USB status and controls](../../docs/ht1/build.md#exact-device-usb-controls)

![Active GM status with the HOT lamp lit beside Precision showing HOT PEER SELECTED](../../docs/ht1/images/diagnostics.png)

## BLE proximity and LoRa minimap

| BLE proximity | Optional LoRa minimap |
| --- | --- |
| <img src="../../docs/ht1/images/proximity.png" width="320" alt="HT1 receiving directly from TC-03 as RC1, with nearby devices, RSSI and packet loss"> | <img src="../../docs/ht1/images/minimap.png" width="320" alt="Fictional minimap with a river, a TX diamond and a cyan receiver heading arrow"> |
| Illustrative RC role, timing parent, nearby devices and stream reception. | Fictional terrain and positions show the transmitter, receiver fix, magnetic heading and LoRa reception. |

[Create a private map](../../docs/ht1/minimap.md#ask-an-agent-to-make-a-private-map)

[Shared T096 timing implementation](../../docs/t096/gm7-implementation.md) ·
[Screenshot reproduction](../../docs/ht1/minimap.md#reproduce-the-readme-screenshots)

Copyright (c) 2026 Jonathan Yantis. [MIT](../../LICENSE).
