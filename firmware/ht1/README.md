# PToB Time Card · HT1

A GNSS-backed BLE grandmaster and relay clock for the **Heltec Mesh Node T1**.
The display shows time, source and reception in 160 × 80 landscape or
80 × 160 portrait. Hold the card upright with USB on the right or left for
one second to enter portrait.

[Install and configure the firmware](../../docs/firmware-setup.md) ·
[Group setup](../../docs/GETTING_STARTED.md) ·
[Build HT1](../../docs/ht1/build.md) ·
[Controls and screens](../../docs/ht1/operation.md#controls-and-screens) ·
[Troubleshoot timing](../../docs/t096/diagnostics.md#events-and-interpretation)

![Time Card in Grandmaster mode with a digital clock, analog dial, and PPS lamp](../../docs/ht1/images/grandmaster.png)

*Firmware preview with illustrative readings.*

## Get started

1. [PToB 1.0 common GM/RC](../../docs/ht1/build.md) uses [USB](../../tools/ptobctl/README.md)
   for enrollment and names. The enrolled role is the default until you save a mode from the menu.
2. Hold a front button for 3 seconds to open the menu. Tap to advance and hold for 1.5 seconds to select **GM**, **RC** or [settings](../../docs/ht1/operation.md#controls-and-screens).
3. Check source and PPS on **Precision**. In RC mode, check the BLE parent on **Clock**.

| Mode | What it does |
| --- | --- |
| **GM · Grandmaster** | Serves BLE time from qualified GNSS PPS. [GM7 roles and operation](../../docs/t096/gm-operations.md) |
| **RC · Relay clock** | Follows and can relay authenticated BLE time, with USB export and passive LoRa display fallback. [RC parent selection](../../docs/ht1/operation.md#mobile-rc-selection) · [USB timing contract](../../clients/macos/usb/README.md) · [LoRa timing](../../docs/t096/lora-protocol.md) |

USB mode changes last until restart. The card remembers the menu selection, BLE reception and minimum hop, LoRa mode,
timezone, GNSS power, white LED timing source and both display timers across
power cycles. Settings offers automatic local time, 119 named zones with
seasonal rules, and fixed whole-hour offsets from UTC−12 to UTC+12. The default screensaver and panel-off delays are
5 and 15 minutes from the last interaction.

### When RC can serve time

The card needs an authenticated parent, a stable clock fit and at least
90% usable time across eight one-second samples. **EST** or a held time
can remain visible after precision output stops. Check **Precision** and
the [relay timing limits](../../docs/ht1/operation.md#relay-timing-limits)
before using USB or downstream BLE time.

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

[Create a private map](../../docs/ht1/minimap.md)

[Shared T096 timing implementation](../../docs/t096/gm7-implementation.md) ·
[Screenshot reproduction](../../docs/ht1/minimap.md#reproduce-the-readme-screenshots)

Copyright (c) 2026 Jonathan Yantis. [MIT](../../LICENSE).
