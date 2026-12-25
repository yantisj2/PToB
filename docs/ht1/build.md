# Build and preview HT1

Copyright (c) 2026 Jonathan Yantis. MIT.

Use the [T096 pinned dependencies](../t096/build.md#prerequisites-and-dependencies).
For dual timing on the common image, see [LoRa LR/MR/SR, discovery, USB restart and calibration](../t096/lora-profiles.md).

For PToB 1.0 Standard BLE use the Fixed500 GM/RC image. Follow the
[common image and node configuration guide](../../firmware/common/provisioning/README.md#one-image-per-nordic-board).
The [P4 setup host](../../tools/ptobctl/README.md) handles the combined HT1
snapshot in a separate boot mode. On switchable cards, a completed front-button GM/RC selection
overrides the enrolled default on restart. USB selections remain temporary. For a common candidate, pass the
verified external `unit=(factory, label)` to `control.update_firmware` using
the SDK Python environment. The host checks the clean bundle, binds the
factory ID across the USB label change and keeps the original unit lock.
The installation action owns exact application and protected readback,
first provisioning if needed, restart and runtime verification. The host
still requires an empty journal before installation and on the fresh boot.

For legacy fixture comparisons, use separate output directories under ignored
`artifacts/`. The shared builder applies the normal firmware retention and
native inspection. Each build contains an ELF, application BIN and receipt
for offline inspection. The synthetic build refuses runtime identity and uses
an isolated fixture registry. Both synthetic and device-bound review builds
carry the `DEVELOPMENT_NOT_FLASHABLE` status. Build a device-bound candidate for
hardware review from a clean source snapshot. An image built from a dirty tree
exposes diagnostic USB, but its source-integrity gate prevents display, GNSS
and radio startup.

HT1 builds store long USB reply format strings in a generated lossless
byte-pair dictionary to fit the application partition. The formatter and USB
field schema are shared with other profiles.

```sh
artifacts/deps/venv/bin/python firmware/ht1/tools/build.py \
  --deps artifacts/deps --profile GM --out artifacts/ht1-dev-gm
artifacts/deps/venv/bin/python firmware/ht1/tools/build.py \
  --deps artifacts/deps --profile RC --out artifacts/ht1-dev-rc
```

Use `--screensaver-trial` for two-minute saver and five-minute panel-off
defaults. Ordinary builds default to five and fifteen minutes respectively.
Both deadlines count from the last interaction. The native receipt records the trial flag.

### HT1 preferences

The HT1-only partition at `0xe4000–0xe4fff` stores menu preferences
in 1,024 append-only words. Check the entire page
against the prior readback before first use and require erased bytes for
a new installation. Preserve this page across all application updates.
For later updates, verify any new records and retain the previous prefix,
the erased suffix and all other protected bytes. Do not erase preferences
during fault collection. The page is separate from the fault journal,
timing checkpoint allocation and LoRa state.

Each little-endian word stores a 16-bit value and its complement. The
reader uses defaults until it finds a valid current pair. It ignores both
single-word records and pairs with the old commit tag.
New changes append a complete two-word snapshot, up to 512 on an empty
page. The first value has bit 15 set and carries the low 15 payload bits.
The second stores the high 14 payload bits XOR `0x6000`. Its tag is `01`,
and a single-word timer record would decode to an invalid hour.
Both words must validate together. Occupied words remain reserved even when
their contents are ignored.

| Payload bits | Choice |
| --- | --- |
| 0–2, 3–5 | Screensaver and Display Off indices 0–5 |
| 6–7 | Image default, GM or RC |
| 8, 9–10 | BLE disabled, minimum hop 0–3 |
| 11–12 | LoRa RX, Off or TX |
| 13, 14 | GNSS disabled, LED SYNC |
| 15, 16 | Manual timezone enabled, manual choice is a fixed offset |
| 17–23, 24–28 | Calendar ID 1–119, whole-hour offset plus 12 |

Writes run outside the UI lock through the radio-synchronized flash driver.
Insufficient space or failed verification reports **NOT SAVED**.
No credentials, mesh selection, admission state or time estimates are stored.

Run the offline settings, GNSS, radio and calendar fixtures with
`CC=clang artifacts/deps/venv/bin/python firmware/ht1/tests/settings.py --deps artifacts/deps`.
Run the host fixture from the repository root with
`cc -std=c11 -DR2_HT1 -Ifirmware/t096/include firmware/ht1/tests/preferences.c -o /tmp/ht1-preferences && /tmp/ht1-preferences`.

### Preview checks

The preview uses Clang with ASan/UBSan and FFmpeg with `drawtext`. On macOS it
has been checked with Homebrew LLVM. Set `CC` to the Clang path if needed.

```sh
python3 firmware/ht1/tools/preview.py --out artifacts/ht1-preview
```

The `settings.png` board shows both toggle states, zone navigation and the
manual offset list. For both map views, add `--sample-map` to use fictional terrain. The
`portrait.png` board follows button order and includes both variants of the
seventh screen and the analog saver. The `portrait-controls.png` board shows
menus, help, alternate clock states and the saver travel limits. Each portrait
frame is also available at 80 × 160 as `portrait-<name>.png`.

The `instruments.png` board covers tilt, level, expired position and missing sensors.
The preview tool runs the firmware renderer against synthetic clock, radio,
role and menu states. It also checks PPS tile/full-frame pixel parity and that
the moved saver tiles write only their reserved rectangle. It emits native
160×80 PNGs plus enlarged watch, timing, GM status, proximity and controls
boards. The proximity fixture checks four-peer discovery, stable quadrants,
the 90-second hold, parent handoff and immediate BLE RX off path. Add
`--sample-map` to include the fictional minimap. `battery-states.png` shows
all four bands, unavailable readings and USB power. `battery-headers.png`
shows the meter across regular pages. `clock-reception.png` shows BLE bars
on the clock and all three saver positions. The fixtures check that the meter
leaves the rest of the frame and the saver untouched, and that all three saver
PPS tiles still match their full frames. `system.png` shows the timing history
page through acquisition, recovery, an ongoing loss, and a device fault.

## Build a local minimap

Use the [HT1 minimap guide](minimap.md) to generate a private site asset or
render the fictional README example. Add `--minimap` when building with a
site asset.

## Offline build input checks

Run the exact-device input checks and the shared production radio-owner tests offline:

```sh
python3 -B firmware/ht1/tools/test_build_inputs.py
python3 -B firmware/t096/tools/lora_hw_tests.py --out artifacts/ht1-radio-check
```

## Board basis

The T096 is the closest existing PToB target because Heltec specifies the same
nRF52840, UC6580 and SX1262. Heltec specifies an L1-tuned stock antenna. The
receiver and board circuitry support L1/L5, but effective stock L5 reception
is unavailable. The vendor specifies 21 ± 1 dBm for this board.
[Heltec product and antenna FAQ](https://heltec.org/project/mesh-node-t1)

| Function | HT1 wiring used in this build |
| --- | --- |
| GNSS | P0.04 active-low enable, P0.26 active-low reset, P0.07 TX/P0.08 RX at the MCU, P1.09 PPS |
| White PPS LED | P0.16 active-low |
| ST7735 | P0.12 CS, P0.22 D/C, P0.20 reset, P1.00 SCK, P0.24 MOSI, P0.13 active-low panel power, P0.15 active-low PWM backlight |
| Front controls | P1.10 and P0.14 |
| ICM-42607-P and MMC5983MA | P1.06 active-low sensor supply, P1.03 SDA, P0.10 SCL |
| Battery sense | P0.11 active-high divider enable, P0.05/AIN3 for BAT_ADC, 390 kΩ / 100 kΩ divider |
| SX1262 | P1.11 CS, P0.02 reset, P0.29 BUSY, P0.31 DIO1, P1.13 SCK/P1.14 MOSI/P0.03 MISO. DIO2 owns RF switching. DIO3 supplies the 1.8 V TCXO. |

Pin and display-mode provenance comes from
[Heltec's schematic](https://resource.heltec.cn/download/Mesh_Node_T1/schematic/Mesh_Node_T1_V1.0.pdf),
[Heltec's Mesh Node T1 board definition](https://github.com/HelTecAutomation/Heltec_nRF52/blob/main/variants/HT-mesh-node-t1/variant.h)
and the [Meshtastic T1 board definition](https://github.com/meshtastic/firmware/blob/develop/variants/nrf52840/heltec_mesh_node_t1/variant.h).
The offline link starts at 0x26000, as in the
[vendor S140 v6 linker script](https://github.com/HelTecAutomation/Heltec_nRF52/blob/main/cores/nRF5/linker/nrf52840_s140_v6.ld).
The shared RAM-only build retains its smaller application envelope. Confirm
the installed bootloader and protected regions against the delivered unit.

The PPS edge remains an nRF GPIOTE/PPI input to the shared capture timer.
In GNSS mode the white LED uses that same edge through GPIOTE/PPI.
GM mode forces GNSS on. While serving as GM the LED follows hardware PPS.
The menu locks only the overridden controls and preserves the saved choices.
SYNC uses TIMER2 to mark the next BLE or LoRa UTC second. A live, authorized
BLE map with a measured rate and RMS below 200 ns can arm one indicator
pulse up to 250 ms ahead, matching the screensaver outage tolerance.
This visual prediction grants no extra clock or relay authority. Other samples
require an edge within 20 ms and inside the original source lease.
TIMER2 ends either pulse after 125 ms. GNSS Off drains the UART before
removing receiver power and leaves the shared radio capture timer running. The USB `clock` reply reports route availability
in `pps_led_hw` and the sampled level in `pps_led`.
HT1 checks the UC6580 at 115200 baud after startup. It preserves the receiver's
enabled L1 constellations, ensures GPS L1 is enabled and disables other bands
for the stock antenna. It checks 1 Hz navigation and GGA/RMC/GSA output and
enables a 1 Hz rising-edge time pulse after positioning. PPS compensation is
retained. The UC6580 restarts only if
its constellation mask needs correction. Each setting gets one bounded
readback and no persistent save. The USB `clock` response reports
`gnss_setup` as the current step, verified bit mask, and unverified bit mask.
Bits 0–5 cover constellation mask, navigation rate, GGA, RMC, PPS and GSA.
`gnss_receiver` gives the constellation mask and PPS flags confirmed by those
checks. In RC, the identity-bound USB command `gnss` passively samples the
original GGA, RMC, GSA and GSV sentences. Add `GGA`, `RMC`, `GSA` or `GSV` to
sample one kind. Each reply returns at most one full NMEA sentence with its
receiver UART arrival time from boot in milliseconds. The host verifies its
checksum. The sampler issues no receiver commands and exports location only
on this local, explicitly requested USB path.
The `gsv` array gives the age of the strongest recent GSV sample in whole
seconds (`-1` when absent), the satellites reported for the constellation/signal group with the
strongest recent reception, and its peak C/N₀ in dB-Hz (`0` when unavailable).
GSV reception diagnostics never qualify the clock.
A void RMC withdraws UTC while the last valid GGA and physical PPS keep their
independent freshness limits during initial acquisition. After qualification,
a continuous positioned PPS can retain the existing GM UTC mapping and
Shadow PPS measurement during a navigation outage. Missing pulses, changed
capture epochs, hardware faults and inconsistent phase withdraw the retained
timing. `pps_hold` reports that state. [Unicore UFirebird II protocol](https://en.unicorecomm.com/uploads/file/UFirebirdII%20Series%20Protocol%20Specification_EN_R1.4.pdf)

LoRa timing still uses BUSY and DIO1 physical captures. HT1 uses its own
SX1262 reset line for the independent TX timeout, since it has DIO2 RF
switching in place of the T096 external FEM controls. A TX completion stops
the cutoff timer and captures elapsed time in hardware. An expired cutoff
asserts SX1262 reset without waiting for the worker. The owner checks the
physical reset pin while GPIOTE drives it. The host tests cover RX, delayed
TX completion, cutoff, a coincident completion, and initialization failure
after GPIOTE has claimed reset. Confirm actual RX/TX behavior and any
path-specific timing bias on the delivered board before relying on it as a
reference.

### Receiver motion model

After the six startup checks, the UART owner queries the UC6580 lock point
model with `$CFGDYN`. It requests Portable until the IMU has observed 90
continuous quiet seconds, then Static. Confirmed motion or stale data selects
Portable again. If movement occurs during Static verification, the Portable
request takes priority. Requests share the existing asynchronous UART with
time aiding and passive samples. A transaction already on the wire must finish.

The [UC6580 protocol, section 3.3.19](https://en.unicore.com/uploads/file/UFirebirdII%20Series%20Protocol%20Specification_EN_R1.5.pdf#page=69)
defines separate model and speed threshold fields. HT1 writes only the model
using mask 1. It issues no save, reset, constellation or pulse configuration
command during a switch. The timing owner keeps processing PPS and UART input,
including real faults and expiry.

The USB `clock` response includes `gnss_model` with four values in order.

1. Requested mode, with 0 unknown, 1 Portable and 2 Static.
2. Receiver readback in the same encoding. Zero means unconfirmed.
3. Last reported static hold speed threshold in cm/s.
4. Cumulative query timeouts or verification failures, capped at 255.

The owner queries again after writing, accepts only a checksum-valid model
reply within one second, backs off ten seconds on failure, and checks a
confirmed model every minute. Inspect PPS edge counts and capture epochs,
clock generation, source epoch, fit validity, UART faults and queue drops on
both sides of a change. Static mode cannot establish a surveyed antenna
position or a timing improvement. Compare PPS with an independent reference
before making an accuracy claim.

## Motion checks

The USB edge is the normal top. The accelerometer reports negative X
toward that edge, positive Y toward screen right and positive Z out of the
glass. The compass uses the opposite Z sign. The renderer compensates for
tilt and all four display orientations.

Use `--compass-offset X Y Z` to supply the individual card’s magnetic offsets
in raw sensor order. The default is three zeros. Keep the LoRa map visible
and use only samples with magnetic read flag 16 set. For an estimate, hold
the card level away from magnetic objects, take readings at four quarter turns
and average X and Y separately. Average Z from matched face-up and face-down
readings at the same location. Check the arrow against an independent
compass. The build receipt records these values in `ht1_compass_offset`.

The UI worker uses the dedicated sensor pins as open-drain GPIO. Both hardware
TWI instances share peripherals with active SPI owners. The ICM-42607-P
uses ±2 g at 25 Hz, two-sample averaging and the low-power wake oscillator. The gyroscope stays off. Two successive changes of about
47 mg on any axis latch INT1 (P1.01). The worker checks the pin without
allocating a GPIOTE channel and reads gravity every 500 ms at rest. A motion
event, pending motion or flip, visible chart, or GNSS / IMU screen selects
100 ms reads. After motion the
faster cadence lasts at least 1.2 seconds. Landscape requires 500 ms within 30° of vertical. Portrait requires
1000 ms with at least 90% of squared acceleration along the side axis
(about 18° from vertical). A different candidate edge, an intermediate pose
or a sample gap over 250 ms restarts the dwell.

The motion interrupt alone never clears the stability timer. The display
looks for a change of at least 65 mg between acceleration vectors or a load
outside 0.88–1.12 g. It requires at least four such observations spanning
500 ms or more, with no gap above 300 ms between them. This is a handling
estimate. A confirmed move restarts the 90-second receiver dwell.

A completed LoRa chart or GNSS / IMU screen enables MMC5983MA single measurements at up to
10 Hz with BW=11. The device returns to standby after each conversion.
BLE Proximity, the roaming hold, menus, help, and the missing-map screen
do not request conversions. The saver and dark panel keep the accelerometer
on the independent sensor supply while the compass stays in standby.
System OFF and maintenance shutdown stop the sensor worker. Verify power
draw separately on hardware.
[ICM-42607-P register reference](https://cdn.icstop.com/upload/pdfs/e4/bf/e4bf0a7bb3f61c947dce412cd3d9eaf8.pdf) ·
[MMC5983MA register reference](https://s.heltec.cn/download/Mesh_Node_T1/Accelerometer/MMC5983MA.PDF)

The identity-bound USB `menu` reply includes `motion` with uptime in ms,
flags, accelerometer XYZ (16384 counts/g), magnetometer XYZ (2048 counts/G),
axis reversal and heading. The reversal bit alone does not identify portrait. Flags 1, 2, 4, 8 and 16 indicate power, IMU setup,
compass measurement requested, accelerometer read and magnetic read respectively.
Bits with values 32, 64 and 128 indicate verified low-power setup, fast read
cadence and a motion event on the latest sample. Heading is
zero if unavailable or 1–16 clockwise from magnetic north.

The separate `imu_activity` pair gives the motion state and quiet seconds.
State 0 means unavailable, 1 settling, 2 recently moved and 3 still.
After 750 ms without a valid sample the pair returns to `[0,0]`. To test
continuity on an authorized unit, log this pair and sample uptime through
ordinary pages, the saver, panel sleep and wake. Check that a button tap
preserves the count, sustained handling resets it without lighting the
panel, and magnetic reads stop on leaving the compass pages.

```sh
python3 -B firmware/ht1/tests/motion_power.py
mkdir -p artifacts/ht1-tests
cc -std=c11 -Wall -Wextra -Werror -Ifirmware/t096/include \
  firmware/ht1/tests/orientation.c -o artifacts/ht1-tests/orientation
artifacts/ht1-tests/orientation
```

## Battery sensing

The HT1 v1.0 schematic shows an MCU-switched 4.9:1 voltage divider and a
CN3165 charger. The MCU reads USB VBUS. The charger's `CHRG` output drives the
red LED directly. The plug on the screen means VBUS is present, including
after charge terminates. [Heltec HT1 v1.0 schematic](https://resource.heltec.cn/download/Mesh_Node_T1/schematic/Mesh_Node_T1_V1.0.pdf)

The optional UI worker samples on battery power about every five seconds.
The divider settles for at least 10 ms. The nRF52840 SAADC measures with its
0.6 V internal reference, gain 1/2 and a 40 μs acquisition window. Each
measurement runs offset calibration and uses the median of seven conversions
after discarding the first. Time and PPS work retain priority. The last valid
band expires after 20 seconds without a fresh reading and the meter shows a
dash. After USB disconnect, the gauge waits for a fresh battery reading.
[Nordic nRF52840 SAADC specification](https://docs.nordicsemi.com/r/bundle/ps_nrf52840/page/saadc.html)

The three nominal transitions are 3.55, 3.77 and 4.02 V. Each uses
30 mV of hysteresis in either direction and requires two consecutive readings
to change an established band. These are display thresholds for loaded
voltage. State of charge depends on the cell, load, temperature and age.
The voltage conversion and thresholds await bench validation against the
delivered HT1 and its cell. [TI battery gauging algorithm comparison](https://www.ti.com/lit/an/sluaar3/sluaar3.pdf)

<a id="first-device-bound-review"></a>

## Device-bound review

Identify the exact unit and verify its factory ID, board revision,
region, bootloader, protected regions and available stock recovery. A USB port,
advertised BLE address or alias alone is insufficient. The pinned Zephyr
nRF52840 hwinfo driver returns FICR `DEVICEID[1]` then `DEVICEID[0]`, each as
four big-endian bytes. For example, synthetic words `0x01234567` in `DEVICEID[0]`
and `0x89abcdef` in `DEVICEID[1]` yield `89abcdef01234567` as the build input.

After exact identity is verified, build a device-bound review image with the
local deployment registry, local trust enrollment and the deployment's existing
LoRa transmitter ID. Pass the device's assigned unit name with `--label`.
The builder adds that binding to the registry copy in its artifact bundle and
rejects alias or factory collisions. Trust comes from the
enrollment file, and mesh selection is still discovered and authenticated at
runtime. This command performs a native build and inspection only.

```sh
artifacts/deps/venv/bin/python firmware/ht1/tools/build.py \
  --deps artifacts/deps --profile RC --out artifacts/ht1-rc-review \
  --factory-id "$ht1_verified_id" --label "$ht1_unit" \
  --registry artifacts/local/registry.json \
  --enrollment artifacts/local/enrollment.json \
  --lora-transmitter-factory "$existing_lora_transmitter_id"
```

Use `--profile GM` with a fresh output path to review GM boot. The first
installation still requires exact-device authorization, a verified recovery
image, reviewed app-only bounds and actual post-write application and protected
region readback. For a deployment already sending Fixed500, add `--fixed500-rx`
to the RC build to match its receive schedule at 922.4 MHz. `--prefer-rc1`
prefers an eligible one-hop relay within ordinary local discovery in RC.
Start in RC with LoRa RX to check the panel and inputs, local
PPS, fresh authenticated BLE timing, shadow PPS and LoRa RX. Exercise GM
qualification and role transitions after those checks. Test manual LoRa TX
as separately scoped RF work. Independent timing comparison is required for
precision qualification.

### Fixed500 receive phase

Fixed500 sends the transmitter's hardware launch marker in FOLLOW. HT1
captures the later SX1262 HeaderValid edge and confirms it with the packet CRC.
Using the launch timestamp unchanged at the receive edge makes the fitted
clock late by the marker gap, which includes the on-air header time.

HT1 common images in both modes and RC review builds with `--fixed500-rx`
apply **+102,932,382 ns** by default. Omit it from node configuration.
For a device-bound calibration build, `--fixed500-rx-event-delay-ns` replaces the
default. Use an explicit `0` to measure the uncorrected phase. This setting
does not affect BLE, other LoRa profiles or T096.

With HT1 receiving LoRa, use `lora-diag` to record authenticated `event_tick`
and `event_ns` for new pairs. Read local PPS with the `shadow` cursor. Use
consecutive positioned PPS edges with corroborating GNSS second labels that
bracket each event in the same capture epoch. Interpolate reference UTC at
the event tick and take the median of reference UTC minus event UTC. Supply
that signed correction in nanoseconds to the existing RC build
command with `--fixed500-rx --fixed500-rx-event-delay-ns "$ht1_delay_ns"`.
Keep the measured value with the local receiver, emitter and PHY record.

The correction advances each accepted receive sample before fitting.
`lora-diag.event_delay_ns` reports the configured value. Collect a fresh
PPS window after LoRa trains, and compare delivered `shadow.phase_ns` with
`uncorrected_phase_ns`. The PPS witness remains independent of timing
selection and the LoRa fit. Recheck the correction if the receive board, RF
path, emitter timing or PHY changes.

On HT1 Fixed500, `lora-diag.sync_rx_done_ticks` gives the optional interval
from HeaderValid to RxDone for the SYNC identified by the adjacent accepted
cursor. Both edges use the same 16 MHz capture timer as PPS. Zero means the
second edge was unavailable, including when DIO1 remained high through
packet completion. `sync_signal` gives validity, RSSI in half-dBm and SNR in
quarter-dB for that SYNC. HeaderValid still supplies the clock sample when the
authenticated FOLLOW arrives. Compare the two marker residuals against the
same reference and count missing second edges before selecting a marker.

The Fixed500 receive servo can use a four-pair phase and rate fit when it
passes two earlier one-step prediction checks. Use
`lora-diag.adaptive_hold_selected` to identify those intervals. A missing
pair, outlier or inconsistent rate keeps the normal longer fit. Both fits
use authenticated LoRa samples, the same phase slew and the original
holdover expiry. PPS and BLE can witness the result independently.
See the [December 11 Fixed500 results](../../evidence/lora/2026-12-11-fixed500/README.md)
for the installed phase correction, edge comparison and holdover replay.

## Firmware update checks

Every authorized HT1 update starts and ends with **16 free fault slots**.
For a read-only check, run this with the build currently installed.

```sh
python3 -B firmware/ht1/tools/control.py check-journal --build "$installed_build"
```

The command saves all 128 chunks (8 KiB) and a JSON receipt with the factory
ID, boot, firmware identity, persistence results and SHA-256 under the ignored
`artifacts/local/ht1-journals/` directory. Keep those files private. A failed
check exits nonzero. An incomplete read cannot authorize a write.

Use `control.update_firmware(installed, candidate, clear=..., install=...)`
in the host maintenance job. The two paths are device-bound build directories.
The job must own the device throughout. Supply reviewed actions that raise on
failure. The public console tool has no flash writer.

1. Verify ownership, recovery and the desired return role. The host archives
   the complete journal and verifies the stored bytes before either action.
2. For occupied slots, the host calls `clear(archive_directory)` once. Resolve
   record provenance, confirm the same boot and compare the archived bytes
   against live diagnostics and flash before clearing. Only the diagnostic
   pages at `[0xe1000, 0xe3000)` may change. Verify application, enrollment,
   history and other protected bytes by readback. Return to the same firmware
   on a fresh boot. Empty journals skip this step.
3. The host requires all 8,192 bytes erased before calling `install()`.
   Use the bounded DFU drain, an application-only write and actual readback
   including the preserved tail and protected regions. Restore the requested
   role. The host verifies a fresh boot of the exact candidate and archives
   the journal again.
4. Stop and investigate any failed persistence, changed record or new fault.
   Preserve the evidence. Never loop back to erase a failed update's records.

Manual `enter-dfu` also requires a clean journal. After a manual return from
the bootloader, run `check-journal` with the newly installed build. Normal
boots and power cycles never trigger diagnostic cleanup.

Run the offline checks with `python3 -B -m unittest discover -s firmware/ht1/tools`.

## Exact-device USB controls

On macOS, use the device-bound build that matches the installed application.
The control tool binds commands to the factory ID, source, revision and boot
session. `enter-dfu` drains the active owners under the original firmware
deadline and waits for the matching boot drive. `leave-dfu` issues USB eject
and requires the expected application to answer afterward.
The stock Heltec 0.9.0 bootloader tested on HT1-1 remounts after an eject.
For that bootloader, the exact-device maintenance procedure can return to
service by reapplying the already verified application-only UF2 after its
readback. The USB control tool itself performs no flash writes.

```sh
python3 -B firmware/ht1/tools/control.py status --build "$installed_build"
python3 -B firmware/ht1/tools/control.py gm --build "$installed_build"
python3 -B firmware/ht1/tools/control.py enter-dfu --build "$installed_build"
python3 -B firmware/ht1/tools/control.py leave-dfu --build "$installed_build"
```

## Stability timing events

For HT1 RC, interpret correction age from the original upstream observation.
An authenticated dynamic route through one relay (RC2) enters hold at
500 ms, and a route through two relays (RC3) enters hold at 625 ms.
Direct reception keeps the 250 ms acquisition window and 375 ms window
after continuity qualifies. Receiving a forwarded correction or renewing
a lease does not reset accumulated age. Source expiry, local hold limits,
PLL qualification and error bounds can still end qualification earlier.

Read the oldest retained event and current Stability counters with
`control.py events --build "$installed_build"`. Pass the previous reply's
`sequence` as a decimal `--cursor` to read the next event in the same boot.
The reply retains the shared event cursor, with explicit missed and overwritten
counts. The Stability display is USB page `06`. BLE Proximity and the minimap keep
USB page `05`. GNSS / IMU is page `07` and works without a map asset.

The additive `ht1` array has schema 1, followed in order by state, path, last
cause, loss start in boot-relative milliseconds, completed duration in
milliseconds, total, input, device and unknown losses, correction expiries,
BLE sync losses, admission deadlines, renewal deadlines, internal faults,
latest fault code, permission expiries, the latest correction-gap evidence
mask and last parent roam in boot-relative milliseconds. State values 0–2 are waiting, live
and lost. Path values 0–2 are none, BLE and GNSS. Cause values 0–8 are none,
correction expiry, BLE sync loss, admission, renewal, internal fault, unknown
local source loss and parent roam. Zero duration represents an ongoing or absent event.
A zero roam timestamp means no parent change has been recorded this boot.
Kind 42 records the replacement parent in `peer`, the previous parent ID in
`a` (low word) and `b` (high word), and whether timing was usable just before
the handoff in `detail`. Initial parent selection continues to use kind 4.
Use the raw event rows with these counters when correlating correction expiry,
radio capture and control timers. [Shared event format](../t096/diagnostics.md#events-and-interpretation)

The evidence mask also appears in field `b` of the HT1 holdover-expiry event.
Each set bit records a receiver observation since the last successful clock
update. More than one observation can occur in one gap. The exact field
definitions live alongside the firmware code. [HT1 evidence flags](../../firmware/t096/include/ht1_timing_diag.h)
