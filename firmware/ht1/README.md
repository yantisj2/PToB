# PToB Time Card · HT1

A GNSS-backed BLE grandmaster and relay clock for the **Heltec Mesh Node T1**.
The 160 × 80 landscape display puts the time, source, and reception at a glance.

[Group setup](../../docs/GETTING_STARTED.md) ·
[Build HT1](../../docs/ht1/build.md) ·
[Controls and screens](../../docs/ht1/operation.md#controls-and-screens) ·
[Troubleshoot timing](../../docs/t096/diagnostics.md#events-and-interpretation)

![Time Card in Grandmaster mode with a digital clock, analog dial, and PPS lamp](../../docs/ht1/images/grandmaster.png)

*Firmware preview with illustrative readings.*

## Get started

1. Set up [private enrollment and a shared registry](../../docs/GETTING_STARTED.md#2-create-private-enrollment-and-a-shared-map), then follow the [HT1 device-bound build guide](../../docs/ht1/build.md#device-bound-review).
2. Hold a front button for two seconds to open the menu and choose **GM** or **RC**.
3. Check source and PPS on **Precision**. In RC mode, check the BLE parent on **Clock**.

| Mode | What it does |
| --- | --- |
| **GM · Grandmaster** | Serves BLE time from qualified GNSS PPS. [GM7 roles and operation](../../docs/t096/gm-operations.md) |
| **RC · Relay clock** | Follows and can relay authenticated BLE time, with USB export and passive LoRa display fallback. [RC parent selection](../../docs/ht1/operation.md#mobile-rc-selection) · [USB timing contract](../../clients/macos/usb/README.md) · [LoRa timing](../../docs/t096/lora-protocol.md) |

## On the card

Tap to cycle the screens. Clock shows BLE reception bars with LoRa signal
strength as a fallback. [HT1 USB status and controls](../../docs/ht1/build.md#exact-device-usb-controls)

![Time Card BLE and system indicators beside the grandmaster precision screen](../../docs/ht1/images/diagnostics.png)

## Optional minimap

The map shows the transmitter, the card’s fresh local fix, and LoRa reception.
This **DEMO** uses fictional terrain and positions. [Have an agent create a private map](../../docs/ht1/minimap.md#ask-an-agent-to-make-a-private-map)

![Fictional HT1 minimap with a river, a sample TX diamond, and a cyan receiver marker](../../docs/ht1/images/minimap.png)

[Shared T096 timing implementation](../../docs/t096/gm7-implementation.md) ·
[Screenshot reproduction](../../docs/ht1/minimap.md#reproduce-the-readme-screenshots)

Copyright (c) 2026 Jonathan Yantis. [MIT](../../LICENSE).
