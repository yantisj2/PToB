# T096 · GNSS, BLE mesh and USB clock

PToB firmware for the **Heltec T096 (HT-n5262G)**. Use it as a GNSS-backed
grandmaster, a BLE receiver/relay with a local clock display, or a dedicated
GNSS-to-USB source for macOS. Optional LoRa supplies a separate fallback timing
path.

[Install and configure the firmware](../../docs/firmware-setup.md) ·
[Set up a group](../../docs/GETTING_STARTED.md) ·
[Build firmware](../../docs/t096/build.md) ·
[Troubleshoot](../../docs/t096/diagnostics.md) · [Changelog](CHANGELOG.md)

<a href="../../docs/images/t096-rc-preview.png"><img src="../../docs/images/t096-rc-preview.png" width="160" alt="T096 relay-clock preview with digital time, analog dial and BLE source status"></a>

*Illustrative firmware-rendered RC screen. Displayed values are not measured
performance. [Image provenance](../../docs/images/README.md).*

## Choose a profile

A **grandmaster (GM)** supplies reference time. A **relay clock (RC)** follows
received time and can make it available to downstream clients.

| Profile | What it does |
| --- | --- |
| **GM** | GNSS-backed grandmaster. Nominates a standby when another GM qualifies. |
| **RC** | Receives authenticated BLE time from a GM or relay, displays it and exports it over USB. Supports RC7 relay depths through RC4. A receiver following RC4 stays a leaf. RC3 and RC4 remain bench candidates. |
| **DC** | Dedicated GNSS-to-USB image with Bluetooth disabled and no enrollment. Includes a second GNSS serial/correction bridge. [DC guide](../../docs/t096/direct-connect.md). |

Switch between **GM** and **RC** in the menu. **DC** requires a separate
flash. A GM needs a GNSS fix, live PPS and **60 seconds** of continuous
qualification before serving time. **ACTIVE** serves the mesh, **HOT** is
ready to take over and **COLD** is still qualifying.

## Get started

1. **Configure the board.** Build the [common GM/RC image](../../docs/t096/build.md)
   and set up [enrollment and display names over USB](../../tools/ptobctl/README.md).
2. **Start the source.** Select GM and give GNSS a clear view of the sky. Check
   fix, PPS and source readiness on the precision screen. For several
   GMs, follow the [GM coordination guide](../../docs/t096/gm7-implementation.md)
   and allow the nominated standby to finish local shadow preparation.
3. **Add receivers.** Select RC in range of the source. Check the actual selected
   parent, fresh timing and relative clock lock before adding another hop.
   Automatic parent selection considers delivery as well as signal strength.
   While following a relay, RC keeps listening for a direct serving GM and
   tries fresh admission when that GM is heard consistently.
4. **Connect USB if needed.** Use **GM → BLE → T096 RC → USB → macOS**, or
   **GNSS → T096 DC → USB → macOS**. Follow the
   [macOS guide](../../clients/macos/README.md). Normal RC images include USB
   timing; the normal GM backend does not publish a USB source map.

### When RC can serve time

A receiver needs an authenticated parent, a stable clock fit and at least
90% usable time over eight one-second samples. Corrections must be younger
than 250 ms during acquisition and 375 ms during continuous tracking,
including time spent upstream.

