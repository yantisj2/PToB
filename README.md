# PToB — Precision Time over BLE

**Protocol v1.0RC1** · [Standard BLE contract](protocol/standard-ble/README.md) · [Install and configure firmware](docs/firmware-setup.md)

The protocol stays at 1.0 until the wire format changes. Each firmware
target keeps its own version.

The [PToB 1.0 Standard BLE proposal](papers/ptob-1-standard-ble-proposal.pdf)
uses 16 Hz timing on SID 12. Relays preserve source identity and expiry.
An [earlier one-relay study](papers/ptob-boundary-clocks.pdf) measured
62.5 ns RMS relative phase on 436 usable pulse edges across 602 nominal
opportunities. Current firmware qualification remains separate.

**Latest research** · [When Is a BLE Timing Correction Too Late?](papers/ble-correction-age/when-is-a-ble-timing-correction-too-late.pdf)
examines how to schedule follow-ups for quartz clocks on lossy links.
[Review the measurements and reproduce the analysis](papers/ble-correction-age/README.md).

[ptob.dev](https://ptob.dev) · [Research papers](https://ptob.dev/research/) ·
[Hardware guide](https://ptob.dev/hardware/) · [Packet explorer](https://ptob.dev/packet-explorer/)

**Start with the main paper: [PToB Viability: Rooted BLE Timing Meshes for
Heterogeneous Edge Networks](https://ptob.dev/research/ble-timing-mesh-viability/)** — research
draft approved for public review, 30 October 2026. The 17-page revision brings
together the architecture, heterogeneous timing and holdover evidence, scaling limits
and proposed path to a PTP edge extension.
[LaTeX source](papers/ptob-viability-preprint.tex),
[publication approval](papers/editions/viability-2026-10-30-publication.json)
and [supporting research](papers/README.md).

**Public review draft, 26 October 2026:**
[Reducing Timing Tails and Multipath Sensitivity in an Operating BLE Precision Mesh](https://ptob.dev/research/ble-timing-tails-multipath/)
reviews timing mechanisms and proposes practical placement, channel, workload
and recovery tests. [Source, supplement and verification](papers/ble-tail-multipath/README.md)
accompany the nine-page draft. Historical timing tails remain unexplained;
no new hardware experiment or multipath-cause attribution is claimed.

## Get started

See the [deployment guide](https://ptob.dev/deployment/) for example mesh and
host layouts. Follow the **[setup guide](docs/GETTING_STARTED.md)** to plan two
grandmasters (GMs), optional relay clocks, and a USB-connected macOS client with
chrony.
A grandmaster supplies reference time; a relay clock (RC) follows the network.
Start with the target matching your hardware:

| Target | Current role | Start here |
| --- | --- | --- |
| Heltec T096 | GM/RC mesh clock or separate DC GNSS/USB image | [T096 README](firmware/t096/README.md) |
| Heltec Mesh Node T1 | PToB Time Card with GNSS grandmaster, BLE relay and landscape display | [Time Card README](firmware/ht1/README.md) |
| Heltec WiFi LoRa 32 V4 | Landscape BLE receiver with optional SX1262 reception, L76K Shadow PPS, experimental relay and beta GNSS GM7 primary | [HV4 README](firmware/hv4/README.md) |
| Meshnology W12 | Receiver; optional experimental relay with estimated transmit timing | [W12 README](firmware/w12/README.md) |
| M5Stack StickS3 (SS3) | Standard BLE receiver or experimental estimated-TX relay | [SS3 README](firmware/ss3/README.md) |
| Meshnology N30 | Experimental Standard BLE receiver, portrait OLED. Optional LoRa on separate builds | [N30 README](firmware/n30/README.md) |
| M5Stack CoreS3-SE | Precision diagnostics instrument: receiver quality, mesh lineage and GM reference status | [CoreS3-SE README](firmware/corese/README.md) |
| LILYGO T-Watch Ultra | Digital, Instrument, Solar and Shadow PPS faces; BLE/LoRa timing and USB recovery | [T-Watch README](firmware/twatch/README.md) |
| macOS | USB time client and chrony bridge | [macOS README](clients/macos/README.md) |
| Raspberry Pi 5 + M-HAT | Experimental BLE → PPS → chrony → NTP/PTP gateway and [GPS-fed GM mode](docs/pi5/reverse.md) | [Pi 5 README](gateways/pi5/README.md) · [setup](docs/pi5/setup.md) · [monitor](gateways/pi5/dashboard/README.md) |
| Raspberry Pi 5 + Hacker Gadgets GPS HAT | Standalone GPS PPS/chrony reference and Ethernet PTP bench preparation | [Image build and setup](gateways/pi5/gnss/README.md) |

**GM7 is in beta on T096, HT1 and HV4.** Qualified nRF52840 sources take priority over ESP32-S3. The [Heltec V4 primary option](docs/hv4/build.md)
uses local GNSS and PPS for election, HOT standby and BLE time service.
Its BLE transmit timestamp is estimated. The [HT1 shadow measurements](evidence/hv4/2026-12-16/README.md)
report relative receiver phase with incomplete coverage. See [HV4 diagnostics](docs/hv4/diagnostics.md)
for source continuity and fault records.

For T096 GMs, follow the **[current GM7 guide](docs/t096/gm7-implementation.md)**
for ACTIVE/HOT/COLD behavior and compatibility. T096 supports
[location-based time zones and automatic DST](docs/t096/auto-time-zone-plan.md);
W12, N30, StickS3 and CoreS3-SE receive authenticated GM time-zone metadata;
the target guides define expiry and boot retention.
StickS3 also exposes signed TZ metadata in passive diagnostics. Check each
target's guide before pairing images. Passing direct-path windows and failed
relay availability remain
separate in the linked validation records; full certification remains open.

See the [changelog](CHANGELOG.md) for recent development updates.

**Developer preview.** Build from a clean commit. Use a common image per
T096 or HT1 board type and configure each unit over [USB](tools/ptobctl/README.md).
For W12 and N30, the Standard BLE receiver can preserve verified P1 storage.
[Deployment](docs/firmware-setup.md) covers supported layouts, device-bound
alternatives and recovery checks. Keep enrollment and device-bound images private.

Use one [group PSK](docs/security/psk.md) and [display registry](registry/README.md).
Verify [factory IDs](docs/security/identity-and-names.md) independently.
Clocks discover the local mesh and require fresh authentication when context changes.

The [offline candidate checks](tools/check_v1_candidate.py) compare common
T096 and HT1 builds with Standard BLE receivers on StickS3 and CoreS3-SE.
They exercise codecs, source selection and expiry. Validate each direction
on hardware before drawing conclusions about availability, failover or timing accuracy.
Report missing observations and failures.

## See the clocks

| [HT1 · nRF52840 grandmaster](firmware/ht1/README.md) | [HV4 · ESP32-S3 grandmaster](firmware/hv4/README.md) |
| :---: | :---: |
| [<img src="docs/ht1/images/grandmaster.png" width="320" alt="HT1 Time Card in GM mode">](firmware/ht1/README.md) | [<img src="docs/hv4/gm-active.png" width="320" alt="HV4 active GNSS grandmaster on the 128 × 64 OLED">](firmware/hv4/README.md) |

| T096 · relay clock | W12 · relay clock | StickS3 · network health | N30 · BLE + LoRa clock | T-Watch · Shadow PPS |
| :---: | :---: | :---: | :---: | :---: |
| [<img src="docs/images/t096-rc-preview.png" width="120" alt="T096 preview with digital time, analog dial and BLE source status">](firmware/t096/README.md) | [<img src="docs/images/w12-portrait.png" width="192" alt="W12 portrait clock, precision, LoRa and menu screens">](firmware/w12/README.md) | [<img src="docs/images/ss3-health-preview.png" width="135" alt="StickS3 preview with network delivery, signal and source health">](firmware/ss3/README.md) | [<img src="docs/images/n30-clock-preview.png" width="96" alt="N30 portrait OLED clock dashboard with UTC, analog dial and BLE source">](firmware/n30/README.md) | [<img src="docs/twatch/images/shadow.png" width="123" alt="T-Watch Shadow preview with satellite reception, PPS and signed mean and P99 error">](firmware/twatch/README.md#shadow-pps) |

Firmware-rendered previews with illustrative values, not live measurements.
Select a screen to open its target guide.

The T-Watch's fourth face automatically powers GNSS while visible and compares
its PPS with the eligible BLE receiver model, independently of common-clock
delivery. A tested unit uses local **+2.900 µs BLE** and
**+3.599390 ms LoRa** adjustments. The [device measurement note](docs/twatch/shadow-pps-note.md)
records residuals, coverage and finite shared-clock handover/holdover checks;
absolute UTC accuracy and the longer precision campaign remain unqualified.

The [T096 timing schematic](https://ptob.dev/hardware/t096/timing/) and
[ESP32-S3 timing schematic](https://ptob.dev/hardware/esp32-s3/timing/) show how
each platform captures radio events and builds a clock estimate. The
[N30 screen guide](https://ptob.dev/hardware/#n30-screens) covers BLE/LoRa selection
and timing quality.
The [N30/W12 recovery guide](docs/n30/dual-timing-state-machines.md) covers source
states, diagnostics and offline checks. Exact-device onboarding and hardware
qualification remain separate.

For USB timing, ChronyControl tracking and client development updates, see the
[macOS client README](clients/macos/README.md).

## Bring your own target

The **[porting guide](docs/PORTING.md)** covers BLE periodic advertising,
timestamp association, identity, enrollment and acceptance checks. Hardware
oscillator tuning and GNSS are optional; the source and timing requirements
depend on the role. Conventional clients can consume a host time service without
implementing a BLE mesh role. A general GATT time-client service remains planned.

For small teaching programs, start with **[ESP32-REF](firmware/examples/esp32-ref/README.md)**.
[Example 00](firmware/examples/esp32-ref/00_clock_fundamentals/README.md) runs
offline on your computer and introduces counter rollover, clock rate, gradual
phase correction and causal validation. [Example 01](firmware/examples/esp32-ref/01_wireless_softpll/README.md)
explores wireless SoftPLL, and [Example 02](firmware/examples/esp32-ref/02_minimal_receiver/README.md)
adds grandmaster UTC and passive BLE clock tracking to an ESP32-S3 project.
The reference examples have their own source and builds, separate from
operational W12.

## Research and review

[Research library](https://ptob.dev/research/#paper-library) ·
[Measurement results](https://ptob.dev/research/#measurements) ·
[Repository paper index](papers/README.md) · [Evidence index](evidence/README.md)

**Approved public review draft, 4 November 2026:**
[Sparse One-Way LoRa Clock Transfer: Bandwidth Experiments, Authenticated Two-Step Timing, and a Fixed-500-kHz Validation](papers/lora-sparse-timing/sparse-one-way-lora-clock-transfer.pdf)
reports the narrow/high-bandwidth and hopping experiments, wire3 timing format,
and selected 922.4 MHz / 500 kHz / SF11 / CR4/8 design in seven pages.
The complete T096 window retains all 900 future PPS observations with
269.140 ns RMS delivered-model phase after a frozen prior bench correction;
every five-second interval-age bin remains below 296 ns RMS. These are
calibrated GNSS-input/model measurements; independent output, portable UTC
and field-range accuracy remain unqualified.
[Source, selected data and reproduction](papers/lora-sparse-timing/README.md)
and the [approval record](papers/lora-sparse-timing/publication.json)
accompany the paper.

**Approved public review draft, 3 November 2026:**
[Paired Clock Time Transfer from Starlink over Wi-Fi: Causal Filtering, Drift, and GNSS-Shadow Validation](https://ptob.dev/research/starlink-wifi-timing/)
is a seven-page study of Starlink NTP combined with Wi-Fi beacon timing.
After fixed prior GNSS phase calibration, the robust hybrid measures
19.226/8.240 microseconds RMS versus 37.180/35.662 for NTP-only timing across
two runs of 900 future PPS each. These are calibrated input-phase comparisons;
portable UTC and physical output accuracy remain unqualified.
[Source, selected data and reproduction](papers/starlink-wifi-hybrid-timing/README.md)
and the [public-review approval](papers/starlink-wifi-hybrid-timing/publication.json)
accompany the draft.

**Approved public review draft, 2 November 2026:**
[A Raspberry Pi Time Server at the Edge of a BLE Timing Mesh](https://ptob.dev/research/pi5-mhat-time-gateway/)
describes the Pi 5/M-HAT PPS gateway in seven pages. Its complete final window
retains 600/600 pulses, 872 ns GPIO phase RMS, 4.809 µs absolute P99 and 7.017 µs
maximum. These are observations against the disciplined Pi clock; independent
UTC/output accuracy and Ethernet endpoint performance remain unmeasured.
[Source and reproduction](papers/pi5-mhat-gateway/README.md),
[measured results](evidence/pi5/2026-11-02/README.md) and
[approval record](papers/pi5-mhat-gateway/publication.json) accompany the draft.
The Pi target also includes a [Linux USB/SOF shadow observer](gateways/pi5/usb/README.md)
for a T096 RC. USB clock discipline and reverse external-PTP ingress remain
[future work](docs/pi5/bridge-work.md).

**Approved public review draft, 1 November 2026:**
[Trustworthy Hardware Timestamps in Zephyr](https://ptob.dev/research/zephyr-hardware-timestamps/)
examines event association, counter continuity and source publication ordering
in a seven-page implementation and prior-art study for Zephyr engineers.
[LaTeX, source records and verification](papers/zephyr-timing/README.md)
accompany the paper. Comparative hardware evaluation remains proposed.

The [architectural background](docs/V12_TO_R2.md) traces the earlier designs.
Paper editions, wire profiles and current firmware versions have separate
identities. Historical results do not qualify later builds. PToB is not an
adopted Bluetooth SIG or IEEE standard.

**Approved research draft, 30 October 2026:**
[Empirical Sub-Microsecond Holdover on BLE-Trained Software Clocks](https://ptob.dev/research/empirical-ble-holdover/)
measures how long frozen W12 clock models retain sampled error below 1 µs at
P99. Fresh BLE-only observations preserve each run's worst sampled error,
changing duration windows, failures and missing witnesses. Temperature remains
shadow-only. [Source, selected data and reproduction](papers/mcxo-holdover-duration/README.md)
accompany the approved MCXO-inspired study. Canonical LaTeX and compact,
checksummed evidence are prepared for GitHub publication.

**Public review draft, 6 November 2026.**
[Passive Precision Time over BLE: V14 Service and Profile Release Candidate](https://ptob.dev/research/v14-protocol-proposal/)
specifies G7V4 grandmaster control, GR3 root timing, RC7/profile 5 relay
timing and authenticated admission. The [edition and approval record](papers/editions/v14-rc-2026-11-06-publication.json)
identifies the reference source and the remaining physical qualification gates.

**Public review draft, 26 October 2026:**
[PToB-IPS: Toward GNSS-like Indoor Positioning with Surveyed BLE Timing Beacons](https://ptob.dev/research/indoor-positioning-ble-beacons/)
explores a local constellation of surveyed timing beacons, with aligned periodic
advertising offsets/rates and a GNSS-like position/clock solve. It quantifies
averaging, bias, finer capture clocks and motion limits for future MCU robotics
and drone PNT. [LaTeX and verification](papers/indoor-ips/README.md) and
[publication approval](papers/editions/indoor-ips-2026-10-26-publication.json)
accompany the theoretical draft; positioning and IPS implementation remain
unqualified.

**Public review draft, 22 October 2026:** [A Shared Time Base for Robotic gPTP and
TSN Systems](https://ptob.dev/research/robotics-gptp-tsn/) investigates extending
a wired robot time domain to wireless acquisition endpoints, with a proposed
PHC-to-radio bridge, ROS 2 adapters and independent validation programme.
[LaTeX source](papers/ptob-gptp-tsn-robotics-preprint.tex) and
[edition manifest](papers/editions/gptp-tsn-robotics-2026-10-22.json) preserve its
scope; gPTP interoperability, TSN conformance and physical actuation remain
unqualified.

**Follow-up research draft, 22 October 2026:** [Precision Bluetooth Timing on
ESP32-S3: Causal Clock Discipline and Hardware Event Capture](https://ptob.dev/research/esp32-s3-causal-clock-discipline/)
reports the completed 660-second experiment: **166.590 ns relative PPS RMS**
across 657 eligible and three invalid records, with zero nominal missing and
all tails retained. A separate N3-1 transfer measured **150.954 ns RMS** across
48 eligible of 64 records. The observed 49 ns internal display RMS is a
different metric; the sub-100 ns downstream target remains open.
[LaTeX source](papers/ptob-esp32s3-timing-preprint.tex),
[edition manifest](papers/editions/s3-timing-2026-10-22-fine.json) and
[selected evidence](evidence/s3/2026-10-22-fine/README.md) preserve the measured
scope, earlier failures and remaining TX-event/RX-delay validation work.

**Public review draft, 22 October 2026:** [A Shared Time Base for Bluetooth
Timecode Ecosystems](https://ptob.dev/research/bluetooth-timecode-ecosystems/) explores PToB
as a shared timing source with proposed device-specific compatibility layers.
[LaTeX source](papers/ptob-bluetooth-timecode-preprint.tex) and
[edition manifest](papers/editions/bluetooth-timecode-2026-10-22.json) accompany
the paper; commercial interoperability and physical capture timing remain
unqualified.

For review, identify the target and commit or paper edition, the behavior or claim,
and a reproducible check. Keep credentials and raw private captures out of issues.
See the [publication review checklist](docs/PUBLICATION_REVIEW.md) for remaining
release gates.

By **Jonathan Yantis**, with [acknowledged assistance](CREDITS.md). Original code
and ordinary documentation use [MIT](LICENSE); papers, figures and original
evidence datasets use CC BY 4.0. Preserved third-party terms also apply:
[licensing and attribution](LICENSING.md).
