# Build and onboard N30 RC

Copyright (c) 2026 Jonathan Yantis. MIT.

Native builds [clean compiler output and retain the latest two image bundles](../firmware-storage.md)
per device/profile, with installed/recovery pins preserved.

For experimental PToB 1.0 Standard BLE reception, use the [common RC build](../firmware-setup.md#w12-and-n30-on-existing-p1-storage)
on an existing P1 app0 layout. A different partition table requires separate
migration review. The device-bound commands below use a different build path.

Read [the target README](../../firmware/n30/README.md) for capabilities, board
profiles and limits. Release history is in the [changelog](../../firmware/n30/CHANGELOG.md); this guide
describes current setup, controls and diagnostic contracts. These commands build or inspect files; they do
not connect, flash, start a serial reader or operate a device.

Main-cadence source selection and retained CRC state/parent diagnostics are
defined in the [dual-timing state-machine guide](dual-timing-state-machines.md).
Run its model suite and the production native-owner regressions before
installation; source/observer sequences are distinct from hardware qualification.

BLE acquisition recovery uses
`N30_NEARBY_NO_CORRECTED_PROGRESS15S_BOUNDED_REBIND_V1`. A recent eligible
locator or authenticated current-parent PA can schedule a BLE-only rebind after
15s without a newly matched physical correction. The worker waits for existing
bounded admission/create work, drains the exact old owners within the original
2s deadline, and requires fresh authentication. Successful physical progress
resets the timer. In full listening with an explicit relay selector, advancing
authenticated publications in the admitted epoch retain the receiver through a
correction gap until silence, lease expiry or replay context expiry. This
reservation supplies no time and scheduled renewal remains due. LoRa time cannot reset the
BLE progress timer. Explicit OFF, actual faults, missing
eligible parents, RC9's independently admitted fallback and operator selection
constraints retain their own policies. Failed drains remain faults. Capture
records retain the recovery count without expanding the ordinary status frame.

`N30_GM_TRIAL_AFTER_USABLE_ADMISSION_V1` starts the GM fitting trial only after
a usable authenticated binding. An attempted or authenticated no-time first
peer cannot suppress fresh alternatives for60s. Once bound, the original
fitting trial and qualification remain in force.

`N30_COARSE_JOIN200MS_FULL_RTT_GUARD_V1` permits a coarse direct-JOIN bootstrap
with less than200000us uncertainty. This receiver-local ceiling avoids rejecting
valid delayed exchanges that exceed the legacy100ms coarse budget. The250ms
exchange TTL, authenticated current-exchange checks, full causal RTT/source-bound
expiry subtraction and replay enclosure remain mandatory. The actual computed
uncertainty is retained; no JOIN grants precision lock or corrects the physical
fit. The shared legacy API retains its100ms ceiling for other targets. The build
receipt records `ble_bootstrap_uncertainty_limit_us=200000`.
The current `N30_USABLE_GM_TRIAL_SHARED_COOLDOWN_V2` also mirrors the original
five-second unusable-admission cooldown into selection. A stronger cooling
candidate cannot suppress fresh weaker alternatives during that interval.

`MAIN_QUALIFIED30S_PAUSE_PERMISSION1500MS_LORA_RETURN_V5` requires30s of
same-scope qualified BLE time; permission-only gaps below1.5s pause that dwell.
Longer gaps or hard fences restart qualification. It retains the BLE
return dwell while qualified LoRa is live. Expired/unqualified LoRa HOLD yields
to already authorized settled BLE immediately; cached observer time cannot
outrank that recovered primary clock. Source/quality gates are unchanged.

GPIO0 uses one watch-menu gesture on every page: release before **2000 ms**
for a short press; hold **2000 ms** to open the menu. Release the opening hold,
then tap to cycle enabled rows or hold another 2000 ms to select once. Exit or
5000 ms idle returns to the invoking page, with no idle timeout while held.
Raw release timing prevents 40 ms debounce from turning a short press into a
long one. Parent AUTO/RELAY reception remains separate from the RC-only role.

Power Off requests the original two-second BLE/LoRa/capture drain. The display
worker acknowledges that it has stopped I2C and rendering before power pads
change ownership. After GPIO0 is released for 40 ms, ESP32-S3 enters deep sleep;
a fresh press wakes by rebooting. Failed drain, display-stop timeout or power API
cannot become successful shutdown. The reviewed VEXT36 OFF, OLED reset21/I2C17/18
LOW and SX1262 reset12 LOW levels remain; no GNSS route is added.

BLE RX OFF parks only the BLE owner and preserves the independent LoRa policy
and fine-clock owner. AUTO starts LoRa RX immediately while parked, without
changing explicit KEEP ON/KEEP OFF choices. BLE and RC9 time and cached BLE
pixels become ineligible; missing LoRa time cannot arm the no-time restart
timer. Actual fault/maintenance fences remain. BLE RX ON uses the existing
fresh client-admission API and the30s qualified BLE clock-selection
dwell; old timing authority
cannot resume. Menu LoRa OFF/ON requests explicit volatile
KEEP OFF/KEEP ON. AUTO and KEEP ON receive continuously, including while BLE
is selected. `lora auto` restores AUTO, the boot default unless P1
enrollment requests continuous reception or OFF. No LoRa TX mode exists.

LoRa AUTO is continuous independent reception; a BLE-owner fault does not
withdraw it. Explicit all-OFF, maintenance, power-off and actual LoRa faults
retain their drains. BLE fault supervision is unchanged. N30 reserves eight
ordinary observer-line slots (overflow/expiry counted), with the original
priority CRC frame buffers and response deadlines.

A screensaver wake click consumes the complete gesture and keeps its page.
LoRa dials show `30s` for LR, `15s` for MR or `5s` for SR. BLE dials retain their received
correction rate. Learned authenticated BLE/LoRa timezone offsets remain in display-only RAM for the boot
session, including across source expiry. New metadata updates the preference;
reboot starts at UTC until metadata is learned. Timing permissions still expire.

The finite engineering `lora hold60` console request stops steering the
delivered LoRa model for60s while independent RF observations continue. It
requires the ordinary fresh exact-identity/ticket guard, a trained reference at
most10s old, and an original physical/META grant that outlasts the interval.
Diagnostics disclose actual admission, immutable T0 grant, completion/abort and
separate actual60s errors. An accepted request is not proof that the worker
started it. New RF pairs cannot renew the held grant; context/capture/OFF/fault
and source expiry still withdraw output. This is an actual model-delivery HOLD
test, distinct from analytic frozen60s statistics and calibrated physical
output/UTC accuracy. It never runs at boot or from normal AUTO policy.

Run input, shutdown and display ownership checks offline:

```sh
python3 firmware/n30/tools/power_tests.py --out artifacts/n30-power-tests
```

Host checks and renderer previews do not measure battery lifetime, off-state
current, physical button feel, wake or independently measured timing accuracy.

Normal BLE recovery uses the shared [AUTO RC9 recovery policy](../w12/rc9.md#auto-client-return-to-normal-ble) without waiting for a six-minute fallback lease.

N30 shares [GM successor recovery](../w12/build.md#gm-successor-recovery)
with W12. Its build receipt identifies the revision-3 control consumer and
three-second advisory recovery preference; enrollment and calibration are unchanged.

An RC7 receiver can retain its current authenticated acquisition during a
timing-permission gap while physical packets remain fresh within 250 ms and
the original 15-second corrected-progress budget is open. This preserves
reception only: FOLLOW and timing output expire at their original deadlines.
Silence, replay-context or lease expiry, ownership loss and exhaustion of the
progress budget require fresh acquisition through the existing owner drain.

`N30_TRAINED_ACTUATOR_30S_FRESH_PAIR_V1` preserves the trained actuator during a bounded handoff. After direct GM
loss, the display keeps the last trained clock in HOLD through a new coarse
JOIN. Only a new authenticated, physically matched correction seeds its running
actuator, preserving UTC continuity and the learned rate across GM counter
origins. The successor receives fresh fit points, quality and signed permission;
old lock evidence and source authority never transfer. The existing1ppm fine
slew below2us and bounded acquisition steering above it remain unchanged.
Reuse ends30s after the old original's physical counter value, without renewal
by polling or JOIN. Missing training, backward counters, expiry and a gross
time step retain the ordinary acquisition/fencing path. This applies to N30's
direct GR3 path; W12/SS3 and relay fitting retain their existing behavior.

Run the handoff model and production-owner checks offline:

```sh
python3 firmware/n30/tools/gm_successor_tests.py --idf "$IDF_PATH" \
  --out artifacts/n30-handoff-tests
```

These checks establish software continuity and permission fences, not measured
RF handoff latency, calibrated UTC or physical output precision.

## Public dependencies

Use the same pinned ESP-IDF v5.5.5 and Xtensa GCC14.2.0 release as
[W12](../w12/build.md). The N30 builder verifies the public SDK commit, controller,
GPTimer ABI and compiler banner. No private sibling checkout is needed.

```sh
python3 firmware/n30/tools/dependencies.py --dest artifacts/n30-deps/esp-idf
export IDF_TOOLS_PATH="$PWD/artifacts/esp-tools"
artifacts/n30-deps/esp-idf/install.sh esp32s3
. artifacts/n30-deps/esp-idf/export.sh
```

A verified existing public SDK cache can be supplied with `--idf`. Component
manager downloads are disabled. ESP-IDF and linked component notices retain
upstream terms. macOS is the current build host; clean-OS/other-host validation
is pending.

## Offline previews and tests

These require a C++20 host compiler and Python, without enrollment or ESP-IDF:

```sh
python3 firmware/n30/tools/preview.py --out artifacts/n30-preview --alias N3-1
python3 firmware/n30/tools/tests.py --out artifacts/n30-tests
python3 registry/test_registry.py
```

Use fresh output directories. `--alias N3-2` generates the other reserved name.
Previews include all four pages, separate dual RF clocks and LoRa OFF/ON/fallback/fault states, BLE/RC1/RC2 savers at all three moving positions,
RC3 and RC4 Precision pages in both rotations, minimal header-only PPS-on/off frames at all three positions, and
relay-only/pending main-page examples. They are native64×128 PNGs from the actual firmware renderer. Preview receipts
record source/fixture hashes and synthetic scope. The tests cover both8192-pixel
rotations, bounds, unavailable/fault/expired states, input/wake/idle behavior,
activity scope reset, no-GPS inputs and shared-map collision rejection.

## Onboard an identified clock

Do this only after independently verifying the exact device's factory MAC.
Do not substitute advertised BLE addresses or select a unit by alias.
Keep the existing shared map in an ignored owner-only local path. If creating a
new group, first follow [group setup](../GETTING_STARTED.md); do not replace an
existing deployment registry with the synthetic example.

```sh
python3 firmware/n30/tools/onboard.py --alias N3-1 \
  --factory-mac "$N31_FACTORY_MAC" --rotation cw \
  --registry artifacts/local/registry.json --out artifacts/local/n3-1-onboarding
python3 firmware/n30/tools/onboard.py --alias N3-2 \
  --factory-mac "$N32_FACTORY_MAC" --rotation cw \
  --registry artifacts/local/registry.json --out artifacts/local/n3-2-onboarding
```

The tool performs no device read: these environment variables must come from
independently verified factory identity. Actual MACs belong only in ignored local device/registry records.
Each transaction validates the whole map, preserves existing rows/UUIDs, refuses
reassignment, writes `device.json` and a receipt, and atomically replaces the map.
`ccw` selects the opposite mounted orientation. Confirmation of orientation is a
hardware gate, not inferred from the product photograph. Share the same final
map with T096, W12, SS3 and macOS builds. Existing images are not changed by a map
edit. The registry grants no membership, timing authority or installation consent.

## RC9 fallback

The independent RC9 client is available in N30 builds. BLE100 builds with
`--estimated-relay --lora-rx` can also supply RC9 from their local authenticated
LoRa fit. The [RC9 guide](rc9.md) covers source priority, expiry and unknown
bounds. RC9 operates independently of the BLE and LoRa clock estimators.

Current coarse and corrected permissions are mandatory for
AUTO's BLE-lock input, but projects one-second quality against the original
replay anchor. The `ble_locked` LoRa diagnostic is the worker's actual input.
This changes radio policy only; UTC expiry and the180s dwell remain original.

## Startup and acquisition

The BLE host starts before OLED reset and I2C initialization. Only the display
worker holds the PToB splash, for1500000µs from the first successful transfer.
Current settled direct BLE or RC1 through RC4 lock with internal causal RMS strictly below1000ns
ends it early; stale, HOLD, unknown RMS, LoRa and functional RC9 cannot do so.
The first normal frame uses the latest clock publication. The software deadline
is observed by the10ms display worker; OLED transfer/scanout adds latency.

A fresh eligible GM locator bypasses N30's initial3s and ordinary40ms collection
waits. The existing native owner cancels scanning before initiating a new JOIN.
Discovery supplies no authenticated time. Freshness, consumed locators, failed
parent cooldown, named/relay-only choices, admission budgets, source expiry and
live-parent protection remain. Relay discovery retains its original startup
observation window, and W12's collection behavior is unchanged.

The ordinary N30 tests cover splash boundaries, early cancellation, renderer
bounds and both N30/W12 selection policies. The native scheduling suite above
includes `n30-startup-gm`, which checks actual scan cancellation and same-poll
fresh admission without granting clock authority. These software regressions
do not establish physical boot-to-lock time or calibrated UTC accuracy.

## RC3 and RC4 bench preparation

The N30 accepts the connected revision 9 capability for RC3 and RC4 after authenticating the advertised relay. The request and response bind the full path to that exchange. BLE100 estimated relay can append a publisher through RC4. A client following RC4 cannot append another hop. The existing four phase positions repeat every 62.5 ms. Deep receiver maps expire at the earlier of signed permission and 750 ms of combined inherited and local age.

Run the N30 receiver and publisher fixtures with the same codec configuration as the firmware. The fixtures exercise real encode, decode, map and phase-selection code with synthetic inputs.

```sh
IDF_PATH="$IDF_PATH" python3 firmware/w12/tools/rc7_permission_e2e.py \
  --sdk "$IDF_PATH" --tz --model-only --out artifacts/n30-deep-wire
```

For the experimental fine-clock relay, add `--deferred-followups` to
`--estimated-relay` with the device's reviewed fine-clock profile. At RC2
through RC4, the relay may form a correction for an earlier selected event
after it verifies the preceding physical parent original. The 250 ms pairing
window, 500 ms cumulative age, signed deadlines and four-projection screen
still apply. `tx_deferred` counts newly formed estimates since boot. A formed
estimate can expire before the next carrier or miss the child entirely.

When the controller selects a committed count-zero packet at these depths,
the relay can prepare a new publication number for the next scheduled carrier.
It waits until 37.5 ms into the existing 62.5 ms frame so a newly verified
correction can take priority. Distinct authenticated bytes let receivers
distinguish successive physical originals. A count-zero publication supplies
no correction and extends neither the grant nor the clock deadline.

In the diagnostic status row, `tx_refusals` encodes 24 consecutive eight-digit hexadecimal counters in network reading order. Each refused controller decision increments one boot-local saturating counter. Read two frames from the same boot and compare their differences with the change in the second `tx4` field.

To decode a measurement interval from two saved, parsed diagnostic frame objects, run the offline comparison from the repository root.

```sh
python3 firmware/n30/tools/tx_refusals.py before-frame.json after-frame.json
```

Each input contains the console parser's `begin` and `rows` objects. The decoder checks device, image and boot identity, counter saturation, monotonicity and the refusal total before reporting interval counts. For the endpoint score, use the receiver's own holdover counter and elapsed time after signed-route acquisition.

| Zero-based indices | Refusal reasons in order |
| --- | --- |
| 0–4 | Selected bank verification, no clock bracket, four-projection check, channel selection, unexpected estimator state or uncertainty |
| 5–10 | Event time, packet decode, publication number, missing snapshot, snapshot route, snapshot origin |
| 11–16 | Snapshot time, snapshot age, snapshot grant, standby publication, queued publication expired, withdrawn publication |
| 17–23 | No current map, tick order, local original age, cumulative forwarding age, before grant, expired grant, suspended map |

For current-map refusals, the counter records the first applicable condition in the listed order at the worker decision. An expired age or grant remains visible after the map was suspended. The clock projection diagnostics in `tx4` further distinguish missing readings and excessive spread within index 2.

For a deep comparison, record both the receiver's time source and the change in its event counters over the full post-admission interval. On N30, `map_expiries` counts transitions across the corrected-map deadline, including signed permission and inherited age. The T096 reference counter increments when the time since its last local discipline crosses the holdover limit. Divide its change by the observed minutes at that depth to compare with the W12 reference. Count sampled BLE availability separately, since a valid map at poll time can hide expiries between polls. [W12 reference rates](../w12/long-timing-chains.md#reproduced-outcomes) · [N30 comparison](../../firmware/n30/CHANGELOG.md#comparison-with-both-n30-relays-on-0282)

In the lab, check receipt identity, admitted depth, selected source and correction expiry separately for RC3 and RC4. Record failed acquisitions, time under observation and accepted corrections. The first mixed-target run observed a leaf renewing RC4 across its original lease. Its selected source frequently returned to LoRa. Sustained availability and independently measured PPS remain open. See the [N30 bench results](../../firmware/n30/CHANGELOG.md#mixed-target-bench-observation-5-december-2026).

## Native build

Supply the existing group's ignored enrollment; see [PSK setup](../security/psk.md).
There is no N30 GNSS input/profile option. There are no arbitrary pin overrides.

```sh
python firmware/n30/tools/build.py --idf "$IDF_PATH" \
  --out artifacts/n30-n3-1-offline --profile RC --listening-percent 100 \
  --enrollment artifacts/local/enrollment.json \
  --device-config artifacts/local/n3-1-onboarding/device.json \
  --registry artifacts/local/registry.json --development
python firmware/n30/tools/inspect_build.py artifacts/n30-n3-1-offline
```

Repeat with N3-2's device file and fresh output directory. BLE50 accepts
`--listening-percent 50` and is client-only; `--estimated-relay` requires100.
Development receipts identify dirty sources. Default N30 builds are
`OFFLINE_NOT_FLASHABLE`, even from a clean commit. `--commissioning` produces a
`COMMISSIONING_CANDIDATE_PHYSICAL_UNKNOWN` only from clean committed sources; it
never authorizes hardware itself. A separate exact-device review must bind the
operator scope, physical identity/security/flash, selected factory app slot,
ROM recovery, protected-prefix comparison, app-only bounds and actual readback. Outputs contain enrollment
keys and remain private/ignored. Inspection verifies identity/configuration;
it cannot promote an offline build to deployment approval.

The application is bounded to the existing1MiB slot starting at0x10000 with a
64KiB protected prefix, on an8MiB flash configuration. Those are the proposed
application layout, not a statement about incoming factory partitions. No first
installation is permitted on the assumption that Meshtastic has that layout.

## Arrival gates (retain separate outcomes)

1. Identify each physical board, factory MAC, revision, flash, USB bridge/console,
   bootloader and partition layout; bind N3-1/N3-2 to exact identity.
2. Confirm the proposed V3 OLED pins17/18, reset21, Vext36 LOW, I2C address0x3c,
   controller/init sequence, mounted rotation, GPIO0 button and safe rail behavior.
   Confirm no GNSS. These are fixed candidate routes, not wiring evidence.
3. Establish reviewed obtainable recovery and first-install compatibility. Later
   app-only updates reuse verified recovery, retain bounded application drain,
   exact write bounds, actual application readback and protected-prefix comparison.
   A full-flash backup is a separately requested operation.
4. Test the console/framed responses, all four pages/buttons/shutdown/wake, then direct
   T096 reception and existing RC paths, loss/reacquisition and several admission/
   authentication renewal cycles. Record failed/missing opportunities.
5. Compare BLE health with display activity, test both units together and record
   finite endurance. Optional estimated relay needs separate observations. Lock,
   RMS and checksums do not establish independent UTC/output accuracy.

The public builder and inspector open no hardware. Installation uses a separate
exact-device controller/review and operator authorization.

The [configuration/tooling provenance](configuration-provenance.json) records
selected W12 build adapters in addition to the [entry-point, console and font
origins](../../firmware/n30/imports/2026-10-20.json). The generated
`legacy_wire_id`3/4 is an inactive compatibility field; the authenticated device
identity remains the full factory-MAC-derived64-bit value.

Factory commissioning preserves a compatible existing bootloader/OTA partition
table and selects the actual app0 partition at0x10000 only after validating the
factory OTA selection. The compiled1MiB ceiling remains enforced inside the
larger factory slot. No old application or whole-flash backup is required for
these expressly authorized factory units. Retain the reviewed new image and
actual readback as recovery for subsequent routine updates.

The [N30 framed console parser](../../firmware/n30/tools/framed_console.py)
validates the additional `N30_UI` row as part of the original nonce/CRC/boot/
source/build/deadline frame. Bound `ui page 0` / `ui page 1` / `ui page 2` / `ui page 3` commands affect
presentation only and do not change the radio or clock authority.

The console uses the shared8704-byte whole-frame and1.5s response limits,
admits exactly ten N30 rows, and uses a compact GPS-absent row to fund the
display status. Tests exercise the actual firmware submission/output worker and
render both receiver/experimental-relay formats at maximum numeric widths.

`W12_V12_STATUS` reports internal heap in bytes. `heap_free` is current free
space, `heap_min` is the boot low-water mark and `heap_largest` is the largest
free block available to an individual allocation. Compare current free space
and the largest block at the same point in repeated operating cycles. The
low-water mark retains earlier transient demand for the rest of the boot.

Ticket-bound display-only page commands are routed before the BLE
ownership fence, after identity and maintenance checks. The physical buttons
remain on their existing display-worker path. A compiled test of the actual
dispatcher verifies page control with the receiver active, unchanged radio
state, and rejection of wrong identity/boot, replayed or expired tickets and
commands during maintenance. This changes no W12 timing or radio source.

The moving saver labels direct BLE and the admitted relay depth through RC4. Its wake click consumes
the complete gesture. The watch menu uses the same2.0s hold as every other page;
upstream AUTO/RELAY selection changes reception policy, independently of optional
estimated relay transmission. Offline tests cover gesture thresholds, stale
queued actions, maintenance refusal, source expiry and saver positions.

On the Clock page, a valid selected estimate continues driving the digital
seconds and status when lock drops. The analog panel retains its dial through
the first 250 ms of HOLD. If UTC becomes unavailable, the clock can retain the
last displayed pixels for the remainder of the original 500 ms grace. The PPS
lamp requires a live gate. The screensaver retains its current position through
a brief loss. Its idle and 30 s movement timers continue, and navigation takes
effect immediately.
All six underlying-page/position combinations, exact deadline, movement-boundary
recovery, stale input, transfer resets and pixel retention are tested offline.
Console/live timing validity and W12/T096 code are unaffected by the pixel cache.

Clock/saver and RF pages run at4Hz and8Hz respectively, with wakes anchored to
the current modeled UTC phase. Host tests cover exact second/pulse boundaries,
arbitrary boot phase, model corrections, missed slots and changed-span ordering
in both rotations. The main dashboard and saver share one BLE-derived PPS gate;
a cached500ms clock never invents fresh pulses. `N30_UI phase_us` records the
maximum routine UTC-slot render-start lateness, excluding forced navigation;
I2C transfer and panel scanout still add latency. No physical PPS output or
independently measured display-edge/UTC accuracy is established.

## P1 dual timing

To build an N30 RC receiver with BLE and passive SX1262 reception, use
a clean checkout, the locked ESP-IDF environment and a fresh output path.

```sh
python -B firmware/common/provisioning/esp/build.py n30 \
  --public-review --out artifacts/local/n30-dual
```

The separate `--standard-ble` image omits LoRa. The dual image defaults
to LR (wire 3 schedule 8, SF11, 30-second pairs). MR uses wire 3
schedule 9, SF10 for all packets and 15-second pairs. SR uses wire 3
schedule 10, SF8 for all packets and 5-second pairs. All require fresh
authenticated metadata every 360 seconds on LR and MR or 180 seconds on SR. An acquiring
watch may show provisional time below 10 µs prediction RMS. The receiver allows
two missed pairs before indicating HOLD. Neither prediction RMS nor a live dial measures UTC
accuracy.

Use enrollment for a persistent receive profile. For a temporary change,
send `lora off` and wait for `active=0` and `off_ack=1` in `lora diag`.
Send `lora sr`, `lora mr` or `lora lr` before `lora on` or `lora auto`. Use a fresh
ticket and nonce for each framed action. Check the acknowledgements and
verify the new `schedule`, `SF` and `RX_ONLY=1`. Reboot restores the
boot policy.

For an automatic search starting on LR, send `lora off` and confirm
`active=0` and `off_ack=1` in `lora diag`. Send `lora scan lr` followed by
`lora on` with fresh tickets. This clears the temporary profile pin and
starts one LR discovery interval. If no source is admitted, the receiver
continues through HF, SR and MR. A valid MR pair can extend the search
until authenticated META arrives. The ordinary `lora lr` command pins LR
for calibration. The `lora auto` power policy alone does not clear a pin.

For a private test replace `--public-review` with `--mr-observer`.
This parks BLE at boot and selects MR when enrollment leaves LoRa
unspecified. The unverified MR delay is 49,664,000 ns. N30 has no GNSS
witness. Keep receiver corrections specific to the measured hardware.

## Device-bound LoRa receiver on wire 3 schedule 8

Add `--lora-rx` to enable passive reception and discover authenticated field
transmitters. Shared group enrollment authenticates packets; it does not pin
the emitter or select a mesh. The latest admissible META selects the complete
source context. A different emitter, boot or context clears pending pairs,
training and observer/delivered models; fresh matching SYNC/FOLLOW observations
are required. Four non-evicting, per-emitter replay floors survive RX OFF/ON
for the boot. A fifth emitter is refused until reboot rather than evicting replay
history. Same-context META refresh preserves the model and original expiry fences.

The deprecated `--lora-transmitter-factory` remains an enable hint for existing
build commands; its nonzero value never filters runtime emitters. Without either
option LoRa hardware stays off. The generated configuration and hash bind the
receive enablement and separate trust enrollment into the runtime build ID.
There are no NVS enrollment or mode writes.

The Heltec V3 route uses SPI2 SCK9/MOSI10/MISO11/NSS8, reset12, BUSY13, DIO1 14,
DIO2 RF switch and DIO3 1.8V TCXO. All packet classes use 922.4 MHz, SF11,
BW500 kHz, CR4/8, preamble 12, explicit header and CRC, with sync word 0x1424.
On wire 3 schedule 8, a 112-byte META arrives every 360 seconds. A 24-byte
SYNC and 32-byte FOLLOW form a pair every 30 seconds. Sizes include MAC16.
The schedule omits DISC. Older schedule 3/5/7 packets are rejected. There is no TX, ACK or ranging.
[Board/source references](../../firmware/n30/imports/2026-10-20-lora.json).

The receiver selects SX1262 boosted gain (`0x08ac = 0x96`) and checks its
readback after each reset before enabling RX. This board has no T096-style
external PA/LNA controls. DIO2 owns its antenna switch; DIO3 supplies the1.8V
TCXO. Boost uses additional receive current; its sensitivity improvement and
antenna performance require physical verification.

For a reception check, compare changes in RXdone/CRCbad, RSSI/SNR, META count,
accepted pairs and capture/map refusals separately. AUTO and KEEP ON already
listen continuously; BLE lock does not turn LoRa off. A cold receiver must
receive authenticated META before timing pairs can be admitted. Missing the
first META can add another 360 seconds of waiting. The unqualified local observer shows
estimated digital UTC from its first accepted pair and actual prior-prediction
error from pair two. The estimator requires at least 180 seconds of fresh
physical training for LR, 90 seconds for MR or 30 seconds for SR on the P1 dual image. Retained same-context META descriptions can support
an explicitly unqualified observer after a missed refresh; they never renew
live grants. Time availability alone therefore does not measure RF coverage. The current
500kHz bandwidth trades sensitivity for airtime; a narrower PHY requires matched
transmitter/receiver, timing and airtime changes. Check both ends' correctly
seated863–928MHz LoRa antennas, pigtails, orientation and placement separately.
Compare the actual BLE parent/path with the LoRa emitter: a nearby BLE relay
and the authenticated LoRa transmitter are different RF paths.

A low-priority core1 worker owns SPI and MCPWM0 hardware DIO1 capture.
HeaderValid freezes the precision edge; the subsequent RxDone freezes the
payload without replacing that timestamp. Software brackets map the 80 MHz
capture counter to the independent 20 MHz XTAL reference and explicitly convert
it to the shared core's 16 MHz coordinate, retaining capture epochs and enclosure
uncertainty. A rejected software bracket wider than20µs can retain the previous
qualified map only when the original continuity and counter-rate checks agree;
its original two-second expiry is unchanged. Nonmonotonic, inconsistent,
ambiguous or expired mapping evidence clears it. The rejected anchor never
enters the map. Diagnostics distinguish soft refusals and hard resets.
ISR arrival time is never used as a physical timestamp. BLE remains
on core0 and keeps its existing model and fine calibration.

The BLE controller, NimBLE host and main supervisor run on core0. The LoRa,
display and UART output workers share core1 at priority 1. The main task
installs the OLED I²C and UART interrupts on core0, and the display timer
callback also runs there. UART output waits for queued work when idle and
uses the existing bounded retries while busy. LoRa samples its FreeRTOS
stack minimum once per second and retains its 2 ms service poll and capture
interrupt wake.

The N30 model adds an **unverified 99.328 ms engineering symbol delay** to the
transmitter event before fitting: `(12 + 4.25 + 8) * 2^11 / 500000` seconds.
This model does not establish the transmitter BUSY-to-RF delay, N30 board/capture
pipeline bias or calibrated UTC/output accuracy. Do not reuse another board's
bench calibration. Internal fit RMS is relative consistency only. This no-GNSS
target supplies no independent event-age interval; source freshness and absolute
uncertainty remain UNKNOWN, with no downstream timing authority.

Fresh authenticated META admits the complete context and cursor floor without
inventing a physical pair. Real matching SYNC/FOLLOW observations train the
independent map; META, boot, stream, replay, counter incarnation, pending-pair
and original expiry fences remain. Continuous AUTO/KEEP ON reception keeps the
context and fit warm while BLE is selected. KEEP OFF is honored. Once LoRa
supplies the actual displayed clock, BLE must remain fresh, authorized and
settled for30s of qualified time in unchanged admitted scope before taking over.
Permission-only gaps below1.5s pause qualification; longer gaps, quality loss,
snapshot gaps, hard fences and context changes restart it.
LoRa never trains the BLE model, grants relay/GM/USB authority or transmits.

Ticket/nonce/boot/factory-bound `lora on`, `lora off`, `lora auto` and `lora diag`
retain the ten-row CRC framing and original response bounds. Diagnostics report
the schedule, PHY, engineering model, physical capture enclosure and unknown
bounds. OFF acknowledgement requires SPI retirement, capture release and reset
assertion; stalled DMA retains its buffers and refuses acknowledgement/reuse.

```sh
python3 firmware/n30/tools/lora_tests.py --idf "$IDF_PATH" \
  --out artifacts/n30-lora-tests
```

This offline suite links the actual shared codec/core and W12 HMAC with synthetic
credentials. It checks namespace rejection, META admission/replay floors, real
pair matching/expiry, counter wraps, CRC loss and the actual SX1262 owner using
peripheral fakes. The ordinary suite checks continuous RX, 30 s actual-clock
selection, scope/loss resets, cancellation, partial capture setup, DMA retention,
worker stalls and strict diagnostic framing. Native builds and both portrait
previews remain software preparation; physical reception/coexistence, RF endpoint
delay, independent UTC/output accuracy and availability require separate tests.

## Parent acquisition and recovery

On an N30 estimated relay, controller capacity error `0x207` on a paused
RC7 or RC9 capability advertisement permits two retries at 100 ms spacing
within the original 500 ms window. Continued controller pressure or a host
buffer allocation failure pauses that advertiser for one second. Upstream
reception and downstream periodic timing keep their existing owners and
deadlines. Discovery resumes after a successful data upload. Other controller
errors still enter the existing fault path.

N30 enables a60s failed-parent admission retry gap in the shared W12 owner.
After60s without two continuously observed seconds of raw relative lock and the
existing one-second hold budget, automatic selection seeks alternatives. The
failed parent cannot start another admission for60s, then gets at most one retry
per60s until sustained lock or an actual new parent binding. Ordinary packet
arrival, JOIN renewal, source-epoch changes and short lock flickers do not reset
that failed-parent window. The old stream may continue only within its original
source/model deadlines; this policy grants no time or admission authority.
Named-parent and relay-only operator constraints retain their policy. The shared
W12 default retry gap stays zero; T096 sources are unchanged.

The prior one-minute selector alone was insufficient: direct-GM retries could
keep sliding the common admission rate history forward, preventing a relay's
20s/60s rate gate from opening. A synthetic production-native regression records
seven more GM attempts with no relay before the change, and a relay opportunity
within the next60s under the same history after it. This is an opportunity bound
under those synthetic conditions, not a promise that an absent, unauthenticated
or unreachable relay will synchronize.

Run the retry integration check after building the shared host codec objects:

```sh
python3 firmware/w12/tools/g1_host_tests.py --out artifacts/n30-shared-g1-tests
python3 firmware/w12/tools/precision_priority_tests.py --n30 \
  --objects artifacts/n30-shared-g1-tests --out artifacts/n30-parent-recovery \
  --cases n30-relay-retry-budget gm-dwell gm-lock-fallback gm-lock-search \
    gm-locked-retain relay-failed-gm
```

The ordinary N30 host suite also covers exact retry boundaries, source renewal,
unavailable/rebind, operator choices, brief/sustained lock recovery and preserved
W12 defaults. The LoRa suite now links the actual SX1262 owner, RC8 codec/group
HMAC, N30 bridge and display selector against synthetic peripherals. It starts
AUTO RX after a late BLE loss, runs six simulated minutes through capture-counter
wraps, drops a CRC packet, expires timing during total RF loss, and reacquires
from fresh physical original/followup pairs. Available LoRa retains display
preference over unlocked BLE throughout. These tests do not establish physical
RF reception; RX ON alone supplies no time. No captured field trace explains
the reported LoRa non-acquisition. Keep that uncertainty separate from the
reproduced and fixed BLE admission starvation.


## Returning source and no-time supervision

When the old source/replay scope expires, the BLE owner correctly withdraws its
binding. The selector previously kept the failed precision trial but lost the
incumbent locator used for bounded retries. Its trial exclusion could then
reject the only returning GM forever, even after advisory history expired.
N30 now allows a freshly observed locator for that unbound trial as a last
candidate, after its60s retry gap. Eligible alternatives still win. The retry
performs a new MAC/challenge/causal-time exchange; no old clock, source permission,
PA handle or locator is revived. Same-boot GM recovery works with either a changed
source epoch/publication or the same source scope. W12's default policy is unchanged.

The existing100ms supervisor owns a separate720000000us (12minute) continuous
no-time timer on N30. Explicit OFF and maintenance cancel it. Fresh authenticated
BLE FOLLOW UTC or available qualified LoRa time cancels an armed interval using
the original source/anchor deadlines and250ms snapshot freshness. Local human
HOLD, membership and repeated polls do not count as fresh synchronization.

Healthy active LoRa acquisition with a fresh worker snapshot suppresses the
absence timer while awaiting first META, including missed300s META periods.
Once authenticated boot META/TZ or observer information is learned, ordinary
RF absence retains that useful boot state instead of restarting it away. These
exceptions do not create source permission, UTC freshness, precision lock or
output authority. A stale/faulted worker is not healthy acquisition.

If an armed interval reaches720s, the supervisor records factory/build-bound RTC
restart evidence and uses the supported MCU restart. Its no-time mask remains
524288 (`0x80000`); actual faults and stalled workers retain their separate120s
timer. No task, NVS write or blocking logger is added. The restart restores only
the existing explicit-parent intent; volatile radio choices return to defaults.
The legacy shared supervisor default remains300s. Current W12 native builds
select the same720s retained-absence policy; see the [W12 guide](../w12/build.md).

The ordinary host suite compiles the actual supervisor at synthetic FreeRTOS,
clock and restart boundaries. It covers719999999/720000000us, recovery at the
boundary, OFF/maintenance, RTC reason, monotonic/upper-range guards, healthy
first-META acquisition and retained state through long source absence. It also
checks the legacy300s default and unchanged120s actual-fault path. The adapter
keeps cached/held information separate from fresh synchronization.
The production-native integration cases
`n30-source-return` and `n30-source-return-same-epoch` fail on the prior selector
and pass after the fix, performing a new signed exchange against the same GM
boot. Run all N30 scheduling cases with:

```sh
python3 firmware/w12/tools/precision_priority_tests.py --n30 \
  --objects artifacts/n30-shared-g1-tests --out artifacts/n30-source-return
```

Use the shared-codec preparation command above first. These are offline software
regressions. Physical twelve-minute no-time boundary timing, GNSS loss/return in the field,
and independently measured timing accuracy remain separate hardware observations.


## Intermittent GM recovery and acquisition

The old one-minute trial could be renewed by two seconds of raw lock, and any
brief displayed lock restarted LoRa's three-minute acquisition timer. Repeating
short good intervals could therefore suppress both relay discovery and LoRa
AUTO for ten minutes. N30 now accumulates60s of observed lock loss, paused by
brief good samples and cleared only by60s of continuous observed lock. A failed
trial leaves discovery open even if raw lock briefly returns. Existing60s failed
parent retry bounds, fresh locators, authenticated JOIN and operator choices
remain. The shared W12 default selection policy stays unchanged.

LoRa AUTO and KEEP ON now listen continuously, independently of BLE lock.
The main radio/supervisor path supplies actual BLE quality without using OLED
initialization, blanking, minimal mode or displayed lock as radio controls.
Explicit KEEP OFF, receiver OFF, faults and update maintenance retain their
fences. Qualified LoRa can supply the selected fallback clock; an unqualified
same-context observer can supply estimated digital time when no usable primary
clock exists. An acquiring observer does not replace valid primary BLE time.
Being in range or RX ON cannot manufacture time or authority. LoRa never
trains or disciplines the BLE model.

The acquisition fix retains N30 corrections whose original capture preceded
the most recent model publication. Each direct original freezes its delivered
prediction before training, so its later correction is scored against that
capture-time map rather than a newer fitted map. Missing predictions stay
explicitly missing. The same eight pending slots add128B; the clock remains
within2KiB. Source/path/capture/replay checks, increasing originals and remote
time, original expiry and discontinuity fences still apply.

N30 also keeps every eligible16Hz fitting opportunity in its existing64-point
history, instead of decimating after the first fit into a roughly16s window.
It measures acceleration across at least one observed second: differences
between adjacent overlapping fits had amplified channel/quantization noise
into an infinite guard. The unchanged255/unknown guard still applies to large
observed acceleration. W12 retains its original fitting and scoring paths.
The16s physical-time quality buckets retain every eligible causal tail; no
outlier removal, threshold relaxation, clock step or source deadline extension
is introduced. RC7 authenticated timing and its existing mapping fences remain.

```sh
python3 firmware/w12/tools/g1_host_tests.py --out artifacts/n30-shared-g1-tests
python3 firmware/n30/tools/recovery_tests.py \
  --objects artifacts/n30-shared-g1-tests --out artifacts/n30-recovery-tests
python3 firmware/w12/tools/precision_priority_tests.py --n30 \
  --objects artifacts/n30-shared-g1-tests --out artifacts/n30-native-recovery
python3 firmware/n30/tools/lora_tests.py --idf "$IDF_PATH" \
  --out artifacts/n30-lora-recovery
```

Synthetic4s-good/16s-bad cases previously selected no relay and never enabled
LoRa during600s. The corrected selector exposes the fresh relay opportunity
by76s and enables AUTO before240s under the same observations. Actual native
owner tests cover transient raw lock after failure and relay admission.
The real SX1262-owner/RC8/HMAC test continues through authenticated LoRa pair
acquisition, CRC loss, total RF loss and reacquisition using synthetic peripherals.

A synthetic hopping-channel test with±5ppm initial frequency and±100ppb/s rate
change previously never locked during120s. The corrected N30 reaches the
unchanged relative lock gate at18s and stays locked for all1280 observations
after40s; observed causal maxima are below350ns in those two scenarios. Its
separate dense-stream check retains all150 eligible corrections, preserves nine
signed-envelope refusals, and records two unavailable startup predictions.
These are deterministic software regressions, not field RF evidence or an
independently measured UTC/PPS/output guarantee. Physical acquisition speed,
intermittent-GM roaming and twelve-minute no-time boundary behavior still needs hardware testing.

## Timing diagnostics

### RC1 qualification loss

Use the ticket-bound `rc1 read <after>` request on N30. The response uses
`n30_frame_kind='RC1'` in `firmware/n30/tools/framed_console.py`.
Start at cursor zero for retained history and then use `N30_RC1_STATUS.next`
as the next cursor. Each CRC frame returns up to four rows, with the latest
32 losses kept in RAM per boot. Pull pages until `next` reaches `losses`.
The journal does not consume records on read. `lost` counts events that
rolled out ahead of the requested cursor. `overwritten` is the boot total.
Use the frame session to distinguish a reboot from a counter reset.

One row counts a transition from qualified RC1 to a nonzero BLE refusal at
main-owner cadence. The row retains the prior signed parent/root identity,
parent boot, source epoch, capture epoch and train. `good_us` is the last
qualified observation and `at_us` is the first refused observation.
`owner_us` is the BLE worker's snapshot time. The full `refusal` mask can
carry multiple simultaneous conditions. Both deadline vectors are ordered
coarse source permission, corrected map, mapped hold, replay context and
RC7 admission lease. A zero deadline is unavailable or withdrawn. Compare
the recorded deadlines with `at_us` and `good_us` to identify which
fences could have elapsed between observations.

When `same_rx=1`, the receive counts describe the interval after `map_us`
(the last finalized map, or zero for no map in that capture scope).
`pa_since_map` counts on-owner controller callbacks when `map_us` is
available. `reports` counts reports that reached the current RC1 decoder
after the owner, age and window checks. Subsequent counts identify
authenticated banks, banks with a usable physical stamp, banks carrying a
correction, corrections matched to a saved original, permission-only
updates, matched corrections rejected by the corrected clock, and failed
map finalizations. A carrier can finish an earlier original even if the
carrier itself lacks a stamp. `drops`, `missed` and `ambiguous` are
receiver snapshot counters. When `same_rx=0`, the interval counts are
unavailable for the prior owner. Missing callbacks alone cannot distinguish
an upstream transmission gap from RF reception or controller reporting loss.

For a reduction run, start scoring after the signed C-1 → N30 RC1 route
first qualifies. Use the same configuration and a fixed wall-clock
exposure, including time in HOLD, fallback or reacquisition. Keep loss
edges per minute, valid RC1 polls, boots and route changes. Count map
expiries separately. Retain gaps in journal coverage explicitly, and use
simultaneous C-1 status when the N30 reports stop. Compare the rate against a
matched baseline. The 80% reduction threshold is 20% of its loss rate.

### Timing packet observer

Timing diagnostics are a volatile runtime observer, OFF at boot. The existing
factory/boot/ticket/nonce and update-maintenance checks apply to these actions:

```text
timing start DURATION_MS EVERY
timing read AFTER_RECORD_NUMBER
timing stop
```

Duration is1000–600000ms and EVERY is1–64. A running session cannot be extended
or replaced by another start. Stop it explicitly before starting a new session.
Reboot, ordinary OFF and update preparation stop recording. No NVS is written.
The deadline starts at command admission; response reads do not renew it.
Numbers outside uint32 or malformed commands are refused before configuration.

Use `firmware/n30/tools/framed_console.py` to generate the bound command from
a fresh verified status frame. Parse its response with `n30_frame_kind="TIMING"`
in the same installation manifest. Each alternate response keeps the original
ten-row8704-byte/1.5s envelope and carries status, four sample slots and an
explicit observational contract. A fresh nonce/ticket is required for each
request. Advance the host cursor only after complete CRC validation. Reads do
not consume records, so a failed response can be retried. A new diagnostic id
starts a separate cursor population.

The fixed16-sample RAM ring records matched descriptor captures in the host
worker, then attaches only authenticated corrections accepted by the existing
clock. Raw captures without accepted corrections remain explicitly unmatched;
they are not zero-valued timing errors. Records wait for their correction or
the original250ms association horizon before export. `seen` counts stable
consume-once captures, not every RF opportunity. `pair_missing` includes
intentional decimation. Sample numbers and `sampled`/`overwritten` counters
expose records not obtained by the host. Neither a RAM read nor queue admission
proves delivery to the host.

EVERY4 with one read per second is a conservative starting point at16Hz. Faster
sampling requires enough successful batch reads and UART capacity; EVERY1
requires four batches per second before accounting for other output. Keep
overwrites, missed CRC frames and unavailable corrections in the population.
Default-OFF callbacks use a fast disabled check, with no additional ISR work or
descriptor/register writes. The observer preserves exact raw fields and frozen
causal predictions; it supplies no timestamp or source authority of its own.

Offline verification and analysis:

```sh
python3 firmware/n30/tools/timing_tests.py --out artifacts/n30-timing-tests
python3 firmware/n30/tools/timing_analyze.py \
  --raw artifacts/local/timing.raw --manifest artifacts/local/installed-manifest.json \
  --out artifacts/n30-timing-analysis
python3 firmware/n30/tools/timing_analyze.py \
  --raw artifacts/local/timing.raw --manifest artifacts/local/installed-manifest.json \
  --assume-centered-bins --accel-bound-ppb-s 100 --work-margin-us 1000 \
  --out artifacts/n30-conditional-shadow
```

The analyzer revalidates CRC/factory/source/boot binding and accounts for
incomplete frames, conflicting records, missing samples and unavailable causal
predictions. It separates complete device/diagnostic/root/boot/source/train/local
capture scopes. Channel summaries retain signed means and full RMS. Fine-field
high bits and mapping bracket widths are observations, not calibrated phases.

The optional shadow intersects affine phase/rate constraints on up to64 points.
It retains the full recorded mapping enclosure, a500ns descriptor interval,
TX tick quantization and the explicitly assumed acceleration envelope. An
original is scored before its later correction can train the hypothetical
model; the work margin is a model assumption, not measured firmware execution.
Inconsistent, stale or insufficient observations produce unavailable estimates.
Coherent phase can remain unidentified even when residual RMS is zero.
Centered bins, channel/RF delay and the acceleration envelope are not calibrated
by this tool. Its conditional interval never replaces displayed causal RMS,
lock gates, signed source expiry or an absolute UTC/output bound. No shadow
estimate is installed in the firmware clock.

Audit obtainable S3 implementation leads independently:

```sh
python3 firmware/n30/tools/s3_timestamp_audit.py --idf "$IDF_PATH" \
  --objdump /path/to/xtensa-esp-elf-objdump --out artifacts/n30-s3-audit
```

This checks the pinned archive hash, receive10-bit624/625 arithmetic, diagnostic
GPIO names and the SDK MCPWM APB capture path. It does not read live ROM or
operate GPIOs. The SDK's BLE-log timestamp-sync GPIO is toggled by software;
it is not an ADDRESS event latch. Diagnostic GPIO names alone do not establish
a usable BLE RX/TX marker or its delay. A supported finer latch/marker and exact
packet association remain prerequisites for replacing descriptor timestamps.
MCPWM capture resolution must be queried; selecting a faster timer cannot
recover phase absent from a500ns descriptor. Preserve existing LoRa capture
ownership when evaluating any additional route.

A T096 subscribed through the optional N30 estimated relay can provide its
shadow-PPS witness. Keep a direct and a relay population separate, bind complete
parent/root/boot/epoch context, preserve startup and missing/invalid records,
and restore the reviewed parent/page afterward. That comparison includes N30
receive/model/estimated-TX behavior, T096 receive/model behavior and its local
GNSS/PPS reference. It cannot uniquely calibrate N30 RX, TX or absolute UTC.


## Downstream composite offset

The optional `provisional_path` object in the ignored N30 device input uses the
[existing W12 schema1 profile](../w12/build.md#provisional-aggregate-path-offset).
It requires `--estimated-relay` and BLE100. Absence selects no profile. The N30
builder reuses the same public validator/header generator; the full profile,
evidence hashes and publisher identity enter its receipt and runtime identity.
The inspector verifies the retained input and compiled header. Keep real device
identities and evidence in ignored local artifacts.

Schema1 `offset_ns` is the **total from the programmed packet endpoint**, not an
additional adjustment to the nominal ADDRESS endpoint. With a nominal40000ns
conversion, a measured composite phase of−7133ns calls for47133ns total: the
additional correction is+7133ns. This illustrates the sign and once-only
arithmetic; it is not a board-wide default or a calibration for another unit.
Use the actual recorded endpoint decomposition when selecting a profile.

The offset changes the canonical RC7 correction timestamps broadcast by this
publisher, so every downstream receiver receives the adjustment through the
ordinary authenticated codec. No receiver-specific configuration or second
application is required. It does not change the publisher's fitted RX clock.
The existing valid-reference, RC1, publisher and exact root/boot/source guards
remain; outside that scope the ordinary nominal conversion applies. Source
epoch transfer requires the profile's explicit existing opt-in and remains an
unmeasured transfer. No profile extends source expiry or supplies an RF/UTC
uncertainty bound. Keep bias, residual jitter and availability separate.

Supply the receipt's full `provisional_path_profile` in the console manifest.
`pcfg` is a compact configured-profile prefix; it alone does not prove a selected
packet used the offset. During an authorized bounded capture, the existing
`W12_G1_TX_PATH` record reports the actual selected publication/event/channel,
raw and advertised timestamps, profile id, nominal `base_ns`, residual and
`applied_ns`. Check `tx_ns = raw_tx_ns + applied_ns` and the matching nominal
ADDRESS decomposition, then verify an independent downstream T096 shadow-PPS
population with matching publisher/root/boot/epoch context. Preserve invalid
and expired maps, missing records and startup separately; a valid-only RMS is
not a continuous-service qualification. No new wire profile is introduced.

The generated-header integration check executes the actual RC7 codec, HMAC,
capture association and receiver map for two synthetic receiver identities:

```sh
python3 firmware/w12/tools/g1_host_tests.py --out artifacts/n30-shared-g1-tests
python3 firmware/n30/tests/provisional_generated_test.py \
  --objects artifacts/n30-shared-g1-tests --out artifacts/n30-offset-generated
```

The ordinary N30 suite also checks malformed profiles, zero defaults, mode
restrictions, generated capability flags and provenance changes. These software
checks establish arithmetic and scope, not RF accuracy.


## Raw native marker observer

The finite raw observer defaults OFF and allocates no peripheral or pin before
an exact factory/boot/ticket-bound `fine start <milliseconds> <every>` command.
Duration is 1000–600000ms and event decimation is1–64. `fine read <cursor>` uses
an independent non-consuming32-record history, four records per ten-row CRC
frame; `fine stop`, OFF, expiry and maintenance disconnect the route and stop
all three channels and the timer. Missed ring records remain counted. Failed
cleanup blocks the original two-second update drain. Ordinary timing, source
expiry, clock quality and estimated relay payloads retain their existing path.

By default, the generated profile is `CURRENT_ONLY`: no GPIO is driven or
connected to a radio signal. MCPWM group1 provides channels0/1 reserved for RX/TX
and channel2 for synchronous software CURRENT. LoRa retains group0. The timer
must report80000000Hz; external edges and IRQ are disabled on CURRENT. A pinned
private driver/register adapter clears onlyCH2, verifies RAW0, triggers SW,
waits for RAW1 within128 polling reads/4096 CPU cycles, then reads and clears the
hardware latch. This is not a stable public IDF synchronous API. Build hashes
bind the private driver, HAL and register definitions; allocated group/channel
IDs are checked at runtime. Failures return unavailable, with no stale fallback.

The arbitrary fixed counter origin supplies raw80 and observer tick20=floor of
the same counter divided by4. Current reads unwrap32 bits; a half-wrap service
gap, coarse reversal, stopped/stale counter, gross frequency mismatch or wrong
incarnation invalidates it. Coarse time guards lifecycle only, never phase.
Telemetry includes first/latest raw32, wraps, extended80, service gap and latch
latency. The production clock continues using its existing GPTimer domain: these
observer ticks must never be mixed into production models or mapped through the
old descriptor/BleMapping brackets and described as fine precision.

A marker build accepts only the fixed `NATIVE_GPIO4_5_SHADOW` local profile via
`--fine-shadow-profile`, with exact factory, HeltecV3/V3.1/V3.2 board family and
SHA256 identities for both schematic and actual physical wiring reviews. Keep
that profile ignored. GPIO4/5 are MCU-to-header nets in the reviewed official
schematics; exact-board external attachments must still be verified before
driving them. RX uses native signal230 (SYNCFOUND), TX235 (PKT_TX_ON). Route
setup checks API results and actual matrix/input/output readback, observing both
polarities. Marker names establish no ADDRESS endpoint, polarity, native phase,
RF delay or actual packet association. Hardware latches have no FIFO; software
callback/ring counts cannot certify absence of coalesced physical events.

The `N30_FINE_CONTRACT` retains RAW_ONLY, UNKNOWN endpoint/RF/UTC/coalescing,
NONE packet association and NONE clock update. The configured provisional aggregate correction
belongs solely to the legacy programmed endpoint and does
not calibrate these markers. A future authoritative path requires independently
validated marker semantics, unique immutable payload/event/channel association,
one common physical counter for all production times, separate RX/TX endpoint
calibration and held-out causal scoring. A raw observer flash or CURRENT wrap
check does not meet those later gates or certify UTC/output accuracy.

Run the actual-owner synthetic peripheral/counter failure checks offline:

```sh
python3 firmware/n30/tools/fine_tests.py --out artifacts/n30-fine-tests
```

The tests cover default resource inactivity, group/channel identity, stale raw
status/latch, timeout/cycle bounds, stopped/rate/wrap arithmetic, setup expiry,
old-admission/ISR interleaving, overwrite/decimation/non-consuming cursors,
actual maintenance drain refusal after failed cleanup and maximum frame widths.
These tests do not simulate RF semantics. All hardware work remains a separately
scoped exact-device experiment; keep its finite observations and unqualified
claims distinct from software test results.


### Native activity trial guards

The optional reviewed GPIO4/5 profile now arms ISR containment before enabling
native capture inputs. A callback budget or expired lease immediately masks only
group1 RX/TX interrupts, disables those hardware channels and both pad outputs;
main-task cleanup then retires the public driver owners. The driver CURRENT
channel remains separate. Partial route or cleanup failures attempt both pads
and keep maintenance unavailable until all owned resources acknowledge release.

CRC status retains actual GPIO output/input matrix registers, output-enable
bits, capture-channel and interrupt masks, total callbacks, budget/expiry
refusals and containment. A callback count describes observed callbacks; it is
not a count of every RF edge. Synthetic tests compile both CURRENT-only and
native profiles and inject pad/API/readback failures, partial channel enable,
callbacks during enable, a callback storm and expiry without a main-task poll.

The first native trial may test signal activity only. A flat signal under a
verified route and observed traffic limits this pinned configuration; it does
not rule out other documented ESP32-S3 capture facilities. Active signals still
need an immutable packet/window journal and independent RF endpoint evidence
before packet association, timing improvement or production migration.

Every native start explicitly clears only RX/TX pending RAW bits while those
hardware channels are disabled, then restores their peripheral IRQ masks before
public channel enable. The pinned driver owns CPU interrupt enable separately;
its channel-enable API does not restore a mask cleared by containment. Normal
stop quiesces those hardware channels and IRQs before disconnecting pads. Host
regressions exercise expiry containment, cleanup, restart and a new callback,
plus stale pending bits and refused clear/mask restoration.


### Synthetic capture-chain isolation

A reviewed native GPIO4/5 build also accepts `fine probe <spacing_ms> <edges>`.
Spacing is 50–1000 ms and total edges is 4–24 in multiples of four. This finite
mode drives only the fixed reviewed pins, alternately high/high/low/low through
ordinary GPIO output256, and feeds the same pad inputs into group1 channels0/1.
It verifies initial LOW before capture/IRQ arming. The lease is fixed at
`spacing_ms * edges + 1000` ms; each main-task poll can issue at most one
transition, with no catch-up burst or extension. Delays can consume the nominal
quiet tail and leave the pattern incomplete.

CRC records retain immutable `SYNTHETIC_GPIO` provenance through stop and a new
incarnation for each successful history. A refused or failed start cannot
relabel an older retained history. Startup stages its latch statistics and
counter origin, committing history/domain/provenance together; separate
`start_*` fields retain the attempted mode and latch outcomes on failure. Attempted writes, verified pad transitions
by channel/polarity, actual pad input levels, initial LOW mask, bounded level
poll count, last issue and stop times are separate from captured callbacks.
`initial_low=3` means both pads were verified LOW before arming; level polling
is limited to 128 reads. Quiet time is the actual interval from the last
verified transition to stop, not a promised one-second observation.

A complete chain check compares all unique captured edges with the verified
issued counts after an observed quiet interval, retaining missing, extra,
coalesced, overwritten or invalid records. CPU output intent is not an RF
reference or a measured RF timestamp. Synthetic pulses do not prove BLE marker
semantics, resolution, endpoint delay, packet association or UTC accuracy.
The ordinary BLE/LoRa clocks and legacy correction scope remain unchanged.
Every stop, expiry and containment path prevents future writes and disables
RX/TX capture/IRQ before releasing pad outputs. The group0 LoRa owner remains
independent. This mode requires the same exact factory and physical pin review
as native capture and defaults OFF.


### Fixed RW marker observation

The optional `NATIVE_RW_GPIO4_5_SHADOW` profile selects the pinned SDK's
RW_RX_ON238 and RW_TX_ON237 outputs on the same reviewed GPIO4/5 pair. It
retains exact factory, schematic and physical-review hashes. The builder accepts
only the named fixed pairs; no arbitrary signal index or GPIO console option
exists. The original 230/235 profile remains selectable and byte-identical in
its generated configuration. No baseband, coexistence or debug-enable register
is changed.

Native RW records use immutable `NATIVE_RW_SIGNAL` provenance and explicit
RW names in their CRC contract. This is a raw activity experiment with unknown
RF endpoint, latency, coalescence, packet association and UTC bounds. Synthetic
GPIO pulses retain their separate provenance and finite issued/captured-count
contract. All modes default OFF, preserve the production GPTimer clock and
legacy correction scope, and share the existing IRQ/expiry/cleanup guards.


The runtime build ID binds the generated fine-capture
configuration header. Builds of the same source and device with different
fixed marker profiles therefore retain distinct runtime identities. The
inspector preserves the original identity formula when reading older builds;
no historical source or receipt is rewritten.


### Targeted TX diagnostic capture

Commissioning builds with `--deferred-followups` can select
`--carrier-trace tx` on the publisher or `--carrier-trace rx` on the receiver.
In these images the finite `capture tx 10000` command exports CRC-framed
190-byte RC7 packets in the selected direction. The ordinary build defaults
to `off` and retains the sampled TX estimate and path diagnostics.

Join records on publisher, boot, train, epoch, event and channel, then compare
the entire PDU. The TX record identifies the controller-selected bank. On RX,
`rx=1` identifies a physical descriptor association. Authenticate the packet
and grant under the admitted path before interpreting the correction fields.
Keep unassociated reports, sequence gaps and CRC failures as missing evidence.
A separate receiver can witness emission when the intended receiver misses.

The finite N30-only `capture tx <ms>` command accepts1000–10000ms through the
normal fresh ticket/nonce, exact factory and boot guards. It filters the complete
formatted record to `W12_G1_TX_EST ` or `W12_G1_TX_PATH ` before enqueue. The
existing `capture` and `capture rolling` ALL behavior and wire bytes remain
unchanged. A rejected start preserves the prior mode and counter. Stop and
expiry retain the selected mode for final diagnostics; the next successful ALL
capture clears it. This observer grants no RF, clock or publication authority.

TX-only LOGv2 uses this exact order, preceded by its ordinary LF delimiter:

```text
W12_V12_LOG version=2 mode=TX capture_id=<16hex> log_seq=<u64> enqueue_us=<u64> record_bytes=<u16> record_crc32=<8hex> record=<payload><LF>
```

`record_bytes` counts the normalized complete payload, including its final LF.
The CRC32/IEEE seed is0. Its protected bytes are the leading LF, the header
through the `record_bytes` value, literal ` record=`, and the complete payload.
Only the inserted ` record_crc32=<8hex>` field is excluded. `parse_tx_log` checks
this exact grammar, capture ID, length, printable single-line payload and CRC
before a caller joins the immutable TX tuples. A CRC establishes record identity;
it does not establish an RF endpoint, delay bound or timestamp accuracy.

The original250ms line expiry can abandon a partially transmitted record. The
host must retain and reject partial, expired or CRC-invalid records; it cannot
complete a prefix from a later line. Queues, response priority and deadlines are
unchanged. The original log sequence includes intentionally filtered attempts,
so sequence gaps alone are not a transport-loss count. The TX-only END field
`xf` is the saturating per-capture filtered count, separate from dropped,
expired, truncated and frame-loss counters. It remains covered by the complete
END CRC after stop or expiry. The parser's optional `n30_tx_capture_crc` flag is
a per-request expectation, not a global application capability.

The maximum normal body remains7903 bytes in its original7904-byte buffer. A
TX-only END adds at most14 bytes for ` xf=4294967295`: the conservative complete
END bound is799 bytes including its CRC and final LF, leaving its NUL within
800 bytes. Maximum whole-frame use is8702/8704 bytes. ALL/default maximum use
remains8688/8704. The actual output worker and independently checked CRCs are
covered by host tests; this is not a UART-delivery or RF qualification.

The small public logging wrapper rejects ISR calls before entering its noinline
formatter, whose automatic record/header storage is task-only. The live-snapshot
entry retains its own early refusal. ISR refusal increments its bounded counter
without reading the format or snapshot; host tests cover every public entry, and
native stack/disassembly review checks the branch before the large allocation.
This selected call-path review is not a complete vendor/libc stack bound.

## Precision watch face

The precision page retains a monochrome watch bezel, large segmented causal
`BLE RMS` and a segmented `HH:MM:SS` lock stopwatch for BLE clocks. It is
third (internal page 2), before LoRa on the last page (internal page 3). The top
strip names the selected CLOCK. BLE clocks show their root alias,
the admitted path through RC4 and live display PPS.
Registry lookup uses the full root identity, independently of parent identity;
long aliases end with a truncation dot. The monochrome frame, button gestures
and 4 Hz display schedule remain. Hold2.0s opens the shared watch menu.

Selected LoRa uses its own emitter/root and internal fit on this same page.
`20M50ns` names its independent XTAL map, `E` is the mapping enclosure rounded
up to microseconds, and `FIT RMS` is internal sample consistency. `RATE` and
`PHCOR` describe the committed LoRa correction; phase is applied over the
first second after its commit, so this is not a remaining-slew counter.
`PAIR` age uses the original physical sample, `N` is the fit population,
and `REF` age uses the committed clock reference. META receipt age stays
separate in `snapshot_age_ms` on the receiver diagnostics. `TRACK`, `HOLD`,
`TRAIN`, `NO MAP` and `EXPIRED` distinguish availability and fitting state.
HOLD begins at35s physical-pair age; this label changes no lease or model.
Untrained, stale and unavailable models show dashes for RMS/rate/phase.
Neither counter ticks nor enclosure/fit values establish UTC/RF accuracy;
the screen retains `UTC/RF UNKNOWN`. BLE's metrics never fill LoRa fields.

The RMS comes from the active BLE dashboard's settled causal quality, matching
the clock page. The value remains conditional on current following time and
its original source/model deadlines. A downstream receiver's relative shadow-PPS
RMS, an offline fit or a calibrated advertised relay offset is a different
quantity and is never substituted. Larger RMS values change units through ns,
us, ms and s. `REL` reports an estimated signed trend of pre-update delivered
clock error (prediction minus root correction), in ns/s = ppb. This read-only
observer has its own baseline, scope and freshness gates; the UI also requires
fresh following BLE time and matching full root, boot and source epoch. It
never steers the clock or substitutes raw oscillator trim or a forecast guard.
Missing or invalid trends show dashes.

The stopwatch begins when the final settled BLE lock is first observed. It
continues across screen changes and ordinary clock-fit publications. Loss of
lock, expired time, a publication gap of 250 ms, a backward observation time,
or a change of clock origin, root boot, source epoch or causal-quality scope
starts a new interval. Unlocked live time shows zero; stale/unavailable values
show dashes. The display saturates at `99:59:59` and adds `+` afterward. This is
observed relative lock duration, not an independent accuracy guarantee.

The counter label is exactly `80MHz / 12.5ns` for the boot-selected fine backend
or `20MHz / 50ns` for legacy GPTimer delivery. It describes counter tick size,
not delivered resolution or measured accuracy. Fine delivery still rounds to
50ns. Raw capture diagnostics default OFF and do not influence the label.
Rendering and publication never allocate MCPWM, start capture, latch CURRENT
or drive GPIO. Production timestamp selection and its RF/UTC uncertainty remain
unchanged.

The bound console accepts `ui page 2` for PRECISION and `ui page 3` for LoRa
without radio or timing mutations. Parser manifests for this image use `n30_ui_revision=4`; revision 3 still accepts only
pages 0–2. The ten-row wire frame, response deadline and byte budgets are
unchanged. Host tests cover scope/expiry/loss/gap resets, actual page-command
dispatch, old-revision refusal, all RMS units, stale values, signed relative
trend admission, both counter labels, long root names and both mounted
framebuffer rotations.
Illustrative previews contain synthetic values and are not hardware acceptance.

### Fine slew and surface-transition observation

N30 selects the existing 1 ppm fine phase slew when the absolute phase backlog
is below 2000 ns; at 2000 ns and above it retains bounded acquisition steering.
The shared W12/SS3 default remains within 1000 ns. This changes phase steering,
not settled-lock qualification, RF calibration or source/model expiry.

The original screensaver policy remains:500 ms of continuous total timing loss
exits the saver, while brief losses and quality dips retain it. The uninstalled
0.2.21 persistent-saver candidate was withdrawn. Host checks verify losses
of1,1000 and99000us at every worker turn, all pages/positions and both layouts,
and preserve the exact499999/500000us failure boundary. A50ms visible page can
also follow a genuine500ms outage; visible flash duration alone cannot identify
its cause. The reported brief Precision-header flash remains unconfirmed in
hardware and is not declared fixed.

Ordinary bounded ALL console capture additionally carries `N30_UI_SURFACE`
records for attempted saver transitions. They freeze worker and transfer end
times, preceding continuous loss duration, snapshot/source deadlines, selected
page, validity/lock/state/source and the mask of native OLED page spans that
completed. `ok=0` can still include a partially written page: a failed I2C call
cannot establish that no bytes reached the panel. Sequence and dropped counts
preserve the four-record queue's missing records. Main-task formatting keeps
the large logger frame off the display stack. The observer is bounded, does not
change presentation or timing and emits no records with ordinary capture OFF;
TX-only capture filters these records. Partial/expired UART lines remain
unusable. This is software intent/driver evidence, not a camera or panel readback.

### BLE signal bars

Clock-page bars now use the active parent's authenticated periodic-report RSSI
for direct GM and admitted relay paths through RC4. Previously they showed relay delivery
percentage, so direct-GM reception deliberately had no value and appeared
empty even near a GM. Delivery diagnostics retain their original meanings.

The radio callback preserves RSSI, receive time and capture incarnation with
its immutable queued payload. The host observes it only after the corresponding
decoder authenticates that packet. Samples from another parent/incarnation,
old queue entries, unavailable127 RSSI and out-of-range values cannot refresh
the display. The current parent/incarnation and two-second expiry precede a
small3/4 EWMA. Valid signals show one bar below−85dBm, two from−85, three from−70
and four from−55. A missing source model or HOLD does not hide live RF evidence;
RF evidence never grants time, source validity, lock or output authority.
UI snapshot expiry, stop, fault and pending parent changes still clear it.
LoRa fallback leaves these BLE bars empty; its RF strength is not inferred.

Ordinary bounded ALL capture includes `N30_UI_RF` once per second with the
actual parent, capture incarnation, sample time, RSSI and rendered bar count.
Capture OFF emits no records; TX-only filtering and framed-response budgets
remain unchanged. These observer fields and the RSSI-only additions compile
only into N30; shared W12/SS3 firmware behavior is preserved.

### Empirical fine-receiver candidate

The builder accepts the explicit ignored fixed-pin profile mode
`NATIVE_RW_GPIO4_5_FINE_CANDIDATE` through `--fine-shadow-profile`. It requires
the same factory, board-family and physical/schematic provenance as the raw RW
observer, plus these fields:

```json
{
  "endpoint_class": "EMPIRICAL_RW_RX_FALL_PHY0_PDU191_EXT0_END_UNKNOWN",
  "phase_convention_ns": 1568000,
  "validation_evidence_sha256": "<reviewed held-out evidence SHA-256>",
  "calibration_evidence_sha256": "0000000000000000000000000000000000000000000000000000000000000000"
}
```

These are additional fields in the full fixed-pin profile, not a standalone
input. The candidate owns group1 continuously from its bound boot until
maintenance or a fault; it is distinct from the finite diagnostic lease.
Unconfigured builds retain GPTimer delivery. The initial candidate omits the
device's `provisional_path`: its legacy aggregate offset cannot transfer to
the new phase convention. A later separately reviewed fine-path provisional
profile must carry the exact same calibration-evidence hash in both inputs.
The full fine header enters the compiled runtime identity.

The original descriptor coordinate only locates a bounded callback interval.
One rise and one fall from the qualified PHY0/PDU191/ext0 class are required;
missing, unsupported, overwritten and ambiguous intervals are refused. Capture
continues between packets. Pending hardware captures and callbacks inside an
already accepted interval invalidate the backend. The1568µs subtraction is an
explicit empirical phase convention, not a qualified identification of RF END
or a measured path-delay bound. A separate relative-PPS calibration is required.

BLE RX phase, current time, map availability/completion, retained maps and
estimated-TX clock brackets use the same fixed MCPWM1 origin. LoRa retains its
independent XTAL counter for its DIO1 capture mapping, as described below.
The delivered coordinate rounds to the nearest50ns, with ties upward; an80MHz
counter does not imply12.5ns delivered or RF accuracy. LoRa group0 retains its
existing owner. A fault cannot substitute live GPTimer coordinates into a fine
map. Both screens keep the same delivered G1 model and causal quality. The
PRECISION counter label reports the selected counter tick size; raw-observer
ON/OFF state is absent. Detailed association counts and the phase convention
appear only in the FINE CRC frame.
Ordinary status-frame capacity and the production estimator remain unchanged.


## Independent LoRa capture reference

LoRa's group0 DIO1 capture map uses the20MHz XTAL GPTimer through a dedicated
reader. BLE uses its selected fine counter with its own calibration, phase slew
and capture guards. Mapping brackets retain their20us acceptance limit, and
each reader keeps its original anchors and expiry rules. Neither clock may
substitute the other's coordinate domain. A successful packet receive is not
proof that its timing capture or map was admitted.

The owner regression supplies a deliberately slow fine reader and exercises
actual authenticated original/follow-up reception through counter wraps. The
LoRa suite also compiles the actual exported readers and checks independent
counter values, unavailable clocks and preserved BLE backend selection.
These offline checks do not establish physical RF reception or UTC accuracy.

KEEP_ON controls the receiver policy; authenticated META selects the transmitter.
Check the observed emitter against the shared registry
when rebuilding. Device identities, enrolled images and live diagnostic traces
remain in ignored local artifacts.

## Independent LoRa mapping bracket

LoRa keeps the original20MHz XTAL GPTimer even with BLE fine capture selected.
The pinned ESP-IDF private ABI is checked before compilation. A single original
driver lock now encloses direct GPTimer latches around the same public MCPWM
software-capture call. Clock source, resolution, direction and running state
must match; no BLE clock, estimator sample or GNSS observation substitutes.
The unchanged400-tick width, preceding-anchor and original two-second expiry
guards still apply. `map_bracket_ns` reports the software bracket independently
from the conservative combined capture enclosure. Neither field is an RF/UTC
accuracy bound.

## Native LoRa capture coordinate

LoRa keeps its own group0 APB80MHz capture counter and model. HeaderValid
and bounded software CURRENT captures use that same counter; BLE keeps group1
and supplies neither phase nor frequency. A fixed origin and64-bit extension
refuse stopped/implausible counters, epoch changes and half-wrap ambiguity.
The original eight-second HeaderValid-to-consumption limit remains separate
from BLE's250ms event limit. Counter ticks are12.5ns; the existing estimator
input uses normalized16MHz integers, with62.5ns quantization.

The original XTAL20 mapping remains an independent admission guard. Physical
pairs still require preceding qualified anchors, the unchanged400-tick bracket
limit, two-second availability and original capture/source generations. Its
midpoint no longer contributes phase or frequency to the delivered LoRa clock.
The CURRENT-only channel has no GPIO, callback or IRQ; its bounded polling and
pinned SDK ABI/register hashes are checked offline. Both group0 and group1
APB timers hold their own maximum-APB PM locks while enabled. LoRa's CURRENT
channel joins its existing capture stop/drain; BLE parking cannot stop it.

The HeaderValid endpoint and99.328ms engineering delay input are unchanged,
with RF/UTC bounds still unknown. Native source/build checks, portrait previews
and host peripheral simulations do not qualify the changed delivered clock.
Preserve the complete prospective next-pair and actual60s HOLD populations,
including failures, source/capture withdrawals, missing witnesses and warmup.

## Native CURRENT diagnostics

The LoRa CURRENT sample pairs its80MHz hardware count and coarse health time
inside the existing bounded lock. The delivered UTC snapshot retains that
sampling time. Actual availability still checks source expiry and never renews
the original grant. The coarse witness does not supply LoRa phase or frequency.

A native failure retains its first CRC diagnostic capsule until reboot:
`current_rc`, `current_reason`, `current_raw`, `current_prev_raw`, `current_us`,
`current_prev_us`, `current_available_us` and `current_epoch`. A helper failure
uses error `-4096 - current_rc`; a counter failure uses `-8192 - current_reason`.
Reasons1–8 mean incarnation, backward coarse time, half-wrap coarse gap, raw
half-wrap ambiguity, extension overflow, stopped count, low rate and high rate.
Zero-filled fields mean no recorded CURRENT failure, not measured accuracy.
The capsule is volatile; the durable fault journal remains unavailable.


## Retained observer contracts

The native build records the two-mode30s/120s estimator, exact measurement
variance250000ns² and process scale1e-4 per acceleration mode. Qualification
retains its original capture, source, physical120s and180s training fences.
`lora_watch_contract` describes an additional authenticated same-context human
observer, never a live lease. `clock_visibility_contract` identifies first-pair
digital time, causal error from pair two and aged HOLD/META presentation.
`no_time_retention_policy` cancels only the no-time absence restart during healthy
active LoRa acquisition or after useful boot META/TZ is learned; it does not change actual-fault watchdogs or reported
synchronization. Its armed interval is720000000us (12minutes), selected only by
the N30 compile configuration; W12 retains its existing default.
`maintenance_lora_contract` separates a visible old operating
fault from generation-matched physical cleanup. Cleanup failures still refuse
maintenance within the original2s deadline. Long human HOLD freezes its rate at
300s with original ages; it is an explicitly unqualified approximation.

These contracts identify source behavior, not measured accuracy or installation
approval. Retain ordinary physical next-pair endpoints with actual model ages,
all startup/steady cohorts and every excursion above1us. Analytical60s and
actual finite60s HOLD endpoints are separate populations.

The ten-row LoRa console retains its existing rows. The new unqualified watch
extension in `N30_LORA_QUALITY` uses `watch_v1=` followed by exactly22 slash
separated values. The normal reader verifies both frame CRCs, rejects unknown
versions/counts/types/ranges, then expands these names automatically. Expanded
JSON retains `watch_v1_raw`; raw serial evidence retains the original bytes.
Direct-console field order is:

| Positions | Ordered fields |
| --- | --- |
| 1–4 | `watch_valid`, `watch_state`, `watch_reason`, `watch_mode` |
| 5–6 | `watch_sampled_us`, `watch_UTC_us` |
| 7–10 | `watch_pairs`, `watch_rejected`, `watch_missing`, `watch_unmatched` |
| 11–14 | `watch_age_ms`, `watch_error_age_ms`, `watch_span_ms`, `watch_prediction_age_ms` |
| 15–18 | `watch_prediction_n`, `watch_total_prediction_n`, `watch_rms_ns`, `watch_total_rms_ns` |
| 19–22 | `watch_max_ns`, `watch_over1us`, `watch_last_ns`, `watch_rate_ppb` |

Positions5–6 are unsigned64-bit timestamps;21–22 are signed32-bit. Counts,
ages and RMS are unsigned32-bit. Valid is0/1; state is0none,1ACQ,2TRACK,3HOLD,
4stale-META,5fenced. Reason is0none,2context,3source-withdrawal,4counter,
5OFF,6numeric/source-rate,7radio-fault. Prediction mode is0unknown,1observer,
2qualified delivery,3actual finite-HOLD model,4aged observer. Classification
uses the prior model/T0, not a completed trial's retained result. Unknown error
is `UINT32_MAX`; a first pair has no measured forecast error. This wire packing
saves repeated labels; it removes no observation or original buffer capacity.


Timing diagnostics retain `local20` as the original descriptor coordinate and
report `delivered20` separately when the successful N30 fine backend supplies
that physical stamp. Exact epoch/sequence/event/channel binds the handoff;
corrected Pair matching then requires its exact delivered tick. A handoff is
not an authenticated correction: unmatched rows retain `matched=0`, unknown
source UTC and no causal error. The reader keeps both coordinates. Conditional
descriptor-bin shadow bounds are unavailable for a substituted fine endpoint;
matched production causal errors remain diagnostics, with RF/UTC bounds unknown.
The observer changes no model, capture admission, resource owner or permission.


Current LoRa diagnostics provide the standard receive counters, immutable
clock/model observations and first operating-fault evidence. The withdrawn
packet-status/span probes are recorded in the [changelog](../../firmware/n30/CHANGELOG.md);
their historical parser support does not advertise a current receive capability.


Before a commissioning build, run the [coupled receiver gate](dual-timing-state-machines.md#coupled-pre-installation-gate)
and pass its `receipt.json` with `--state-machine-receipt`. Failed, incomplete or
stale-source receipts are refused before compilation. This offline gate grants
no hardware installation or timing-accuracy acceptance.

Direct GR3 renewal uses the [intersection of authenticated source grants](dual-timing-state-machines.md#source-envelope-renewal-and-physical-pairing).
The receipt records the direct follow-up policy. The gate exercises the
production receive path with authenticated packets, a missing follow-up
timestamp, and overlapping original and follow-up deadlines.
