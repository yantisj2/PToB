# Build T096 RC7

Copyright (c) 2026 Jonathan Yantis. MIT.

Native builds [clean compiler output and retain the latest two image bundles](../firmware-storage.md)
per device/profile, with installed/recovery pins preserved.

This guide builds and inspects current T096 source without opening hardware.
For profile choices and controls, see the [T096 README](../../firmware/t096/README.md).
Release-by-release implementation and validation notes are in the
[T096 changelog](../../firmware/t096/CHANGELOG.md).

For dual timing on the common image, see [LoRa LR/MR/SR, discovery, USB restart and calibration](lora-profiles.md).

For PToB 1.0 Standard BLE, build one Fixed500 image with **GM** and **RC**.
Use the [common image and node configuration guide](../../firmware/common/provisioning/README.md#one-image-per-nordic-board).
The common build reads enrollment at boot. See the [USB setup and first
test procedure](../../tools/ptobctl/README.md) for offline checks and hardware gates.
The device-bound commands below retain their explicit boot defaults.
USB timing is compiled by default. The RC backend publishes its accepted
BLE source. The normal GM backend does not publish a USB source map. The separate flash-only
[DC image](direct-connect.md) serves GNSS over USB with Bluetooth disabled and no
group enrollment. Use the [GM7 implementation guide](gm7-implementation.md) for current
GM7 scope and compatibility and the [macOS guide](../../clients/macos/README.md) for USB consumers.

The separate [PC awake-only experiment](power-control.md) uses `--profile PC`,
group enrollment and `--pc-parent` with a direct-GM identity or `auto` for
authenticated direct-GM discovery. It has no runtime profile switch.

## Prerequisites and dependencies

The first validated build host is Apple Silicon macOS. Install Git, CMake,
Python 3.12+ and LLVM/Clang for host sanitizer tests. Linux/Windows SDK locks and
clean-host validation remain pending. The dependency acquisition command uses
public URLs and verifies SDK archive hashes. The T096 and HT1 lock selects Zephyr
4.5.99-dev at `8dbbc53ec6b8`, SDK 1.0.1 and matching Nordic and CMSIS
dependencies. This development revision includes the periodic receive window
and scan timer fixes. TinyCrypt remains separately pinned for the existing
wire authentication code. Use a fresh destination for the new lock and
keep earlier caches available for recovery builds. The earlier
[public-source review](../PUBLIC_RELEASE_REVIEW.md) covers its original lock.

```sh
python3 firmware/t096/tools/dependencies.py --dest artifacts/deps
```

A previously acquired cache is accepted with `--deps PATH` only after repository
revision/cleanliness and SDK archive checks. It is not necessary to have a private
sibling checkout. Builds put all generated and secret-bearing output under
ignored `artifacts/` with owner-only permissions.

The builder uses the shared `tools/firmware_artifacts.py` lifecycle: compiler
output is disposable, the latest two successful bundles per device/profile/
configuration are retained, and installed/recovery pins remain protected.
Do not archive whole compiler trees or bypass this lifecycle.

Normal GM/RC builds also select the hash-pinned non-chain periodic AUX context
correction in `cmake/scan-aux-context.patch`. The dependency checkout stays clean;
CMake compiles exactly one generated `ull_scan_aux.c` with its input, output and
patch hashes recorded and inspected. This shared controller correction preserves
normal RC periodic reception and extended scanning; it changes no GATT exchange
or precision policy. Its production-body regression can run independently:

```sh
artifacts/deps/venv/bin/python firmware/t096/tools/scan_aux_context_tests.py \
  --deps artifacts/deps --out artifacts/scan-aux-context-test-01
```

## Local inputs

Create an owner-only `artifacts/local/enrollment.json` using the schema below.
Replace the descriptions with your private group's values; these are not literal
keys to use. Group ID is 16 lowercase hexadecimal digits; PSK is 64 hexadecimal
digits from OS randomness; key epoch is a nonzero unsigned 32-bit integer.

These inputs provision trust; they are separate from runtime mesh selection.
Production mesh/source selection must use local authenticated discovery, not a
fixed mesh-ID pin. A context change requires fresh authenticated admission.

```json
{"group_id":"<16 hex digits>","key_epoch":1,"psk":"<64 random hex digits>"}
```

Create `artifacts/local/device.json` with your actual hardware ID. This example
uses a synthetic ID and must not be used to identify real hardware:

```json
{"board":"heltec_t096_ht_n5262g","device_id":"0123456789abcdef","label":"PToB0","battery":-1}
```

The label is exactly five ASCII letters/digits/underscore/hyphen for the existing
USB identity format. Battery is `-1` unknown, `0` absent or `1` present. The image
refuses any other device ID. Never infer battery or board compatibility from a
label. Local aliases and the device-ID rules are documented [separately](../security/identity-and-names.md).

```sh
artifacts/deps/venv/bin/python firmware/t096/tools/build.py \
  --deps artifacts/deps --out artifacts/build-rc-01 \
  --profile RC --enrollment artifacts/local/enrollment.json \
  --device-config artifacts/local/device.json
```

Normal GM/RC builds select GM7 for the GM backend. Normal RC GATT, UCS1,
RC9 and relay services remain supported in the same image. `--gm7` is an
optional explicit spelling of that default. DC and PC exclude GM7 and reject the GM selector. See the
[GM7 implementation guide](gm7-implementation.md) for frozen contracts and
current validation limits.

Add `--prefer-rc1` to a normal RC boot image to prefer a locally discovered
one-hop relay when choosing among relays. While following a usable relay,
automatic selection can move to a direct serving GM after eight seconds of
repeated authenticated observations from the same BLE address. The GM's
smoothed locator RSSI must be at least −70 dBm and at least as strong as the
relay's recent locator. Relay acquisition and brief outages retain their
existing retry windows. The handoff waits for existing control work to finish and requires
fresh direct admission. The option lives in the build receipt and uses the same
enrollment and admission checks.

### Recovery after a GM change

The T096 and HT1 receivers share a faster recovery path in automatic
selection. After a previously usable path has been unusable for at least
1.5 seconds, a fresh signed ROLE from a different root or publication boot
can trigger a direct admission attempt. This requires a matching recent
locator at −70 dBm or stronger, an available failover reserve, no active
cooldown in the stream history, and a hop policy that allows direct service.
A forced parent still takes precedence.

When a previously admitted receiver has lost both periodic advertising
sync and its binding, it uses the relay acquisition scan windows to connect
to a direct GM. It listens for 24–32 units every 40–64 units, where each
unit is 625 µs. This preserves noncontinuous scanning and the existing
connection deadline. Initial discovery and bound GM renewals are unchanged.

An authenticated first ACCEPT can arrive with too little source lifetime to
cover the measured round trip, source bound and drift allowance. The receiver
rejects it. A subsequent signed ROLE from the same publication can schedule
a fresh exchange after 400 ms and before six seconds. The rolling start
budget and the single extra start per minute still apply. Neither a ROLE
nor a failed ACCEPT grants time. Client timing requires new admission and
valid physical corrections.

The normal image now selects the breaking [coarse TZ wire](../../protocol/time-zone-v1/README.md):
GM revision 4, JOIN revision 5, and RC control/capability revision 8. GM and RC
must use matching coarse revisions; [W12/N30 ports](../esp32-time-zones.md)
support the same metadata. Check other targets' own guides. Manual CDT
uses ID 2 and offset −300 minutes. Existing authenticated parent advertisements
renew TZ for three advertising periods, independently of precision timing.
Page 1 and the analog screensaver learn the selected authenticated zone and
retain it in RAM for the current boot. Live metadata leases still
expire independently; the cache grants no timing or export authority. Total time
loss hides local conversion without erasing the learned pair; fresh valid
metadata replaces it, and physical boot clears it. Automatic GNSS zone/DST selection and ordered dynamic
updates use these same coarse fields. All participating T096 s need .209 or
newer to receive automatic changes after synchronization. See the
[current automatic-TZ results and remaining gates](auto-time-zone-plan.md#local-209-results--29-october-2026).

Normal GM/RC builds default to `--tz-mode auto` and embed the same US and EU
calendars and display labels. Geographic ambiguity, stale position or an expired
calendar can produce unknown/UTC. For a stationary GM at an unresolved location,
`--tz-mode manual-zone --tz-id 52` follows New York's EST/EDT calendar with no
position lookup. Use ID 2 for Chicago. Use `--tz-mode manual-offset --tz-id 2 --tz-offset-min -300`
only for a deliberately fixed offset. Manual values are explicit and validated;
DC, PC and historical regression images reject these options. Mode, values and
database identity are bound into each private receipt/image. See the
[automatic TZ guide](auto-time-zone-plan.md) and [ID registry](../../tools/time_zones/zones.json).

Use `--profile GM` for a GM cold boot. For a dedicated GNSS/USB device, use
`--profile DC` and omit `--enrollment`; DC rejects group credentials and has no
runtime role switch. See the DC guide for its package command and USB RMS meaning.
The common RC7 owners and USB code are compiled for both GM and RC.
`--development` permits an uncommitted diagnostic build;
its receipt is explicitly not flashable. A deployment candidate requires a clean
local commit and separate review. Do not upload GM/RC output directories: their
headers, ELF, BIN and UF2 contain your group key. DC contains no group key, but
its exact device binding and local package remain private validation material.
Checksums establish identity, not secrecy
or authenticity. The bound build has no USB provisioning endpoint.

Use `--registry artifacts/local/registry.json` to compile your deployment’s shared
[name map](../../registry/README.md). The default is the synthetic public example.
Keep the real map ignored, alongside local enrollment; the receipt records its
hash and preserves a private build snapshot.

Normal T096 GM/RC builds include the portrait System page and boot-local timing
diagnostics. To commission its optional timing checkpoints on a passive-slow
build, verify the exact unit and a blank `0xe3000–0xe4000` page with the guarded
bootloader readback, then use `--timing-checkpoint`. The build receipt binds
this choice. This page has its own write owner and is outside the application,
crash journal, and historical LoRa ledger. [USB diagnostic readout](diagnostics.md#system-timing-history)

## Optional LoRa configuration

The radio selects SX1262 boosted RX gain (`0x08ac = 0x96`) with startup readback
and enables the KCT8103L external LNA for reception (`CSD=1, CTX=0`). TX retains
`CSD=1, CTX=1` and DIO2/CPS control, with18dBm chip drive targeting nominal28dBm
board output. This is configuration, not measured gain or RF power. RSSI is
read at the radio after the front end; no calibrated LNA correction is applied.
The [board reference](https://github.com/meshtastic/firmware/blob/develop/variants/nrf52840/heltec_mesh_node_t096/variant.h)
records the distinct LNA/bypass/TX states; the
[Semtech reference driver](https://github.com/Lora-net/sx126x_driver/blob/master/src/sx126x.c)
defines boosted gain. Both owners reapply gain on reset and use no RX sleep cycle.
Recheck physical endpoint calibration after changing the receive front end;
host gain checks do not qualify an earlier timing correction for that path.

The separately authorized `--lora-fixed500-experiment` requires
`--lora-passive-slow` and matched normal GM/RC images. It selects experimental
schedule8: one922.4MHz/SF11/BW500/CR4/8 PHY, preamble12, explicit header/CRC,
30s SYNC/FOLLOW,360s META and no DISC. It boots requested ON; RX is continuous.
It rejects other lab modes and manual UTC jobs/cap overrides. Reservations
use actual packet costs plus10ms each under90s/h accounting; nominal steady
traffic reserves77.467040s/h. Normal META is due360s after the last confirmed
announcement slot. A real
source-context turnover drains the old transaction and starts a fresh train
with new META after a30s restart hold; an unannounced context retries after a missed launch. Missed
slots do not create catch-up bursts. Ordinary map refreshes, local GNSS changes
while following another GM, and a brief return of the exact same authenticated
source preserve the train and future precision slots. Source withdrawal,
source/capture replacement and active-source stops impose30s without RF after
the last event; additional events restart that hold. Routine formula refreshes
do not impose a hold. A scheduled META may proceed without its pair if
only META fits the remaining cap. Physical faults still inhibit the service.
Fixed500 BLE export uses a current authenticated delivered map with original
control/capture/source expiry. It requires the existing1us acquisition-quality
gate, delivered RMS strictly below1us, remaining commanded phase at most1us and
no servo fault. The strict200ns BLE PLL badge is reported independently; its
reacquisition alone does not interrupt this sparse train. Ordinary passive
profiles still require their existing BLE lock. No RMS-to-UTC bound is implied.

This is an experimental candidate, not the normal LoRa default or an RF
authorization. All packets use HeaderValid capture confirmed by CRC/RxDone;
META conservatively backdates its context observation lease by full airtime.
META processing allows its787,456us full RF airtime plus the original1s worker
budget from HeaderValid; this does not move the capture or extend that lease.
The lab selected-BLE LoRa copy adds a fixed5s margin to original expiry;
duplicate publications cannot renew it and upstream BLE leases are unchanged.
Every T096 Fixed500 build defaults to **+102,931,911 ns** in both GM and RC.
Leave the correction out of node configuration. For a device-bound calibration
build, `--lora-fixed500-event-delay-ns INTEGER` overrides the board default.
An explicit `0` disables it for measurement. The signed correction must be
within one second and is recorded in the build receipt and watchdog binding. It adjusts authenticated
FOLLOW UTC before the receiver fit and delivered map; positive values advance
TX UTC to RX HeaderValid time. Independent PPS never trains the live clock.
Calibration is specific to its measured endpoint/path/configuration and does
not qualify UTC accuracy or range.
In RC, BLE takes over as soon as its authenticated timing is usable, with
LoRa RX still continuous. In GM, a selected LoRa/HOLD watch requires 30
continuous qualified BLE seconds on the same admitted scope before returning to
BLE. Explicit
transmitter OFF/ON can start a fresh initial META/stream/grid, retaining per-boot
airtime debt and replay floors. It cannot bypass a pending physical transaction,
fault or cap. An unconfirmed META stays due on the next eligible30s slot.
Declared faults and eligible TX no-progress request watchdog recovery after300s;
the existing30s parent-watchdog period still bounds the subsequent physical reset.
RX silence/source absence/cap refusal do not start that no-progress timer.
Fixed500 builds include a separate boot-context receiver observer. It exposes
first-pair estimated time, pair-two causal error and cached META/TZ through RF
gaps while the original strict receiver keeps its live-grant deadlines. The
receipt binds this display-only behavior explicitly; native inspection requires
the compiled and linked implementation within the existing memory/stack limits.
Read the changelog and exact private deployment scope before hardware work.
Run its actual owner/core/driver synthetic checks offline:

```sh
python3 firmware/t096/tools/lora_fixed500_tests.py \
  --deps artifacts/deps --out artifacts/fixed500-check-01
```

Select `--lora-passive-slow` plus one exact `--lora-transmitter-factory` for the
[current passive wire3 design](lora-protocol.md). Use the same designated binding
on all devices. It identifies the privately verified default transmitter, never selects a
runtime mesh or automatically enables another emitter. Do not pass a nonzero `--lora-backup-transmitter-factory`: the RAM
cohort rejects automatic backup TX. Local authenticated discovery and current
source admission remain required. DC/PC reject passive variants.

The slow image requests LoRa ON at boot. Listeners receive in GM and RC profiles;
GM participation does not suppress passive RX. The designated device transmits
only in GM profile with an eligible source: qualified own-GNSS time or fresh
authenticated locked BLE time from another GM. It need not be the serving GM.
Build with `--lora-boot-rx` to make even the designated transmitter boot in RX.
This keeps the configured transmitter identity and manual TX capability; reboot
returns that image to RX. The override applies only to ordinary passive slow
GM/RC builds.
`--lora-boot-tx` explicitly boots a normal passive-slow GM image into local TX,
including a device that is not the configured transmitter. It preserves mesh
priority, enrollment and eligible-source/airtime gates. It is mutually exclusive
with `--lora-boot-rx`; RC/DC/PC and other experiment modes reject it.
The LoRa submenu can explicitly switch a GM from RX to TX; changing GM/RC
profile alone does not promote an RX-default radio. The radio closes before a
role change, with airtime debt, cooldowns and replay floors retained. Reboot
restores the image’s TX/RX default, including the explicit RX override. Updated ordinary slow receivers
accept authenticated field emitters with four non-evicting per-emitter replay
slots per boot. Older pinned receivers need a compatible update.

Slow uses30s precision,120s discovery, unchanged300s META, a4s bootstrap guard
and108s/h (3%) per-boot engineering accounting. Schedule3 requires matched
receivers; earlier schedule2 images reject its packets. The7s SYNC offset
and700-unit delay validator remain. The [soak guide](lora-soak.md)
separates ordinary reception qualification from [manual UTC jobs](lora-utc-diagnostic.md).

Fault-only diagnostics can append before radio startup to a separate16-slot
journal, preserving occupied/torn/foreign records with no erase or runtime
writer. See [durable readout and limits](diagnostics.md#fault-only-reset-retention-and-durable-readout).

All mutable operational state is RAM-only. Physical boot starts zero airtime,
a fresh random seed and clean cursor/serial/pending/fault state. Service/profile/
source changes within the boot retain accounting and cooldowns. No ledger
provisioning, silent-hour proof, historical-state restore or journal erase
belongs in installation. Preserve historical tail bytes and existing protected
app-tail, credential and recovery bounds; the executable ends before 0xd7000.
No cross-boot airtime enforcement or FCC compliance is claimed. Resolve actual
RF mode, antenna and authorization before any separately scoped transmission;
see [range/compliance considerations](lora-protocol.md#range-and-fcc-compliance-considerations).

`lora` queries detailed role/source/radio state; `lora-diag` is compact.
Passive images also report bounded `#R2_LORA` state changes and minute status
on a connected console. Completed-pair age distinguishes a live train from
enabled hardware. The analog TX mast is orange while enabled and waiting;
blue requires current source permission and a recent completed timing pair.
It also requires matching context, current send permission and reserved or
available pair budget. The source gate is named in notes and compact diagnostics.
`lora 00/01` changes the current role's volatile request. The LoRa submenu
selects RX or GM-only TX and toggles that role's request. An ON
request proves neither RF activity nor valid time. A 2 s hold opens the menu;
taps move and another hold selects. [Button controls](../../firmware/t096/README.md#button-controls).

For finite fast lab work, choose `--lora-passive-fast` instead of slow with the
same exact transmitter binding. `RAM_LAB_4_12` boots OFF; `lora 01` selects at
most 15 min of 4 s precision/12 s META under a 1080 s/h engineering cap; `lora 00`
closes it. Fast work cannot qualify slow operation. Both passive schedules
reject RTT commands and grant no normal RC7/RC9, GM or USB timing authority.

### Finite bandwidth characterization

For separately authorized timing experiments, add `--lora-bw-experiment` to
`--lora-passive-fast` on matching normal GM/RC images. It rejects slow, DC/PC and
non-timing diagnostic builds. `RAM_BW_AB_4_12` boots OFF and permits one explicit
240s `lora 01` arm per boot; repeated ON cannot extend it, and OFF prevents rearm.
Do not enable it during installation: prepare both exact devices and capture
first, then arm the receiver and the designated source. No frame may be reserved
past the original arm deadline. A host disconnect does not renew the arm.

Experimental authenticated schedule5 is rejected by ordinary fast/slow images.
The SYNC cursor divided by2 selects repeating A/B/B/A slots: A is SF7/BW41.67,
B is SF7/BW500; FOLLOW uses the same arm. DTS stays SF12/BW500, with the same
4s/12s lab cadence, CR4/6, preamble12, power and capture endpoints. Both arms use
the per-packet SX1262 modulation workaround. Original source/finish/RF/capture
and watchdog gates,64-hop ordering and20s channel cooldowns remain in force.
Reservations charge the conservative narrow durations for both arms; the
production P30/D120/M300 configuration and108s cap remain unchanged.

The common experimental grid starts400ms after a source second, probing original
BLE grant room observed in prior characterization. Both arms use the same phase;
ordinary images retain200ms. The45ms late gate and50ms finish pad are unchanged.
The bounded-grant host model checks400ms admission and a200ms negative control;
it does not prove the physical source will repeat the modeled grant phase.

Full `lora` and compact diagnostics label the experiment and ABBA rule. Packet
audits retain cursor/channel and actual PHY:1 DTS,2 narrow precision,3 wide
precision. Lab-only `audit_rf` rows pair each audit with RSSI in half-dBm, SNR in
quarter-dB and an explicit packet-status-valid bit. Retain unknown metrics.
Save original SYNC events and adjacent independent PPS, offered,
received, unbracketed and missing counts. Report each arm's raw mean, uncentered
RMS, centered variation and tails separately, plus time/crossover and channel
populations. Different hop channels are a confound in a short run. This is raw
endpoint characterization; it does not qualify30s holdover or UTC accuracy.
Keep images private, follow normal build retention and exact-device readback,
then restore the identified approved normal images and settings.

```sh
python3 firmware/t096/tools/lora_bw_experiment_tests.py \
  --deps artifacts/deps --out artifacts/lora-bw-check-01
```

When neither passive option is selected, the historical
[RC8 wire5 implementation](../../protocol/rc8/README.md) remains a distinct
build configuration. Its default zero transmitter binding leaves LoRa hardware
off. Its source-opened RTT and `lora-rtt` lab controls do not apply to wire3.
Do not mix these protocols or infer compatibility from shared target hardware.
Native inspection retains existing owner/controller/USB/stack and linked-resource
gates; software checks do not qualify range or absolute UTC accuracy.

## Optional BLE transmit power

For controlled link tests, the normal GM/RC builders for T096 and HT1
accept `--ble-tx-dbm` with 0, 4 or 8. This selects the controller default
for all Bluetooth transmissions in the image, including after a role switch.
Omit the flag to keep the board default. Inspection checks the resolved
Zephyr configuration against the receipt. The configured value does not
measure radiated power. Check the board and local operating limits before use.

## Optional BLE channel classification

For controlled coexistence tests the T096 and HT1 builders accept
`--ble-channel-map` followed by five lowercase hex bytes in HCI order.
Bit zero of byte zero marks data channel 0 usable. Leave the upper three
bits of byte four clear and enable at least 21 channels. For example,
`ffffffff1f` explicitly enables all 37 channels. This setting applies
controller-wide before Bluetooth readiness, including locally created
periodic trains, and overrides automatic relay classification. A peer's
periodic sync still follows the peer's map. Check the observed TX channels
before interpreting the results. Omit the option for normal operation.
The receipt, watchdog binding and retention group include any override.

Without an override, a cold GM surveys local energy before creating a
periodic train. It prioritizes channels missing samples or phase coverage
at 100 ms and 102.4 ms. The second half revisits channels covered in
the first half. A new sample on a channel missed in the first half
cannot establish persistent interference. After coverage, extra samples
are balanced up to 48 per eligible channel per half. Each half runs for
30 seconds and extends in one-second steps up to 120 seconds, aiming
for 32 readings and phase coverage on all 37 channels in each half.
Only channels with at least 12 readings and seven of eight phase
bins at both periods in both halves can be excluded. Initial local GM
transmission waits for this survey (up to four minutes, overlapping GNSS
acquisition). Source admission still applies independently. A standby
can inherit the active leader's map without waiting for a local survey.

The selector ranks persistent activity by the lower busy fraction of the
two halves. A single channel needs at least 12.5% in both halves. For a
pair of adjacent frequencies, each needs at least 8% and four busy readings
per half. Groups of three or more need at least 6% per channel in each
half. Both group rules require at least 24 samples per channel per half.

To detect wider interference with quiet gaps, the selector also ranks
up to two nonoverlapping groups of eight consecutive data channels.
These groups cannot cross advertising channel 38. Each half needs phase
coverage and at least 24 samples on every channel in the group, with
at least two busy readings on each of three or more distinct channels.
The lower of the two group busy fractions sets the minimum score for
each member, including any quiet gaps.
The selector keeps at least 21 data channels and requires a five percentage
point difference from the quietest covered channel.

In the common T096 and HT1 images, a new relay train uses the controller
channel map observed with the latest accepted parent correction. The map
must contain at least 21 data channels and no reserved bits. Otherwise
the controller keeps its default for the new train. This metadata cannot
authorize a parent. A withdrawal or train change discards it. The override
covers only periodic allocation and leaves existing trains and global
Bluetooth classification alone. Check each transmitting hop separately.

An energy survey at the GM can miss interference at a receiver. Compare
receiver `diag 0300` through `diag 0309` deltas on a stable path with
the GM's sampled `radio-audit` transmissions before choosing a test map.
Avoid treating a local test map as a deployment default.

## Optional controller diagnostics

Add `--controller-diagnostics` to a normal GM/RC build for unsolicited timing
and controller console streams. It defaults off; DC/PC reject the option. The
receipt, generated build identity, watchdog binding and
`controller_diagnostics:true` status distinguish this image.

Ordinary images retain explicit timing queries, the bounded journal, watchdog,
and quiet failure-only snapshots. They do not emit periodic controller/timing
streams. The verbose variant preserves the seven-entry controller FIFO and
existing resource reserves; it is an observation variant, not a controller
failure workaround. Use normal, nonoptimized Python so build-generator assertions
remain enabled.

See the [controller canary](diagnostics.md#controller-prepare-canary),
[host-retirement snapshot](diagnostics.md#disconnect-host-snapshot-source153),
[controller failure snapshot](diagnostics.md#controller-failure-snapshot-source155)
and [prepare-FIFO capture](diagnostics.md#prepare-fifo-failure-only-capture-source156)
for decoding requirements and UNKNOWN handling. Compare exact ordinary and
verbose images under the same placement, roles and observation cadence before
attributing a field failure to diagnostic load.

## Checks

Recheck an existing build with the dependency environment (which includes
pyelftools). The inspector reads files only; a passing result does not authorize
installation:

```sh
artifacts/deps/venv/bin/python firmware/t096/tools/inspect_build.py artifacts/build-rc-01
```

Run the complete production-body host suite and provisioning/console checks:

```sh
python3 firmware/t096/tools/test.py --deps artifacts/deps
python3 -m unittest discover -s firmware/t096/provisioning -p 'test_*.py' -v
python3 -m unittest discover -s firmware/t096/tests -p 'test_console*.py' -v
```

Use a recent LLVM clang (the cutover checks use the installed Homebrew LLVM);
Apple's system clang sanitizer runtime is not the validated runner. The host
runner selects Homebrew LLVM when available; use `CC` to select another compiler.
Keep each output directory fresh. Focused runners and their invocation examples
are retained with the relevant [release notes](../../firmware/t096/CHANGELOG.md)
and [diagnostic schemas](diagnostics.md).

For the GM7 source snapshot ordering and original freshness gates alone:

```sh
artifacts/deps/venv/bin/python firmware/t096/tools/gm7_source_order_tests.py --deps artifacts/deps --out artifacts/source-order-01
```

For LoRa diagnostic framing across RX/TX switches and USB suspend handling:

```sh
python3 firmware/t096/tools/lora_diagnostics_tests.py --deps artifacts/deps --out artifacts/lora-diagnostics-01
python3 firmware/t096/tools/lora_console_note_tests.py --deps artifacts/deps --out artifacts/lora-console-note-01
python3 firmware/t096/tools/usb_debug_tests.py --deps artifacts/deps --out artifacts/usb-debug-01
python3 firmware/t096/tools/usb_suspend_tests.py --deps artifacts/deps --out artifacts/usb-suspend-01
python3 firmware/t096/tools/usb_host_resume_tests.py --deps artifacts/deps --out artifacts/usb-host-resume-01
python3 firmware/t096/tools/usb_awake_control_tests.py --deps artifacts/deps --out artifacts/usb-awake-control-01
python3 firmware/t096/tools/usb_health_tests.py --deps artifacts/deps --out artifacts/usb-health-01
python3 firmware/t096/tools/usb_common_boundary_tests.py --deps artifacts/deps --out artifacts/usb-common-boundary-01
python3 firmware/t096/tools/usb_lifecycle_boundary_tests.py --deps artifacts/deps --out artifacts/usb-lifecycle-boundary-01
```

The optional `--usb-awake-control` build flag is a diagnostic control for normal
GM/RC images. It keeps the PHY awake during actual bus suspend, which increases
suspended USB power use. Bus suspend callbacks, USB source withdrawal/expiry,
DMA ownership and fresh-frame resume remain active. It does not drive remote
wake. The mode appears as `usb_awake_control:true` in runtime status and has a
separate build identity and artifact retention group. It is default-off and does
not establish a fix for the TX-associated USB outage.

The USB suspend runner checks the pinned driver lifecycle against a synthetic
silicon model, including a disabled-workaround negative control. It does not
reproduce or establish the cause of a physical USB outage.
The host-resume runner delivers explicit fresh frames and PHY-ready events to
the generated suspend and interrupt bodies. It checks stale-frame refusal,
endpoint/DMA fences, restored interrupt masks and absence of remote-wake drive.
These synthetic boundaries do not establish the physical outage's trigger.
The health runner also checks awake-bus frame freezes independently of queued
work, suspend/unplug exclusions, counter wrap and resumed low-power mismatch.
A silent suspended PHY without observable host activity remains indistinguishable
from legitimate idle suspend; these checks do not establish recovery from it.
The console-note runner tests both radio roles against a closed cached DTR,
reopening, queue refusal and a close race. Removing the reader guard is its
negative control. This checks optional diagnostic work, not USB outage causality.
The debug runner tests both UI workers' actual System-page saver predicates,
read-only register sampling and complete hexadecimal glyph rendering.

Tests exercise production C bodies with explicit fake hardware boundaries.
Native inspection separately checks linked resources, stack budgets, generated
controller hashes and translation-unit membership. Neither check qualifies
physical timing, radio coexistence, sustained HOT operation or UTC accuracy.

## Hardware update boundary

No general public flasher is shipped yet. The
[cutover validation](cutover.md#attached-unit-validation) used a local reviewed
maintenance/update harness with exclusive ownership, fresh source/boot/silicon
binding, app-only writes, exact protected-region checks, rollback, actual
application readback and supported return. Do not substitute a mass erase, raw
debugger write or guessed bootloader command. Public installation/recovery
instructions require their own generic-device acceptance.

Explicit maintenance drains owners and accepts commit inside the original READY
deadline. The subsequent hardware watchdog reset can take 30 seconds. Exact-device
update tools must use a finite post-commit enumeration allowance that accommodates
this latency. Do not retry prepare/commit or extend their original deadlines
while waiting for the bootloader.

The [GM acceptance plan](gm-standby.md#development-checkpoint-and-remaining-acceptance)
keeps installation, reset latency, source qualification, HOT renewal and physical
multi-device observations as separate checks. Release records and simulations
provide context; they do not authorize hardware operations.

Native inspection preserves the absolute 1,024-byte unallocated RAM floor,
existing stacks, buffers and owner/controller/USB reserves. It checks the
selected LoRa, menu, time-zone and display additions against their linked
baselines. Per-candidate inspector output records actual resources;
[dated allocations](../../firmware/t096/CHANGELOG.md) are historical checks,
not runtime stack, endurance or hardware acceptance.

### Finite non-timing TX diagnostic

For separately authorized PHY/scheduler fault isolation, add
`--lora-tx-diagnostic` to an own-device `--profile GM --lora-passive-fast` build.
The exact `--lora-transmitter-factory` must equal the device configuration's
verified factory ID. This option is excluded from production slow, RC, DC and PC
builds and is bound into the receipt, compiled configuration and watchdog hash.
Its secondary class is `RAM_DIAG_4_12`. Keep the enrolled image local and use the
normal artifact retention and exact-device installation/readback procedure.

The diagnostic boots with LoRa OFF. After verified installation/readback and the
short 4 s bootstrap guard, `lora 01` permits one
36 s arm per boot. Repeating ON cannot renew it; OFF ends it and prevents another
arm until a separately authorized reset. It has a 72 s rolling-hour total cap,
starts with zero current-boot airtime and reserves less than 12 s of new airtime. The owner
stops admitting reservations that cannot finish their original complete frame
before expiry. A host disconnect cannot leave a 15-minute laboratory run active.
Channel cooldowns begin after actual or conservatively possible current-boot RF.

The test uses local monotonic phase, physical capture and the existing production
PHY, lengths, hopping and scheduler. It requires no GNSS and exports no UTC. All
frames begin with invalid `DX` bytes and contain no production context or timing
authentication tag; normal decoders reject them. LoRa reports `time_valid:false`,
`choice: 0` and `tx_diagnostic:true`. BLE GM operation retains its normal source
requirements. This mode measures TX mechanics, not client timing or UTC accuracy.

## Isolated RC relay cadence test

The optional `--rc-diversity` switch on the T096 and HT1 RC builders
requires a matching test cohort. The GM remains on SID 12 at 16 Hz.
Relays and their receivers use SID 15 at 32 Hz, with four 7.8125 ms phases
per 31.25 ms frame. This adds independent physical transmissions between
ordinary correction opportunities, with higher radio and processing load.
Each relay transmission needs its own captured TX and authenticated follow-up.
No event is synthesized. Slot clearance still subtracts the full reservation.
The drift correction limit remains 8 µs per 62.5 ms or slower.

Ordinary RC receivers expect SID 12 from relays. Keep this test out of mixed
deployments because a discovery hint does not negotiate the train interval.
Remove the option on both sides to return to normal relay scheduling. GM
election, the 500 ms minimum fit span, inherited age limit, rolling quality
requirement and grant deadlines are unchanged. At 32 Hz the four-entry RX
diagnostic ring covers 125 ms. Record missing observations and keep the
per-channel counter deltas for totals.
