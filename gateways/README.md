# Timing gateways

Copyright (c) 2026 Jonathan Yantis. MIT.

Gateways connect PToB timing to host clocks and conventional network services.
Each target defines its clock owners, physical event association, source validity,
provisioning and evidence limits.

| Target | Implemented input and output | Guide |
| --- | --- | --- |
| [Raspberry Pi 5](pi5/README.md) | B504e M-HAT hardware PPS → chrony → NTP; Wi-Fi software PTP and guarded Ethernet PHC/PTP preparation | [Setup](../docs/pi5/setup.md) · [Monitor](pi5/dashboard/README.md) |
| [Raspberry Pi 5 + Hacker Gadgets GPS HAT](pi5/gnss/README.md) | Standalone GPS UART + GPIO PPS → chrony NTP and guarded Ethernet PTP bench | [Image build and validation](pi5/gnss/README.md) |

The [Linux USB/SOF shadow observer](pi5/usb/README.md) records diagnostic data
from a T096 RC alongside the M-HAT/GPIO path. See the [bridge plan](../docs/pi5/bridge-work.md) for USB clock discipline.
The [experimental reverse path](../docs/pi5/reverse.md) prepares a GPS-fed M-HAT
grandmaster. Each on-air session requires local USB authorization. See the
[research catalogue](../papers/README.md) for the scope of the measured results.