**EST** and **HOLD** can keep the display running after precision service
stops. Check [relay status](../../docs/t096/diagnostics.md#rc-parent-selection-and-relay-dwell)
before relying on BLE relay or USB output.

## Capabilities and specifications

| Area | Current configuration |
| --- | --- |
| Hardware | Heltec T096 / HT-n5262G; Nordic **nRF52840**, **UC6580 GNSS** with PPS, **SX1262 LoRa** radio. |
| Display | **80 × 160** portrait TFT with clock, RF activity, precision, System timing history, Shadow PPS and optional LoRa pages. |
| Screensaver | After 10 minutes of usable time without input, the moving clock dims to 50%. A press or 250 ms of timing loss wakes it. System and Shadow PPS stay on. |
| BLE | G1/RC7 timing. Match GM7 revision 4, JOIN revision 5 and RC control revision 8 for time-zone data. |
| USB | RC exports BLE time. DC exports GNSS time. Both capture USB frame boundaries in hardware. |
| Holdover | The watch can use a [local estimate](../../docs/t096/holdover.md) for up to 120 seconds. |
| Time zone | The GM selects US and EU zones from GNSS or accepts a manual zone or fixed offset. The receiver remembers its zone until reboot. |

Direct clients use JOIN5. Relay publishers use RQ8 at RC1 and RC2,
then [RQ9](../../protocol/rc7-depth/README.md) at RC3 and RC4.
Check receiver depth support before pairing.
[Wire contract](../../protocol/time-zone-v1/README.md) ·
[W12/N30 TZ behavior](../../docs/esp32-time-zones.md) ·
[Automatic time zones and DST](../../docs/t096/auto-time-zone-plan.md).

## Passive LoRa fallback

In **RC** mode, LoRa can keep the watch running when BLE drops out.
Fixed500 switches back as soon as authenticated BLE time is usable.
LoRa alone cannot drive USB timing, a BLE relay or grandmaster service.

- **Receive** — Select **Menu → LoRa → RX ON**. This stops transmission.
  Match the transmitter’s radio profile and schedule.
- **Transmit** — Use **one GM per channel**. Turn off the old transmitter
  before selecting **TX ON** on its replacement. The GM needs qualified
  GNSS or authenticated BLE time. GM election does not switch transmitters.
- **Check reception** — Open **RF** to compare clocks or **LoRa** to check
  the source and age of the last pair.

<details>
<summary>Fixed500 status and boot settings</summary>

**ERR UNKNOWN** lasts until the second pair. **PRED RMS** summarizes
up to eight prediction errors. **HOLD / EST** indicates an estimate
with unknown accuracy.

On common images, set the boot role in the mesh plan and apply the full
enrollment. Updating names alone leaves the radio setting intact.

[Radio profiles and boot settings](../../docs/t096/build.md#optional-lora-configuration) ·
[LoRa timing and airtime limits](../../docs/t096/lora-protocol.md) ·
[Reception tests](../../docs/t096/lora-soak.md)

</details>

## Button controls

| Action | Result |
| --- | --- |
| Short press outside the menu | Next page. A short press from the screensaver only wakes the display. |
| Hold **2.5 s** on any ordinary page | Open the menu. Release before selecting an item. |
| Hold **1.5 s** on the RF page | Show RF help. Release to keep it visible, then tap to return. Continuing to **2.5 s** opens the menu. |
| Short press in the menu | Next enabled item; wrap after Exit. |
| Hold **2.5 s** in the menu | Select the highlighted item once. A continued hold cannot select again. |
| Select **Exit**, or leave the button alone for **5 s** | Close the menu and return to the invoking page. Each press restarts the idle interval; a held button cannot time out. |

Release the button between holds. The menu shows the **next action**.
Choose **GM Mode / RC Mode** to change roles or hold on **Power Off** to shut down.

- **BLE** — **Auto RC** selects a grandmaster or relay. **Min Hop 1–3**
  requires at least that many upstream relays. Changing the minimum requires
  a fresh connection. These choices are available only in RC with BLE on.
- **BLE RX OFF** stops BLE in either role. Only an independent LoRa source
  can supply the watch while BLE is off. Turning BLE on starts fresh admission.
- **LoRa** — The orange mast means TX is waiting. Blue indicates a recent
  completed timing pair. It does not confirm delivery. Reboot restores the
  configured radio defaults and **Auto RC**.

## Read the display

Tap through **Clock → RF → Precision → System → Shadow PPS → LoRa**.
The LoRa page appears on equipped builds. On RF, blue marks reception and
green marks transmission. **DELTA** is BLE time minus LoRa time. Dashes
mean a reading is unavailable.

**Precision** shows lock quality and local pulse continuity. **Shadow PPS**
compares a received clock with local GNSS pulses without steering it.
The PPS lamp stays lit for 250 ms after each pulse. See
[display and PPS diagnostics](../../docs/t096/diagnostics.md#on-demand-display-and-shadow-pps-diagnostics).

## Development and limits

Continuous BLE and USB service, automatic failover and absolute UTC accuracy
remain unverified. For USB interruptions during sustained LoRa transmission,
see [USB diagnostics](../../docs/t096/diagnostics.md#usb-state-and-reset-retained-observations).

[GM test results](../../docs/t096/gm-standby.md#development-checkpoint-and-remaining-acceptance) ·
[Timing schematic](https://ptob.dev/hardware/t096/timing/) ·
[Source provenance](imports/README.md) · [Notices](NOTICE.md)

Copyright (c) 2026 Jonathan Yantis. Original documentation: [MIT](../../LICENSE).
Preserved dependency notices apply.
