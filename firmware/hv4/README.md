# Heltec WiFi LoRa 32 V4 · HV4

[Install and configure the firmware](../../docs/firmware-setup.md)

HV4 runs on the ESP32-S3 with a 128 × 64 OLED. Use the base board as a BLE
receiver, or add an L76K with PPS to run a **beta GM7 grandmaster**
or measure a received clock against GNSS.

[Build and configure](../../docs/hv4/build.md) · [Group setup](../../docs/GETTING_STARTED.md) · [Fault diagnostics](../../docs/hv4/diagnostics.md)

The [common RC review image](../common/provisioning/README.md#esp-public-review)
uses P4 setup on the HV4 OTA layout. It omits GNSS, GM switching, battery
measurement, LoRa and journal capture. The [dual-role P1 image](../../docs/hv4/build.md#dual-role-p1-image)
supports the V4.3 S3R2 with RX39 L76K, battery and fine clock. Set
`boot_mode = "GM"` during setup for a GM default. The USER switch lasts
until reboot.

| Grandmaster · ACTIVE | Receiver · BLE |
| :---: | :---: |
| ![GNSS grandmaster serving time](../../docs/hv4/gm-active.png) | ![Relay clock showing its BLE parent and timing quality](../../docs/hv4/clock.png) |
| **GNSS qualification** | **GM Network** |
| ![Dwell progress before the GM becomes eligible](../../docs/hv4/gm-dwell.png) | ![Estimated transmissions, joins and backup status](../../docs/hv4/gm-service.png) |
| **Profile switch** | **Shadow PPS** |
| ![GM menu with Switch to RC selected](../../docs/hv4/gm-menu.png) | ![Receiver phase relative to local PPS](../../docs/hv4/shadow.png) |

*Firmware-rendered previews with illustrative readings and simulated blue OLED color.*

## Choose a role

| Goal | Configuration |
| --- | --- |
| Follow a mesh clock | The default RC build discovers and authenticates a parent. BLE50 is receive-only. BLE100 supports optional estimated relay service. |
| Observe a grandmaster | Build with `--profile GM --fine-clock` and local GNSS. The device boots as a COLD observer. |
| Serve as primary or standby | Add `--estimated-relay --experimental-primary` to the GM build. This enables GM7 election, HOT standby and BLE time service at priority 192. The RC7 relay server stays off throughout GM mode, including HOT standby. |

GM7 prefers a qualified T096 or HT1 over HV4, and HV4 over M-HAT.
An active HV4 waits for a better peer to qualify as HOT before handing over.
Intermittent STATUS reception can delay a [return to the preferred GM](../../evidence/hv4/2026-12-16/README.md#slow-return-to-a-preferred-gm)
by several minutes. WAIT means the nomination lacks fresh confirmation.
See [election and handover](../../docs/hv4/build.md#beta-primary).

The GM qualifies its own GNSS and PPS while monitoring the mesh. Both
32-sample models must be ready and the source must complete a continuous
60-second dwell. **ACTIVE** means serving. **HOT** means ready on standby.
**NO HOT** means the primary lacks a fresh authenticated standby report.

If dwell starts over, compare the boot session and uptime in the
[event history](../../docs/hv4/diagnostics.md). A loss of source qualification
can restart dwell without rebooting the device.

## Measured BLE timing

With a +4,090 ns GM transmit residual, two HT1 receivers measured **71.9 ns**
and **54.9 ns RMS** against their own GNSS PPS over 30 minutes. They supplied
972 and 1,718 valid seconds out of 1,800 respectively. On the 921 common
seconds their midpoint had a −21 ns median and 52.8 ns RMS. Receiver bias
and gaps limit the comparison. Absolute transmit accuracy remains unknown.

[Phase data, exclusions and reproducible statistics](../../evidence/hv4/2026-12-16/README.md)

## Use the USER button

**Tap** to advance a page or highlight the next item. **Hold for two seconds**
to open the menu or select an item. Release between holds. The menu closes
after 15 idle seconds. The second button resets the board.

- **Switch to RC / GM** requires the GM build and active BLE100. Switching clears the previous clock and parent and requires fresh admission. Reboot restores the P1 boot preference or device-bound build default.
- **Bluetooth** controls BLE service. In RC, choose Auto or require a minimum relay depth of 1, 2 or 3. Turning BLE off stops GM service.
- **LoRa** toggles passive SX1262 reception and opens Link Details on equipped builds.
- **Clock Zone** selects UTC or AUTO. AUTO uses the received zone while following the mesh and US Central time for local GNSS. GM follows the March and November daylight saving transitions using GNSS UTC.
- **Power Off** opens a confirmation with Cancel selected. Select Shut Down, hold and release. USER wakes the board.

Settings are temporary. After **REQUESTED**, check the resulting state on
the display. In RC, tap to wake the saver after five idle minutes of lock.

## Read the clock

RC and GM / FOLLOW use received mesh time without requiring local GNSS or PPS.
Local GNSS and fresh PPS are required for HOT standby and active GM service.
The analog dial appears with a locked clock at **200 ns RMS or below**.
Higher or unknown RMS shows sync progress instead. This threshold affects
the display only. The square next to the battery pulses on physical PPS.

**System** compares BLE and GNSS time at the same counter tick.
**Precision** shows lock quality, GNSS status and PPS freshness.
**GM Network** shows the leader, estimated transmissions, joins and standby
status. The 16 Hz label is the nominal BLE cadence.

For a phase check, open **Shadow PPS on a separate GNSS-equipped receiver**.
It shows signed mean, RMS, maximum absolute phase, rolling P95/P99 and
accepted versus observed edges. The optional LR reading compares LoRa to PPS.

In GM mode, Clock and Precision show **SYNC RMS** for the upstream BLE
clock during acquisition and standby. A missing or expired estimate shows
**--**. Only the transmitting GM shows **PPS RMS** for its local GNSS fit.

BLE transmit time is estimated,
and receiver bias contributes to the measured phase. Absolute UTC accuracy
and HV4 radio offsets remain unqualified. See [timing assumptions](../../docs/hv4/build.md#timing-assumptions).

[W12 timing core](../w12/README.md) · [Source notices](../w12/NOTICE.md) · [MIT](../../LICENSE) © 2026 Jonathan Yantis
