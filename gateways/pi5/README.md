# Raspberry Pi 5 timing gateway

Copyright (c) 2026 Jonathan Yantis. MIT.

An experimental BLE → hardware PPS → chrony → NTP/PTP bridge for a regular
Raspberry Pi 5 Model B running Raspberry Pi OS arm64. A Particle B504e/nRF52840
M-HAT receives authenticated PToB timing, generates hardware-timer PPS through
the HAT bus, and exports UART diagnostics. The Pi's internal Bluetooth stack
is not the implemented precision timing input.

The [switchable bridge](../../docs/pi5/reverse.md) also supports GPS Ethernet
input, local GM preparation and separately authorized finite or supervised GM operation. The receiver
and preparation roles use the same installed image with a fresh M-HAT boot.
Live GM delivery remains experimental.

For a GPS source with its own SD-card image and no mesh dependency, see the
[Pi 5 standalone GPS timing reference](gnss/README.md).

**[Setup guide](../../docs/pi5/setup.md)** ·
**[Monitoring website](dashboard/README.md)** ·
**[Scripts](tools/README.md)** ·
**[Linux USB shadow observer](usb/README.md)** ·
**[RP1 PIO PPS shadow capture](pio/README.md)** ·
**[Measurement results](../../evidence/pi5/2026-11-02/README.md)**

## Current path and limits

| Stage | Implementation |
| --- | --- |
| BLE reception | [M-HAT native RC firmware](../../firmware/mhat/README.md); local discovery and fresh authenticated admission |
| PPS | nRF TIMER/PPI/GPIOTE one-shot → D2/RTS → Pi GPIO16, physical pin 36 |
| Diagnostics | HAT TX/RX → Pi header UART `/dev/ttyAMA0`, 115200 8N1 without flow control |
| System clock | Chrony: PPS phase and NTP coarse UTC; one clock writer |
| NTP | Chrony serves the disciplined Pi system clock |
| Wi-Fi PTP | PTPd, software timestamps, domain 24, application-specific timescale |
| Ethernet PTP | Guarded system → PHC transfer, fixed server on a dedicated L2/E2E domain 24 link, bounded GPIO16 continuity |
| Monitoring | Read-only Python API, plain HTML/JavaScript charts and bounded local history |
| USB/SOF diagnostics | Experimental T096 RC observer with offline replay. The M-HAT PPS path remains the chrony input. |
| PIO PPS diagnostics | Experimental input-only RP1 PIO capture of the same PPS with offline replay. It sets no clock. |

The [Ethernet server](../../docs/pi5/clock-chain.md#gpio16-continuity)
needs live timing to start. Once qualified, it can continue through eligible
RF gaps for less than 30 seconds from the last live report. The Pi uses
Linux interrupt timestamps for GPIO pulses. Neither chrony’s RMS estimate
nor GPIO phase establishes absolute UTC accuracy.

## Prepare and operate

Follow the separate **[setup guide](../../docs/pi5/setup.md)** for SD/OS setup,
verified SSH host pins, the private connection profile, exact HAT enrollment,
build/recovery prerequisites, header wiring, service installation and reboot
checks. No OS image, key, network password or enrolled firmware is distributed.

Run workstation helpers from the repository root. The private profile defaults
to `~/.config/ptob/pi5.json`, with SSH keys and host pins outside Git.
`remote.py` verifies the pinned host key, Pi model, factory serial and enrolled
image before executing a payload. Raw reports remain in ignored `artifacts/`.

```sh
python3 gateways/pi5/tools/remote.py inventory
python3 gateways/pi5/tools/remote.py timing-status
```

Install/update commands, including full dashboard reinstallation, restart owned
services. Use the setup guide and [script map](tools/README.md); never run them
during a measurement window. `clock-install` is the narrower Ethernet-chain
update for an already configured gateway. Build and flash M-HAT firmware through
its separate exact-device guide, preserving recovery and protected regions.

The monitor distinguishes the current grandmaster from the immediate BLE
parent. **Holdover** indicates that PPS has stopped. Check Ethernet readiness
separately in the [clock status guide](../../docs/pi5/clock-chain.md).

## Monitoring

![Generic timing dashboard with illustrative data](dashboard/images/overview.jpg)

Illustrative screenshot of gateway diagnostics using synthetic source identities
and values. The live front page focuses on the paired comparison.
The [monitoring README](dashboard/README.md) includes charts, exports, API details
and a local preview. The device web server binds only to loopback. Access it
through an operator-owned SSH forward or private VPN/HTTPS setup; no lab address,
tailnet identity or credential is included here.

## Offline verification

```sh
python3 -B -m unittest discover -s gateways/pi5/tests -v
python3 -B -m unittest discover -s gateways/pi5/dashboard/tests -v
node gateways/pi5/dashboard/tests/source_ui_test.cjs
node gateways/pi5/dashboard/tests/chart_ui_test.cjs
node gateways/pi5/dashboard/tests/output_ui_test.cjs
python3 -B -m unittest gateways.pi5.usb.test_shadow gateways.pi5.usb.test_reporting_gate
python3 -B -m unittest gateways.pi5.pio.test_pio
```

See the [USB observer checks](usb/README.md#offline-verification) and
[PIO capture checks](pio/README.md#offline-verification) for the native
host tests and the [paper reproduction instructions](../../tools/README.md) for
the archived publication checks. The [bridge experiment plan](../../docs/pi5/bridge-work.md)
covers the remaining hardware checks, including independent USB event
association, Ethernet output and independent validation of reverse PTP ingress.

Original target code and ordinary documentation use MIT. Separately acquired
Raspberry Pi OS, Debian, Linux, BlueZ, chrony, linuxptp, PTPd, Tailscale and
Particle tools retain their terms. See [notices](NOTICE.md) and
[licensing](../../LICENSING.md). Paper, original scientific figures and selected
measurement datasets use CC BY 4.0, credited to Jonathan Yantis.
