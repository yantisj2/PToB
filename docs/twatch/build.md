# Build T-Watch Ultra

Copyright (c) 2026 Jonathan Yantis. MIT.

Read the [target guide](../../firmware/twatch/README.md) first. This is an offline
native port, using the same pinned ESP-IDF v5.5.5 and Xtensa toolchain as
[W12](../w12/build.md). The builder opens no hardware and marks output
`OFFLINE_NOT_FLASHABLE`. It uses the shared firmware retention lifecycle.

## Board boundary

The Ultra uses I2C SDA3/SCL2; AXP2101 at 0x34, XL9555 at 0x20 and CST9217 at
0x1a. Display QSPI uses CLK40, CS41, D0=38, D1=39, D2=42, D3=45 and RESET37.
The panel's visible columns start at 22. Radio SPI uses CLK35/MOSI34/MISO33,
CS36, RESET47, BUSY48 and DIO1=14. Radio SPI2 and display SPI3 are independent.
The expander uses pin 7 for display enable, pin 8 (P1.0) for touch reset and
pin 11 (P1.3) for the built-in radio antenna. This follows the vendor schematic
and board definition; the descriptive hardware table incorrectly lists touch
reset as pin 10, which is SD detection. GNSS uses receive-only UART1 at 38400 baud on MCU RX44; TX43 is not driven.
BHI260AP uses I2C 0x28, HIRQ8 and ALDO4 at 1.8 V; its Bosch RAM firmware
and selected driver are included with provenance. See [wrist wake](wrist-wake.md).
Native USB Serial/JTAG owns diagnostics. Shadow configures GPIO13 as input-only
PPS on MCPWM1 CH1, independently of RX17/CH0 and CURRENT/CH2. Its BLDO1 main
rail is enabled only for the awake visible face, with voltage/enable readback;
backup power and other rails are preserved. The PMU stays with the UI owner.
The main owner retires UART/capture; maintenance requires both retirement and
verified rail-off within the existing drain. This follows the
[LILYGO Ultra implementation](https://github.com/Xinyuan-LilyGO/LilyGoLib/blob/master/src/LilyGoWatchUltra.cpp);
physical routing, reception and power still require device checks.

W12 G1/RC7 and the N30 thermal estimator compile directly. Watch-owned source
selection and the selected LoRa observer adapter allow coarse time acquisition
without weakening backend authentication or precision gates. Selected main/radio/log adapters are recorded in
[imports.json](../../firmware/twatch/imports.json); W12/N30 firmware is unchanged.
The default clock uses 20 MHz units, but the descriptor-derived BLE receive
measurement still has 500 ns bins. Software fine-servo selection alone does not
improve that capture resolution. N30 GPIO4/5 fine capture and W12 calibration
must not be transplanted onto the watch’s NFC pins. Independent output bounds
remain unknown.

## Shared clock and PPS diagnostics

The [dual-radio guide](dual-radio-test.md) describes the parallel PPS export,
controller and exact calibration profile. `--dual-clock-profile` accepts only an
ignored profile bound to this device and fine-input profile. Omitting it keeps
shared-clock delivery disabled. Independent held-out BLE and LoRa offset
validation and candidate review are required before enabling delivery; GNSS
remains a witness. The builder records capability contracts and activation state
in its receipt. This does not alter installation authorization or USB guards.
Calibration bindings do not restrict authenticated root discovery. On an
unmatched source path the shared clock remains available, omits the extra path
correction and reports unknown calibration. Root roaming within the enrolled
trusted group keeps the same clock; another group/key requires trusted
enrollment. See the dual-radio guide for the distinction between live status
and frozen PPS observations.
An authenticated RC2 stream with a current physical correction can drive the
shared clock in `BLE_COARSE` while relative quality or its forecast is below
the fine-mode threshold. The watch shows RC2 with unknown precision and still
withdraws authority at the original permission deadline.

For a single relay (an RC1 parent), the watch starts with a 300 ms cumulative
correction age limit. A fresh physical map can use a 500 ms limit once the
receiver has trained, locked and passed its quality forecast. That limit applies
during acquisition and steady operation. Both limits include upstream time and
remain subject to the signed grant, service, replay and lease deadlines. A
permission gap withdraws authority immediately. Returning to the longer limit
requires a fresh eligible map. Direct and RC2-parent reception retain their
existing limits.

The watch measures sustained recovery separately over eight completed
one-second intervals on the same admitted stream. An average of at least 90%
usable time indicates recovery. Missing intervals earn no credit. A brief
expiry retains the recent samples. An empty authenticated carrier, a different
capture or clock context, or an observation pause over 250 ms clears the window.

Check the new owner paths against retained compiler stack receipts with:

```sh
python3 firmware/twatch/tools/dual_clock_memory_check.py \
  --build artifacts/watch-build-01 --out artifacts/watch-dual-memory-01
```

The separate [GNSS-free snapshot contract](gnss-free-snapshot.md) is available
through `clock read`. Its optional reviewed study profile can carry fixed
engineering priors onto unmatched paths while retaining unknown calibration.
Ordinary profiles default to matching-only extra corrections.

## Passive LoRa profiles in the P1 image

The [ESP P1 builder](../../firmware/common/provisioning/esp/build.py) enables
four [Standard LoRa profiles](../../protocol/standard-lora/contract.md) on the
SX1262 watch. The device-specific builder below retains LR. In P1 settings,
choose `lora = "rx"` or `lora = "off"` and set `lora_profile` to `"lr"`, `"mr"`,
`"sr"` or `"hf"`. All four profiles are receive-only.
Automatic discovery scans HF, SR, MR and LR.

The Settings screen shows the selected cadence. To change it for this boot,
send the framed command `lora off`, wait for `lora diag` to confirm OFF,
retired SPI, released capture and asserted reset, then choose `lora lr`,
`lora mr`, `lora sr` or `lora hf` and send `lora on`. This USB sequence keeps the watch
running. A busy receiver refuses profile changes.
Resuming reception requires fresh authenticated META and new pairs. Replay floors
survive the change. BLE remains preferred.

A profile command sets the first listening interval in the standard receiver.
For example, after a confirmed OFF, `lora lr` and `lora scan lr` both
start discovery on LR when followed by `lora on`. If the source disappears,
the receiver resumes searching without a reboot. An empty LR interval
allows a full 180-second META period plus the pending packet allowance.
The search then continues through HF, SR and MR. A matching pair may
extend listening until authenticated META arrives.

After losing an admitted HF or SR source, the receiver tries HF, SR and
MR a second time if the first pass heard no matching pair. This gives
a restarting transmitter another chance to appear before the 187 s
LR62 listen. A silent retry adds about 38 s before LR62. Cold starts
and loss of MR or LR62 keep the usual single pass. Matching pairs can
guide the search. Only fresh authenticated META admits a new stream.

| P1 receiver | Schedule | Data SF | Pair interval | META period |
| --- | ---: | ---: | ---: | ---: |
| LR | 12 | 8 | 30 s | 180 s |
| MR | 9 | 10 | 15 s | 360 s |
| SR | 10 | 8 | 5 s | 180 s |
| HF | 11 | 5 | 1 s | 60 s |

P1 HF uses the HTV4 SX1262 HeaderValid delay of 1,763,830 ns as a
provisional watch setting. In `lora diag`, verify `schedule=11`,
`model_delay_ns=1763830` and `calibration=HV4_PRIOR_UNQUALIFIED`.
The watch has no independent HF calibration. This delay applies once
at the radio event and leaves BLE and the other LoRa profiles unchanged.

The watch uses the HTV4 HF filter after each authenticated SYNC/FOLLOW
pair. The thermal model still checks readiness. Once eligible, the watch
uses the radio clock’s rate and phase slew directly. The LoRa RMS display
reports packet prediction error, which does not establish UTC accuracy.

On the Digital and Instrument faces, **LOCK** shows elapsed LoRa reception
as `MM:SS` for the first hour, `HH:MM:SS` from one hour and days and
hours from 100 hours onward.
The timer starts when the first authenticated pair completes. It counts
through display sleep and same-source META renewals. A skipped pair,
expired pair window, source or capture change, fault or radio shutdown
breaks the run. A gap shows `--` until a new run starts. A fresh LoRa
timer appears in `TWATCH_UI` as `shown_lora_lock_s` on the Digital face.
BLE keeps its PLL indication and P99 hold metric.

**LOR P95 <1us HOLD** reports how long at least 95% of sampled LoRa
clock predictions stayed strictly below 1,000 ns of absolute error.
The watch freezes each trained clock when delivered, including rate,
thermal terms and remaining phase slew. Each later authenticated SYNC
tests that clock against its compensated timestamp. The score includes
every observation through the first one at or beyond the indicated age.
HF tests 1–12 seconds, then 16, 20, 24, 28 and 32 seconds. Slower
schedules use multiples of their pair period within the projection limit.

Each age uses the latest 128 overlapping trials and needs 100 known
outcomes. A gap leaves unfinished trials unknown unless an error already
reached 1 µs. Unknowns count against passing. A context or capture change,
loss of the model or radio shutdown clears the history. `--` means no
current result, `<1 s` means the first HF age failed, and `>=` marks a
lower bound. These samples cannot establish continuous accuracy between
packets or independent UTC accuracy. They never extend clock validity.

In `TWATCH_UI`, `lor_p95` gives seconds, lower-bound flag, trial count,
non-passes and unknowns separated by slashes. `lor_p99` gives seconds
and the lower-bound flag for comparison. Both use −1 while warming up.

LR receives discovery META on 922.4 MHz at SF11, 500 kHz and 4/8.
It follows deterministic hops for SYNC and FOLLOW at SF8, 62.5 kHz and
4/5. Four authenticated pairs can establish the initial fit when the
earlier pairs predict the latest SYNC within 10 µs. The 102.5 ms
HeaderValid delay is an engineering prior. The dial can show a
provisional prediction before full training. That reading has no
clock authority.

LR stays awake while tracking. Live pairs can maintain tracking beyond
the 420 s observation lease through missing META. The physical clock
permission expires 120 seconds after the last pair. MR retains its 420 s
lease and guarded sleep after four consecutive pairs and a META interval.
SR listens continuously with a 240 s lease.

MR and SR omit the LR correction, including study priors. The P1 SR
model uses the median difference between eligible
BLE and LoRa projections at the same tick on a common root. This relative
fit includes path and reference bias. Absolute UTC accuracy and physical
sleep behavior require independent validation.

The Shadow face powers the GNSS witness. Its BLE comparison is separate
from the LoRa measurement. Use [dual PPS reads](dual-radio-test.md)
to check the LoRa capture, reference, eligibility and projection. A
running radio fit alone does not establish PPS coverage.

## Inputs and build

Use ignored owner-only device, enrollment and shared registry files. Device schema:

```json
{"board":"lilygo_twatch_ultra_v1","radio":"sx1262","factory_mac":"02:00:00:00:00:01","device_id":"0000020000000001","label":"Watch-test","legacy_wire_id":12}
```

This identity is synthetic, for offline compilation only. Actual onboarding
requires factory-MAC verification and a `twatch` row in the shared registry.
Do not infer radio type from the USB serial. An SX1280 cannot receive the current
922.4 MHz fallback. Enrollment uses the existing group/epoch/PSK schema. It
defines which trust group can authenticate. The active root, BLE parent and
LoRa emitter are discovered locally. A different group ID, key epoch or PSK
requires matching enrollment. Every source change requires fresh authentication.

```sh
python firmware/twatch/tools/build.py --idf "$IDF_PATH" \
  --out artifacts/watch-build-01 \
  --enrollment artifacts/local/enrollment.json \
  --device-config artifacts/local/watch.json \
  --registry artifacts/local/registry.json
```

LoRa RX starts enabled and discovers compatible authenticated transmitters in the
enrolled trust group. The receiver has no transmitter factory pin. Sixteen
non-evicting emitter replay floors survive radio OFF/ON until physical reboot.
The LoRa worker stores these floors in PSRAM, outside the interrupt and DMA paths.
An emitter change requires fresh metadata and timing pairs; old fit and quality
do not transfer. At capacity, previously admitted emitters can still return
and additional emitters are refused. Run only one transmitter on the channel,
as required by T096.
The candidate uses a 16 MiB flash configuration and 1,536,000-byte application
ceiling. This is a compiler layout, not evidence of the incoming factory layout.

Before installation: verify exact USB/factory identity, exclusive ownership,
security state, actual app partition and active OTA selection, compatible recovery,
original bounded drain where supported, and selected source/build review. Use
app-only write bounds, actual new-application readback and protected-prefix/tail
comparison. No whole-flash backup is part of ordinary updates. Do not erase
factory partitions to make this candidate fit. Native success is not permission
for hardware deployment or a precision qualification.

Host rendering needs a C++17 compiler. Font regeneration additionally requires
Pillow and the OFL Rajdhani SemiBold font; the generated atlas and font license
are included. Preview values are synthetic and must not be shown as observations.

Run all offline watch regressions, including UI, radio owners, power, Shadow PPS,
console capacity and capture parsers, with the pinned public SDK cache:

```sh
python3 firmware/twatch/tools/check.py --idf "$IDF_PATH" --out artifacts/watch-check-01
```

Each check writes its own log; `receipt.json` reports the complete result. Use
`--list` to inspect the checks without running them. Native builds and retained
compiler stack audits remain separate. For UI checks and previews alone:

```sh
python3 firmware/twatch/tools/test.py --out artifacts/watch-host-01
```

This produces 107 actual-renderer PPM previews and a host-check receipt.
The tests cover navigation, settings bounds, first-touch wake consumption,
expired timing, framebuffer guards and all screen destinations. Solar checks
cover fixed Central time independent of the mesh display zone, all eight visible
sunrise/sunset and twilight crossings, opposite-sun clock geometry, bounded
12px/s acquisition motion, position retention when astronomy becomes unknown,
and cached/full-frame damage equivalence for the moving clock. Geometry checks
cover all eight event/chord alignments and band ordering across 365 days,
solstices/equinoxes, per-event DST offsets and a wrong-offset reuse guard, fixed
civil cardinal positions, antialias-aware case/main-circle clearances and the
conservative 100px rounded aperture. These remain offline software checks.

Battery checks cover panel-state integration, missing/invalid gauge reads,
24-hour retention and ring wrap, boot reset, scale navigation, USB manual sleep
and PMU-key acknowledgment/failure handling. Nine Battery fixtures cover all
four scales, empty/unavailable history, low battery, USB power and gauge gaps.

The focused timing checks also run offline, without enrollment or a native
builder:

```sh
python3 firmware/twatch/tools/servo_tests.py --out artifacts/watch-servo-01
python3 firmware/twatch/tools/holdover_tests.py --out artifacts/watch-holdover-01
```

The first checks the shared N30 dense software servo and a legacy negative
control. The second checks future-pair sampled P99, warmup, missing witnesses,
source/RX-epoch resets, queue overflow and propagation to the watch model.
The bounded pair queue keeps floating-point observer work out of the BLE
callback. `dual read 0 0` exposes `p99_*` counters, scope, queue loss, maximum
main-task work and the current waiting reason in `TWATCH_SOURCE`. These checks
establish software behavior; synthetic nanosecond values are not hardware
accuracy evidence.

## Shadow receiver and statistics

The fourth face opens the u-blox MIA-M10Q receive stream without sending receiver
configuration or time aid. The bounded NMEA parser checks checksums, freshness,
coherent valid RMC and GGA fix state. GSV multipart reception commits only when
complete; missing or malformed elevation/azimuth retains signal strength but
never becomes a plotted position. The visible bars show up to twelve strongest
received signals; the retained sky population is bounded to sixteen.

A bounded physical PPS queue remains separate from radio packet association,
receiver training and clock authority. The fine profile projects the capture
into its existing 20 MHz coordinate; the default GPTimer profile uses a sampled
cross-counter enclosure and reports it. Neither establishes calibrated accuracy.
BLE witness maps preserve publication availability, scope and original expiry;
racing, missing, expired or unreferenced edges do not enter statistics. Collection
also requires the actual selected clock to be fresh BLE/RC1/RC2. LoRa, RC9,
local HOLD or selection expiry hide the results immediately.

Each visit has a fresh phase-blind ten-second settling interval. A reference,
source/scope or capture-incarnation change, sequence loss or PPS gap over 1.5 s
restarts it. The startup boundary is excluded; subsequent usable edges supply
signed MEAN, RMS and interpolated P99 magnitude. Histogram bins are exact through
1023 ns; wider power-of-two tails carry `~`, matching the T096 UI convention.
Short permission gaps on the same selected path pause its population, with no
permission renewal. Ineligible PPS edges increment skipped coverage and cannot
enter the sums. A newly eligible physical edge is required before the retained
same-context population becomes current again; LoRa/RC9/None selection, actual
clock-context changes, GNSS reference loss and PPS discontinuities clear it.
No phase-dependent rejection or runtime GNSS correction is applied. Missing/skipped
counts remain in diagnostics. The histogram/parser/witness workspace is allocated
only in PSRAM, without an internal-RAM fallback or flash writes.

The existing `TWATCH_UI` row appends compact `shadow_version=1` power/owner,
stage, fix, pulse and validity fields. Authenticated `shadow diag` returns a
separate five-row response with `TWATCH_SHADOW` reception, settling, population,
missing/skipped and fault details. Full normal status retains its fixed frame
budget; GNSS detail cannot displace it. CRC framing stays fixed.
Authenticated `ui face 0` through `ui face 3` select a face through the UI owner.
`ui sleep` requests manual panel sleep; `ui page 0` wakes the face. These commands
queue work to the display owner and are refused during maintenance.
Fine diagnostics expose CH1's GNSS auxiliary contract; leave Shadow before a
finite fine-capture command. Partial starts and cleanup failures remain owned
until their stop path proves retirement. `prepare_update` cannot acknowledge a
live GNSS rail or capture owner.

```sh
python3 firmware/twatch/tools/test.py --out artifacts/watch-shadow-host-01
python3 firmware/twatch/tools/fine_tests.py --out artifacts/watch-shadow-owner-01
```

These exercise synthetic reception, metrics, source withdrawal, the actual
capture owner and all four faces. Native compilation and preview review are
offline preparation; they do not establish installed reception, bias or energy.

The actual-controller regression additionally exercises PMU acknowledgment
preemption, partial UART/PPS starts, retained first cleanup failures, original
owner retirement and a new ten-second population after source/face changes:

```sh
python3 firmware/twatch/tools/shadow_tests.py --out artifacts/watch-shadow-controller-01
python3 firmware/twatch/tools/energy_tests.py --out artifacts/watch-control-01
```

The second command compiles the real output worker, extracts the production
common-row printf templates, expands every numeric field to its full type width
and bounds strings conservatively at 64 bytes. It checks total frame capacity,
fragmented strict parser replay, CRC rejection and the compact maintenance
handshake. Synthetic SDK/USB tests do not establish physical USB or GNSS behavior.

## USB ROM entry

The watch keeps the ESP32-S3 native USB Serial/JTAG console active, including
while its screen sleeps. Use the Console V3 CRC parser in
`firmware/twatch/tools/framed_console.py` with the exact installed build identity.
Builds declaring `BOUNDED_CONTROL_V1` provide read-only `v12 control NONCE`, with
a fixed control field set in the same ten-row V3 envelope. All mutation
acknowledgments and refusals use that bounded form. Detailed parent, fit,
satellite and battery-history populations cannot grow this path. The normal
verbose status remains available for inspection; the recovery helper selects
compact control from the exact build receipt. A fresh complete control response
supplies a single-use ticket bound to factory MAC and boot session. Both CRCs,
original response deadline and current-request coverage are still required. Send `prepare_update` using that ticket, then poll fresh status
until `application_drained=1` (`update_stage=2`). This stops BLE, LoRa, capture
and the display/settings worker within the original two-second deadline.
Images declaring `CONTROLLER_OFF_V1` additionally require host exit and actual
controller deinitialization: `ble_controller=0`, `ble_power_stage=6`,
`ble_power_off_ack=1` and `host_ready=0`. Older activity-only images retain their
original initialized-host checks. The helper can resume an already successful
READY drain, using its original completion/deadline and a fresh command ticket;
it never retries or renews a faulted drain.

For `BOUNDED_CONTROL_V1`, the host additionally requires direct display and fine
retirement, no fine cleanup fault, and actual GNSS rail/UART/capture retirement
with no pending power transition or cleanup fault. A displayed OFF snapshot does
not substitute for these physical owner proofs.

`FAULT_CLEANUP_OFF_V2` and `RESERVED_WORKER_FAULT_CLEANUP_OFF_V3` supply
current-generation physical BLE and LoRa retirement proofs. Both permit retained
operating-error history only when
controller/host/NPL/capture retirement and the original cleanup deadline are
proven; any cleanup error, missing proof or stale generation still refuses the
update. A BLE Init/Sync failure receives one bounded cleanup attempt. Once
physically OFF, the 90-second supervisor may restart the radio with a fresh
admission ID. Stop/deinit failures never receive a renewed cleanup lease.
The host-tail callback closes producer admission; the worker then waits for
in-flight posters and readers to retire before SDK teardown. This separation
allows the higher-priority host callback to preempt its own posting worker
without mistaking that post for an unsafe external owner. The original deadline
still applies. The running timing counter and learned rate are retained through
radio recovery.

The watch reserves the BLE lifecycle worker's internal stack at boot. The worker
sleeps between transitions, so `ble_power_worker=0` means no transition work is
pending. Shutdown can start even when the remaining internal heap is fragmented.
Task-only USB console buffers use PSRAM, leaving internal memory for the radio
controller and the display's DMA buffers.

Explicit BLE OFF takes over an in-flight parent rebind using the earlier drain
deadline. A failed rebind can still shut down if retirement is proven within
that deadline. A standby periodic create that succeeds during cancellation
becomes a handle to retire. Controller shutdown waits for both periodic owners
and their callbacks. The dedicated LoRa receiver continues independently.
The first-fault flash record remains available after successful recovery.

With a new ticket, send `bootrom`. The firmware waits for the complete response
and USB transmit drain, sets the S3 force-download flag and restarts into ROM.
The acknowledgment has a separate 1.5-second deadline; expiry cancels the reset
and cannot extend the maintenance drain. Failed drains and stale/wrong-session
commands cannot enter ROM. No flash or eFuse is written by this command.

Watch host tools prefix each status or mutation with NUL followed by LF. NUL
invalidates an unfinished input line; LF returns the parser to a clean boundary.
This recovers from binary ROM probes, oversized input and interrupted serial
commands without executing a pending partial mutation. A bare newline is not a
safe substitute. Fresh nonce, session, ticket and original deadline checks still
apply; this does not authorize a radio restart or bypass a failed drain.

This path requires a responsive application and USB connection. For a crashed
application, retain the physical recovery path: hold the lower-left BOOT button,
press/release the recessed right-side RESET button between USB-C and the SD
slot, then release BOOT. The upper-left button is power, not reset. See
[LILYGO's download-mode instructions](https://github.com/Xinyuan-LilyGO/LilyGoLib/blob/master/docs/lilygo-t-watch-ultra.md#entering-download-mode-on-the-t-watch-ultra).

With `pyserial` and `esptool==4.12.0` installed, the bounded host tool performs
this exchange and verifies the ROM factory identity:

```sh
python firmware/twatch/tools/usb_bootrom.py enter \
  --factory VERIFIED_FACTORY_MAC --receipt artifacts/INSTALLED_BUILD/receipt.json \
  --out artifacts/watch-rom-entry-01
python firmware/twatch/tools/usb_bootrom.py run \
  --factory VERIFIED_FACTORY_MAC --receipt artifacts/INSTALLED_BUILD/receipt.json \
  --out artifacts/watch-rom-return-01
```

`run` clears the volatile force-download bit and uses Espressif's S3 watchdog
reset to exit ROM; verify fresh application status afterward. Neither command
writes flash. The tool requires exclusive native USB ownership and fresh ignored
output directories. Its diagnostic port suppresses DTR/RTS transitions so simply
opening the console does not reset the watch. Physical recovery remains available.

## Mobile reception and gesture checks

Run the watch-specific actual-codec regression harness offline:

```sh
python3 firmware/twatch/tools/radio_tests.py --idf artifacts/public-review/esp-idf \
  --out artifacts/twatch-radio-check
```

For an explicitly authorized, connected watch, `mobile_capture.py` records finite
CRC-framed status, both radio paths, display timing and IMU events. It requires
pyserial, an unlocked macOS desktop, exclusive USB ownership, exact factory MAC
and the installed build receipt. Logs remain owner-only in ignored artifacts.

```sh
python3 firmware/twatch/tools/mobile_capture.py --factory "$WATCH_FACTORY" \
  --receipt "$WATCH_BUILD/receipt.json" --out artifacts/twatch-mobile-check \
  --seconds 180
```

The default capture is read-only. `--relay "$RELAY_DEVICE_ID"` explicitly selects
that authenticated relay on the watch after 30 seconds, then requests AUTO for
the final 60 seconds. It requires an initially unpinned AUTO watch and attempts
restoration on failure. It does not configure the relay itself. Inspect both the
command acknowledgement and following/root/path diagnostics; an accepted parent
request alone does not prove relay reception. A missing relay remains a failed
availability observation. The tool never flashes or resets a device.

For an explicitly authorized RC1 → direct BLE → RC1 comparison, combine
`--relay VERIFIED_RELAY_ID --bidirectional --radio-only --fine-monitor --seconds 360`.
The watch must initially follow a direct GM in AUTO. The harness derives that
GM's identity from the fresh authenticated snapshot, requires the relay's fresh
admission to preserve the same root/boot/source, and allows at most45s per
admission followed by60s of observation. It restores AUTO and verifies completed
owner rebind, including on failure. A source that is not currently advertising
cannot complete its leg. The summary retains sampled source transitions,
admission latency, held/time-missing observations, backward steps, servo and P99
diagnostics, with unknown RMS retained explicitly. These are firmware observations,
not independent UTC/output accuracy. Run the policy/report guard offline with
`python3 firmware/twatch/tests/roaming_capture_test.py`.

For cold LoRa admission, allow at least one six-minute metadata cycle plus a
30-second timing beat; a short capture can see RF packets without usable time.
Check source continuity, actual LoRa packets and fitted/predicted error separately.
The harness reports monotonic displayed UTC and render/transfer times; it cannot
measure independent UTC accuracy or diagnose visible panel tearing without a
physical observation. Use [wrist-wake checks](wrist-wake.md#validation-limits) for
motion recognition and its display duty cycle.

Native USB Serial/JTAG boot-ROM reset is also a recovery path when an application
fault prevents the healthy software-entry check from passing. Retain the failure
and completed original-drain evidence; verify the exact ROM factory identity
before any app-only write. A reset is not evidence that a failed receiver became
healthy, and it must not silently restart or extend a maintenance drain.

For an explicitly authorized exact-watch field-control check, add `--radio-cycle` to `mobile_capture.py` with `--seconds 120` or longer. It exercises the same Settings action queue over fresh Console V3 tickets, verifies each owner OFF and ON, and restores both ON. It cannot be combined with the relay selection test. This checks receiver lifecycle, not supply current or RF silence.

The finite capture also writes `receiver.json`: full BLE owner/admission/train
snapshot transitions, RX association counter changes, selected-source changes and
P99 readiness/reason transitions when the installed build supplies them.
Compact diagnostic rows are excluded from BLE lifecycle comparisons. Counter
resets are reported rather than subtracted, and mixed boot sessions are refused.
This distinguishes an owner stuck OFF from repeated parent/train changes without
printing in radio callbacks. Intermediate events may be missed; a snapshot does
not establish an RF cause. The strict discipline refusal counter is not the
corrected G1 model's acceptance count.

For an existing private capture, generate the same report offline:

```sh
python3 firmware/twatch/tools/receiver_report.py \
  --frames artifacts/watch-mobile-check/frames.jsonl \
  --out artifacts/watch-mobile-check/receiver-review.json
```

After a BLE-toggle instability report, first capture the unchanged state, then
use a separately identified finite `--radio-cycle` run to compare lifecycle,
parent identity, RX epoch, matched/missed/ambiguous deltas, source continuity and
holdover readiness. Keep failed windows and operator observations. A successful
restart and a working display do not establish timing-train stability.

Use `--radio-only` when IMU testing is intentionally deferred. This requests no motion snapshots and skips IMU acceptance checks; the summary explicitly records `imu_evaluated: false`. Receiver, display, identity, CRC, ownership and response-deadline guards remain enforced. It does not restart the IMU or change either radio.

For a BLE-specific recovery comparison, `--ble-cycle --radio-only --seconds 180` verifies both radios initially ON, disables BLE at 30 seconds, restores BLE at 40 seconds, and keeps LoRa ON throughout. It uses the existing Settings action queue and owner retirement checks. It cannot be combined with relay selection or the full radio cycle. The remaining window records reacquisition and source/holdover transitions; a passing owner lifecycle alone is not servo qualification.

For an isolated display-load comparison, `--wake-face --radio-only --seconds 120` wakes the current face once after ten seconds using the console page action. It leaves radio selection and settings unchanged, records the actual awake/asleep snapshots, and cannot be combined with radio cycles, relay selection or IMU diagnostics. The saved normal sleep timeout still applies; use the recorded state rather than assuming a ninety-second timeout.


For descriptor-resolution inspection, `--timing --radio-only --seconds 60`
starts a finite, every-fourth-event observer and retains original stamp, bridge
and causal-pair fields. It stops the observer explicitly. A 20 MHz timestamp
unit does not establish 50 ns physical capture resolution.

The optional `--fine-rx-shadow-profile` build input reserves the unused microphone
CLK GPIO17 for RX-only RW238 capture through MCPWM1. It requires an ignored,
exact-factory profile and a separately reviewed electrical-route record. The
profile binds the board, SX1262 variant, schematic hash and review hash. TX is
not routed; GPIO18 remains the microphone DATA output, and LoRa keeps MCPWM0.
The default build drives no fine-capture pad. This shadow profile cannot steer
the clock or import N30’s phase translation.

The separate `--fine-rx-profile` input selects a continuous RX17 relative G1
backend, mutually exclusive with `--fine-rx-shadow-profile`. Its exact-factory schema uses mode `TWATCH_ULTRA_RX17_RELATIVE_FINE`,
the same electrical-review fields, and explicit `phase80`,
`phase_evidence_sha256` and
`endpoint_class: {"phy": 0, "pdu_length": 191, "ext_header": 0, "extra_us": 4}`.
The phase must come from a retained watch training/held-out association analysis,
not the N30 calibration. Only matched captures with that endpoint class and a
valid, applied radio reference enter the fine fit. Other packets supply no fine
sample; authenticated coarse permission and separate LoRa tracking keep their
existing rules. The hardware falling capture alone supplies phase; the
descriptor locates its association interval. Delivery rounds to 50 ns units.
Neither the raw timer resolution nor this fixed coordinate convention proves an
RF endpoint, UTC bound, or output accuracy.

The continuous backend starts before BLE, excludes finite raw/window commands,
and releases its RX route on containment or maintenance. `--fine-monitor --timing --radio-only` reads its counters and original-versus-delivered timing
records without starting or stopping that owner. A production trial must verify
actual fine substitution, causal RMS, P99 readiness, source continuity and radio
restart behavior; a native build or sparse association cohort does not do so.

On an explicitly authorized, verified shadow image, `--fine-shadow --radio-only`
records raw edges. `--fine-windows --radio-only` instead records a bounded
64-packet cohort, complete packet/descriptor/bridge/pair metadata and every
retained edge before acknowledging each window. Both modes accept at most
600 seconds, exclude radio toggles and IMU tests, and verify capture release
on exit. Window failures, missing pairs, overwritten history and late callbacks
remain in the evidence. Raw capture and packet association are separate from
servo performance and independently measured output accuracy.


For a separate relay-class association cohort, combine `--fine-windows` with
`--relay VERIFIED_RELAY_ID --radio-only --seconds 180`. The harness requires
initial AUTO selection and both radios ON, verifies the requested peer is
an authenticated following RC7 relay within 45 seconds, then starts the finite
window recorder. It stops and verifies recorder release before restoring AUTO,
and also attempts AUTO restoration on failure. Requested, received and missing
cohort records stay distinct; do not pool different parent/capture incarnations
when deriving a phase convention.


For an installed, separately authorized relative-fine image,
`--fine-monitor --timing --radio-only --seconds 180` reads the continuous fine
owner while recording original and delivered timing stamps. It does not start
or stop the production counter; it only starts and stops the finite timing
observer. The parser checks the reported phase against the installed receipt.
Use `--fine-monitor --ble-cycle --radio-only --seconds 180` for a separate
BLE OFF/ON comparison with LoRa left ON. Record actual RMS, holdover readiness,
association failures and source transitions; neither a build nor a successful
owner restart establishes sub-100 ns operation.

### Focused BLE roaming recovery check

```sh
python3 firmware/twatch/tools/roaming_tests.py --idf "$IDF_PATH" --out artifacts/watch-roaming-01
```

This runs the watch-specific loss timer and actual shared receiver owner against
synthetic controller APIs. It checks loss without fresh discovery, bounded retries,
OFF/busy/fault suppression, original cleanup deadlines, and a new GM entering fresh
admission after the old PA handle drains. Actual GR3 and authenticated RC7 codec
cases exercise first-pair rate reuse after more than thirty seconds, both relay
depths, incompatible GM phase changes, missing/authentication/replay guards and
untrained successor chains. Native owner cases keep the trained oscillator
through parent rebind and BLE OFF/ON; coarse admission alone remains HOLD.
These are offline software checks, not field roaming or precision acceptance.

BLE100 AUTO uses a second periodic sync for short surveys while the primary
continues receiving. A healthy survey is due after 30 seconds on a usable
relay, then at least 60 seconds between surveys. A survey has six seconds
to discover and sample candidates. An incumbent's due session renewal takes
priority over starting a survey. A coarse refresh warning alone does not defer
sampling on a current relay. A direct GM starts alternate surveys only after
a timing loss lasting at least 750 ms. The admitted root identifies the
GM locator for a relay watcher even if the scan misses its advertisement. The watch retains up to
three alternate relay locators and prioritizes less recently sampled ones in
healthy surveys. On loss, a recently qualified route takes priority.

A healthy relay can switch to its GM or a shorter route after at least 12
advancing authenticated reports, six advancing correction carriers and 650 ms
of observation. Fresh JOIN has its existing five-second bound and fresh relay
admission has its existing two-second bound. Admission can finish after the
survey's sampling deadline. Gaps between periodic reports during GATT setup
or challenge/proof leave the qualified exchange running under its original
deadline. Same-owner, same-scope and selection checks continue throughout.
Final admission and warm handle promotion require fresh periodic evidence.
A timely authenticated response allows the old
primary to retire within its original drain bound. Only the new primary capture
epoch can deliver physical timing.

`roam_try` reports healthy surveys, GM create attempts, relay create attempts
and preference-based admission requests. `roam_rx` reports callbacks and
authentication. `roam_relays` gives the three currently tracked relay identities
that passed a survey. Each row starts with its revision number.

The standby owner keeps extended scanning active through the bounded sync
acquisition. The controller needs SyncInfo advertised during the scan to acquire
the second stream. [Bluetooth Core, HCI §7.8.67](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core-60/out/en/host-controller-interface/host-controller-interface-functional-specification.html)

For a live AUTO handoff test on the watch, `rc-parent release` removes an
applied diagnostic relay pin once the receiver confirms the bound relay still
provides usable timing. The host decides on its next poll. Check for an AUTO
target in a fresh status row and the same relay and capture epoch before
watching for the normal GM handoff. The relay lease and timing expiry retain
their original bounds.

### Radio fault recovery and retained evidence

Enabled radios receive an owner-local recovery request after 90 continuous
seconds of fault. A primary periodic-sync termination that positively confirms
closure after its deadline keeps the fault record and can request immediate
BLE owner recovery. Repeated attempts are spaced by at least 90 seconds. The owner must prove that its original bounded shutdown
completed before starting a fresh generation. An unexpected successful
periodic-sync callback can leave an untracked controller handle. Recovery
reason 9 blocks same-boot rearm until the controller owner is retired. The
journal retains its handle, callback epoch and observation time. A stale
failed create owns no handle and leaves the current BLE generation alone.
Standby create cancellation allows an 8 ms host-queue window for an in-flight
establishment callback and keeps the original drain deadline.

If an enabled BLE fault persists for five minutes, the independent supervisor
restarts the watch. It also restarts after a main task or expected NimBLE host
heartbeat stays stalled for five minutes. The heartbeat is classified as
stalled five seconds after its last progress, and the supervisor checks these
deadlines every 250 ms. Successful same-boot recovery clears the fault timer.
Explicit BLE OFF, power-off and maintenance suppress the restart. An absent
timing source or LoRa fault alone leaves the watch running. After restart,
both radios start as on any normal boot and acquire fresh authenticated timing.
The display may lose retained time during restart and reacquisition.

BLE remains active while LoRa supplies the face. Retained BLE estimates and
fresh presentation snapshots cannot renew receive availability. A fresh usable
LoRa candidate takes over after 30 seconds without BLE receive progress, after
three observed synchronization/transport failures without recent real BLE progress
within 60 seconds, or sooner
when BLE authority expires (after the 500 ms glitch guard). BLE takes priority
back after 30 seconds of qualified healthy reception. Counter increases caused
by an expiry repaired with real receive/pair progress within 500 ms do not reset
that qualification or force a fallback. A retained estimate or refreshed display
snapshot cannot count as progress. Individual gaps shorter than 500 ms pause
the qualification clock; their total budget is 1.5 seconds per qualification
window. Longer/frequent gaps or a changed authenticated context restart it. Missing LoRa cannot
supply time; the existing display-only held clock continues independently.

`TWATCH_SOURCE` also exposes the source selector's reasoning: `ble_return_block`
has bits 0–4 for unusable candidate, missing fresh authority, no recent RF
progress, incomplete return qualification, and an unrepaired failure burst.
`ble_return_resets` counts qualification restarts; `ble_return_reason` retains
1=unrepaired failure, 2=context change, 3=gap at least 500 ms, 4=exhausted gap
budget. `ble_switch_reason` retains 1=initial selection, 2=BLE selected,
3=failure burst, 4=stalled progress, 5=lost fresh BLE, 6=prior source unavailable,
7=other source. Raw model expiry/window miss/setup counts, ignored repaired
failure counts, accumulated gap time and actual progress age distinguish RF
loss from a repaired permission interval. These fields are generated on USB
request from RAM; they add no continuous flash writes.

`dual read 0 0` exposes `ble_fault_*` and `lor_fault_*` fields in the existing
`TWATCH_SOURCE` row, with retained reason codes for each
radio: episode cause, API/return code and timestamp, callback/capture epochs, PA
handle/SID/interval/address match, owner drain flags/deadlines and parent/root.
BLE cause codes are 1=API error, 2=periodic callback epoch mismatch,
3=periodic context mismatch, 4=capture adoption failure, 5=unknown fault,
6=watch BLE power lifecycle failure, 7=NimBLE host reset with the SDK reason
in the return-code field. For cause 6, stage/site and return code
identify the latest operating or cleanup failure. The Sync substage/site is
meaningful only when the failed stage is Sync (8); for Init or cleanup failures,
use the failed stage and return code. Boot-first fields preserve the
first lifecycle failure. Its owner bits 0–5 mean requested, host running, worker
running, OFF acknowledged, cleanup active and operating fault; bits 8–15 carry
the controller state.
Boot-first and latest API history are separate context, never silently reused
as the cause of a later episode. A cause code identifies a firmware refusal,
not an RF explanation. `*_build` is FNV-1a of the firmware build ID; `*_boot` separates sessions.
Events are 1=fault observed, 2=recovery queued, 3=request refused, 4=fault cleared,
5=main/host heartbeat stalled, 6=BLE owner rearmed, 7=BLE worker refused recovery,
8=supervisor restart, 9=unexpected ESP-IDF boot reason.
Rearmed means a fresh owner activation was admitted, not authenticated timing. Clearing a fault does not erase its displayed
reason. `ble_recovery` separately reports attempts/rearmed/refused/pending/reason.
Recovery reasons are 1=queued, 2=rearmed, 3=original drain not proven,
4=owner not quiet, 5=other radio owner busy, 6=new fault/generation,
7=admission refused, 8=cancelled, 9=unretired periodic owner. BLE `*_owner`
bits 0–6 mean deadline exceeded, OFF acknowledged, owner busy, stopping,
unretired periodic owner, explicit OFF and G1 fault latch. LoRa bits 0–4 mean OFF acknowledged,
SPI retired, capture released, reset asserted and cleanup fault. Callback
SID/address fields are observations only for the applicable callback cause;
zero/false on an API or unknown cause must not be inferred as a mismatch.

Use `dual read 1 0` through `dual read 8 0` to read each committed ring slot;
`rf_slot_valid=0` means empty/unavailable. Reads use RAM snapshots of committed
records and cause no flash access. Slot order is physical, not chronological;
compare record sequence numbers. The normal `dual read 0 0` shows latest reasons.
`dual read 9 0` and `dual read 10 0` expose the separately committed first BLE
and LoRa fault. These two records survive ring wrap, radio recovery and reboot;
they are never overwritten by later faults. A record is available only after
a fault has been committed by an image supporting these dedicated slots.

The eight-slot NVS ring and immutable first-fault slots accept both record
versions. Event writes run on a separate task. Identical recovery refusals in
one episode use one record. Failed writes are retried with the original record
until they succeed or the bounded RAM queue is stopped. Queue overflows and NVS
errors stay visible through `rf_dropped` and `rf_storage_rc`. Maintenance stops
new writes and includes any in-flight commit in its original application
drain. The firmware preserves the existing NVS partition on initialization
or write errors.

`dual read 11 0` displays the latest supervisor restart packet from its
dedicated NVS slot. The supervisor saves the packet in checksummed RTC memory
before restarting. The next boot commits it to NVS independently of the USB
console and display. `rf_restart_pending=1` means replay is still awaiting
storage. RTC evidence can be lost if power is removed before it reaches flash.
The current ESP-IDF reset reason is available as `rf_boot_reason`. Exception,
hardware watchdog, brownout, power-glitch and CPU-lockup reasons also produce a
boot event in the ring when reported by the SDK.

A selected committed version 2 record adds:

- `rf_main_us`, `rf_host_us`, `rf_ble_fault_us` and `rf_sync_until_us` for owner
  heartbeats, the observed BLE fault start and the sampled timing deadline.
- `rf_hci` for the pending periodic HCI opcode in hex and its start time.
  `rf_power` gives the last BLE lifecycle stage, generation, return code,
  SDK operation and resource mask. `rf_attempts` is recovery requests/refusals.
- `rf_lora` for last LoRa stage, SPI error count and timing-edge timestamp.
  `rf_usb` gives USB write errors/frame drops. `rf_flags` bits 0–6 indicate USB
  power, BLE requested, LoRa requested, LoRa active, LoRa fault, LoRa time valid
  and BLE host ready. Radio and USB fields reflect the last main-task sample.
- `rf_record_storage_rc`, `rf_boot_reset`, `rf_next_boot` and `rf_next_reset` for
  storage status at capture and ESP-IDF boot provenance. The next-boot fields
  are specific to replayed restart records.

Offline timer, persistence and failure tests:

```sh
python3 firmware/twatch/tools/watchdog_tests.py --out artifacts/watch-watchdog-check
python3 firmware/twatch/tools/roaming_tests.py --idf "$IDF_PATH" --out artifacts/watch-ble-owner-check
python3 firmware/twatch/tools/radio_owner_tests.py --out artifacts/watch-lora-owner-check
```

These use the actual supervisor and journal with simulated storage. They cover
the 90-second retry, five-minute restart threshold, owner stalls, maintenance,
legacy record reload, ring bounds and restart-packet replay after a storage
failure. Native-owner fixtures cover the standby cancel race, bounded retirement
and fresh admission. Field qualification requires reproducing the fault on the
reviewed hardware, observing the timed recovery and authenticated reacquisition,
and reading the landed flash record after reboot.

### User-button power-off

The lower-left GPIO0 button accepts two short clicks (each at most 600 ms,
release-to-release at most 450 ms), with 40 ms stable-edge debounce. GPIO sampling runs every 5 ms on the existing
ESP timer service, independently of display rendering and I2C waits; its callback
only updates the gesture state and bounded mailboxes. A single
click retains wake/launcher behavior after the double-click window. Startup-held
BOOT is ignored until released. Shutdown uses the original two-second owner
drain and waits for button release; it does not bypass drain faults or reset the MCU.
After the display/I2C owner exits, the main task sets AXP2101 COMMON_CONFIG
(0x10) bit 0, following [XPowers shutdown](https://github.com/lewisxhe/XPowersLib/blob/master/src/XPowersAXP2101.hpp).
Hold the upper-left PMU POWER button for about one second, then release, to
power on, as described in the [Ultra hardware guide](https://wiki.lilygo.cc/products/t-watch-series/t-watch-ultra/).
A short tap or the lower BOOT button does not power on from PMU shutdown.
Physical power-on remains a hardware check; host tests cover gesture and drain guards.

USB `TWATCH_UI` adds `key_edges`, `key_single`, `key_double`, `key_gap_us`,
`power_stage` and `power_error`. Power stages: 0 idle, 1 double-click detected,
2 draining, 3 request refused, 4 drain fault, 5 PMU command, 6 PMU returned.
These are RAM counters with no periodic flash writes. A surviving USB session
can distinguish a missed click from guarded shutdown refusal or PMU failure.

### Upper-left display sleep key

The UI owner polls the AXP2101 short-press latch with an 80 ms minimum interval,
including while the panel sleeps. Slow frames can defer polling; the PMU retains
the event. It enables only register 0x41 bit 3 and acknowledges only
register 0x49 bit 3, following the [XPowers AXP2101 implementation](https://github.com/lewisxhe/XPowersLib/blob/master/src/XPowersAXP2101.hpp).
Startup discards the old short-press latch. Unacknowledged reads never synthesize
a press; other IRQ status and long-press/recovery settings are preserved.

A short click sleeps the panel immediately or wakes the current screen. Explicit
sleep overrides USB keep-awake. Touch and the lower-left button also wake without
navigating; wrist raise is suppressed for 1.5 seconds after manual sleep. USB
`TWATCH_UI` exposes `pmu_key` and `pmu_key_errors`; wake source 4 is this PMU key.
Physical key latency, wrist behavior and endurance still require hardware checks.

### Battery history

The display owner samples AXP2101 percentage every 30 seconds independently of
rendering or panel sleep. Opening Battery takes a fresh reading and refreshes
it every five seconds. The UI owner checks battery presence, enables the
fuel gauge and cell-voltage ADC, and reads the PMU's percentage and voltage.
The owner checks the diagnostic channel selector in REG34[7:6] and REG36[6].
An active override can feed every ADC slot from USB, starving the battery
gauge. The owner clears the override, preserves the power-off sampling mode
and waits until the next poll to use the cell conversion. It reports the
chip's own percentage for a present cell with a valid voltage. An unavailable
reading shows `--%`. The `battery_pmu` recovery count records confirmed ADC
scan repairs.

A PSRAM-only ring retains 1,441 minute records: the
active minute and 24 hours of completed minutes. Allocation failure leaves the
app usable with `History unavailable`; it does not consume internal radio/DMA RAM.
There are no periodic flash writes. Reboot clears history and restores the 1h
chart scale. After 24 hours, the chart shows the latest selected period.

Each minute retains its most recent gauge sample. Invalid reads remain unknown;
columns never interpolate across missing gauge intervals. Display-on microseconds
are integrated from successful panel hide/reveal transitions, including retained
panel state during a slow render. Each chart has 30 aligned segments: 2/12/24/48
minutes at the 1/6/12/24-hour scales. Battery columns show the last valid sampled
percentage in a segment, and display bars show accumulated on-time against that
segment's full duration. Before-boot intervals remain empty. A selected window
edge inside a minute prorates that minute's display time; totals have minute
resolution rather than independent subsecond measurement accuracy. USB power is
shown as power presence, without claiming battery charging current or discharge
rate. This is gauge and panel-use history, not energy or lifetime qualification.

RAM-only `TWATCH_UI` Battery fields report `app` (4 = Battery), `battery_history`
(allocation available), `battery_pct`, `battery_mv`, `battery_pmu` (status1 / status2 / module enable / ADC enable / gauge reset / raw percentage / recovery count), `battery_samples`, `battery_sample_us`,
`battery_at_us`, `battery_hours`, `battery_columns`, `battery_awake_us` and
`battery_observed_us`. The USB summary refreshes at 1 Hz on external power, including during
panel sleep. On battery the UI continues recording gauge samples and panel-on
time. Opening the Battery app computes the selected window directly. `ui page 4` opens Battery through the existing authenticated
display-only page command; scale changes use the touchscreen. These fields let
a finite capture distinguish gauge sampling from display-on accumulation.

Large presentation models, ephemerides, damage bookkeeping and the current
model live in a bounded PSRAM-only UI workspace. The Battery ring contains its
own reusable chart summary in PSRAM; rendering and diagnostics share this
single-owner scratch instead of returning a chart-sized value on the task
stack. Each of 30 columns uses bounded 32-bit microsecond counters (maximum
48 minutes per column), with 64-bit period totals. Static size assertions bound
both allocations. `ui_psram_bytes`, `battery_psram_bytes` and
`ui_stack_min_bytes` expose allocation sizes and the observed UI stack low-water
mark. Allocation failure never borrows internal DMA/radio memory. Native stack
receipts and host fixtures are preparation; installed stability remains a
separate check.

`ui_startup_failure` records the failed startup step. Values 1–6 indicate
workspace, framebuffer, panel initialization, panel sleep, display power lock
and touch task creation, respectively. Zero means no startup step was recorded.

Check the retained native compiler stack receipts before a Battery hardware run:

```sh
python3 firmware/twatch/tools/ui_memory_check.py \
  --build artifacts/watch-build-01 --out artifacts/watch-ui-memory-01
```

The direct-call budget includes the worker, render path and summary, reserving
1,536 bytes of the unchanged 6,144-byte UI stack for helpers/library work. It
does not measure actual high-water or prove a particular crash cause; compare
`ui_stack_min_bytes` during the separately authorized installed run.

### Timing history

Two existing owners share a bounded 64-sample PSRAM mailbox. Each normal clock
publication supplies independent, current receiver fits and the selected clock
path. The UI drains it on its existing wake schedule, including in panel sleep.
There are no history timers, radio probes, GNSS requests or periodic flash
writes. A compile-time 184 KiB PSRAM ceiling covers history and display
scratch together. The enrolled ESP32-S3 build uses 177,552 bytes there and
4,624 bytes for the mailbox. Failed allocation leaves an explicit unavailable screen.

BLE recording opens at the first selected BLE PLL lock with a fresh RMS below
200 ns. A reading of exactly 200 ns still waits. Later excursions are recorded. LoRa fit recording opens
independently five minutes after the first authenticated full META. A fit must
have been scored after warm-up. Opening either gate allows delivery accounting
for that radio. After BLE locks, confirmed fallback counts even during LoRa
warm-up. Both gates reset at boot.

A 1,441-minute ring keeps the peak, latest value, sum and count of distinct
observed fits for each radio. The 30 columns group whole minutes and include
the minute in progress. Peak and Mean headers summarize the displayed period.
Current reads each radio's live publication deadline on every render. Tap
either chart to change both. A tie in BLE path duration uses the most recent
tied path. The selected dual clock counts LoRa ticks up to its actual permission
expiry. History differences consecutive fresh counter snapshots and excludes gaps
between expired publications. Profiles without that counter require adjacent
fresh LoRa selections. Six ten-second duration counters per minute retain
fallback coverage. Amber height rounds the elapsed fraction to the nearest fifth
of a pixel column's time span. The duration includes subpixel events. Up to 16
distinct BLE parents are retained by identity within the history horizon.
Unidentified or excess parent time is included in **Other BLE**.

The display computes a summary only while a history screen is visible, on range
change or after five seconds. USB display commands `ui page 5` and `ui page 6`
open the overview and source detail. `TWATCH_UI th` reports consumed publications,
dropped mailbox entries, last displayed BLE and LoRa peak ns, BLE and LoRa time
in ms, and named parent count, separated by slashes. A missing peak is 4294967295.
The `th_gate` pair reports BLE started (0/1) and LoRa waiting/warming/ready (0/1/2).
`th_first_ble_ns` retains the opening fit for this boot.
The last five `th` fields describe the last displayed range. They can lag when
another app is open or the panel sleeps.

### Touch capture during rendering

A separate CST9217 owner samples at 10 ms while awake and 40 ms while asleep,
using the ESP-IDF serialized I2C master bus. It compresses each gesture into its
first/last coordinates and captures up to eight completed gestures while the UI
draws. Screen-context changes and stale gestures are discarded; wake consumes
the first gesture. Bus failure does not synthesize a tap. Shutdown waits for both
the UI and touch owners within the original drain deadline. USB status reports
`touch_samples`, `touch_errors`, `touch_drops`, `touch_gap_us`, `touch_stack`,
`touch_strokes` and `touch_actions`; these counters are RAM-only.

Touch wake is signalled on initial contact and notifies the UI task immediately;
it does not wait for release or the idle polling interval. The context changes
on wake, consuming the rest of that gesture. A fresh clock/data frame is still
flushed before the panel is revealed. RAM-only `wake_us`, `wake_render_us`,
`wake_flush_us`, and `wake_source` diagnostics record the last successful wake
(source 0 startup/other, 1 touch, 2 recognized button click, 3 wrist raise).
`wake_us` starts at software detection, not an independently measured physical
contact; it excludes sensor/controller detection latency.
