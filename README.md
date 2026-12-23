# PToB — Precision Time over BLE

PToB synchronizes clocks over Bluetooth Low Energy (BLE). We measured
**62.5 ns RMS relative phase error** across two BLE hops in a
[calibrated T096 test](evidence/v14/2026-10-12/README.md), with 436 usable
readings out of 602 expected pulses.

With a shared clock, sensors can timestamp events as they happen. You can
reconstruct the sequence even if the data arrives out of order. Only the
reference clock needs a GPS receiver.

This repository includes mesh firmware, a macOS USB client, Raspberry Pi
gateways and the data behind our results.

**[Get started](#get-started)** · [Research and results](#research-and-results) ·
[Hardware guide](https://ptob.dev/hardware/) · [ptob.dev](https://ptob.dev)

## Protocol

[PToB v1.0](protocol/standard-ble/README.md) defines the Standard BLE wire
format. Clocks broadcast timing 16 times a second. Relays preserve the
original source and expiry time. In the [flasher](https://ptob.dev/flasher/),
**v1** marks compatibility. Each board has its own firmware version.

[Packet explorer](https://ptob.dev/packet-explorer/) · [Changelog](CHANGELOG.md)

## Research and results

Both T096 and ESP32-S3 receivers tracked a local reference pulse with
sub-microsecond RMS error. The [ESP32-S3 test](evidence/s3/2026-10-22-fine/README.md)
measured 166.6 ns RMS on 657 of 660 pulses. [Longer relay chains](evidence/ble-relays/2026-12-04/README.md)
showed gaps in service. Absolute UTC accuracy remains unverified.

[Research library](https://ptob.dev/research/#paper-library) ·
[Measurement results](https://ptob.dev/research/#measurements) ·
[Paper sources](papers/README.md) · [Evidence index](evidence/README.md)

## Get started

[Install and configure the firmware](docs/firmware-setup.md) for your board,
then [set up a mesh](docs/GETTING_STARTED.md).

Start with a reference clock (grandmaster) and a receiver in direct radio
range. Add a relay to reach more devices.

| Device or client | Role |
| --- | --- |
| [Heltec T096](firmware/t096/README.md) | Grandmaster, relay or USB time source |
| [Heltec Mesh Node T1](firmware/ht1/README.md) | PToB Time Card, grandmaster or relay |
| [Heltec WiFi LoRa 32 V4](firmware/hv4/README.md) | BLE receiver or experimental grandmaster with an L76K module |
| [Meshnology W12](firmware/w12/README.md) | BLE receiver with an experimental relay option |
| [Meshnology N30](firmware/n30/README.md) | Experimental BLE receiver with optional LoRa on separate builds |
| [M5Stack StickS3](firmware/ss3/README.md) | BLE receiver and network diagnostics |
| [M5Stack CoreS3-SE](firmware/corese/README.md) | Receiver and mesh diagnostics |
| [LILYGO T-Watch Ultra](firmware/twatch/README.md) | BLE watch with LoRa fallback |
| [macOS](clients/macos/README.md) | USB time client and chrony bridge |
| [Raspberry Pi 5 + M-HAT](gateways/pi5/README.md) | Experimental NTP/PTP gateway or [GPS-fed grandmaster](docs/pi5/reverse.md) |
| [Raspberry Pi 5 + Hacker Gadgets GPS HAT](gateways/pi5/gnss/README.md) | Standalone GPS time reference |

## See the clocks

Select a screen to open its device guide. These previews use illustrative readings.

[<img src="docs/ht1/images/grandmaster.png" width="320" alt="HT1 Time Card in GM mode">](firmware/ht1/README.md)
[<img src="docs/hv4/gm-active.png" width="320" alt="HV4 active GNSS grandmaster on the 128 × 64 OLED">](firmware/hv4/README.md)

[<img src="docs/images/t096-rc-preview.png" width="120" alt="T096 preview with digital time, analog dial and BLE source status">](firmware/t096/README.md)
[<img src="docs/images/w12-clock-preview.png" width="120" alt="W12 portrait clock with time, dial and reception indicators">](firmware/w12/README.md)
[<img src="docs/images/ss3-health-preview.png" width="135" alt="StickS3 preview with network delivery, signal and source health">](firmware/ss3/README.md)
[<img src="docs/images/n30-clock-preview.png" width="120" alt="N30 portrait OLED clock dashboard with UTC, analog dial and BLE source">](firmware/n30/README.md)
[<img src="docs/twatch/images/shadow.png" width="196" alt="T-Watch Shadow preview with satellite reception, PPS and signed mean and P99 error">](firmware/twatch/README.md#shadow-pps)

## Bring your own target

Run the [clock fundamentals example](firmware/examples/esp32-ref/00_clock_fundamentals/README.md)
on your computer without hardware. The [ESP32-S3 examples](firmware/examples/esp32-ref/README.md)
show how to track a wireless clock. For another board, see the
[porting guide](docs/PORTING.md).

## Credits and licensing

By **Jonathan Yantis**, with [acknowledged assistance](CREDITS.md).
Original code and documentation use the [MIT license](LICENSE).
Papers, figures and original evidence datasets use CC BY 4.0.
See [licensing and attribution](LICENSING.md) for third-party terms.
