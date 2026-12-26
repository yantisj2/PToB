# CoreS3-SE build and installation boundary

Copyright (c) 2026 Jonathan Yantis. MIT.

Native builds [clean compiler output and retain the latest two image bundles](../firmware-storage.md)
per device/profile, with installed/recovery pins preserved.

Read [the target README](../../firmware/corese/README.md). Version 0.1.36 provides
the live client; the earlier UI preparation build remains an offline design tool.

## Dependencies and offline checks

Use ESP-IDFv5.5.5 at `b774170ff46c393eeb5e495ea37936038d3f4f4f`, with Xtensa
GCC14.2.0 `esp-14.2.0_20260121`, as in [N30](../n30/build.md). Public acquisition:

```sh
python3 firmware/n30/tools/dependencies.py --dest artifacts/corese-sdk/esp-idf
export IDF_TOOLS_PATH="$PWD/artifacts/corese-sdk/tools"
artifacts/corese-sdk/esp-idf/install.sh esp32s3
. artifacts/corese-sdk/esp-idf/export.sh
python firmware/corese/tools/dependencies.py --dest artifacts/corese-deps
python3 firmware/corese/tools/preview.py --out artifacts/corese-preview
python3 firmware/corese/tools/tests.py --out artifacts/corese-tests --sdk artifacts/corese-sdk/esp-idf --dependencies artifacts/corese-deps
IDF_PATH="$PWD/artifacts/corese-sdk/esp-idf" python3 firmware/w12/tools/g1_host_tests.py --out artifacts/shared-g1-tests
IDF_PATH="$PWD/artifacts/corese-sdk/esp-idf" python3 firmware/corese/tools/recovery_tests.py --out artifacts/corese-recovery-tests --objects artifacts/shared-g1-tests
python3 firmware/corese/tools/precision_tests.py --sdk artifacts/corese-sdk/esp-idf --out artifacts/corese-precision-owner
python3 registry/test_registry.py
```

The recovery test uses only the two TinyCrypt objects from the shared G1
host checks. It rebuilds the codecs with the pinned receiver headers.

M5GFX0.2.28 and M5Unified0.2.11 are pinned by
[dependencies.lock.json](../../firmware/corese/dependencies.lock.json).
The build checks the clean SDK, controller/private timer ABI and raw MCPWM ABI.
It disables component-manager downloads. No sibling private checkout is needed.

## Common P1 receiver

The [P1 builder](../../firmware/common/provisioning/README.md) selects the
corrected clock and parent selector from the revision pinned by
`P1_TIMING_REF` before applying the instrument shadow hooks. Run the
`precision_tests.py` command above with `--p1-timing` and a fresh output
directory to exercise this receiver, including RC7 permission and parent
expiry. The separate enrolled live client retains its original receiver.

## Live client build

Use ignored, owner-only deployment inputs. For an update, use the enrolled
trust key recorded for the installed device. The enrollment has exactly
`group_id` (16 lowercase hex digits), `key_epoch` (nonzero uint32), and `psk`
(32 bytes as hex). A CoreSE device input has exactly `board=m5stack_cores3_se`,
`factory_mac`, `device_id` (0000 plus the factory MAC without colons), `label`
and an unused `legacy_wire_id` (1–254). The shared registry must have that exact
ID with the same alias and `target=corese`. Preserve existing rows and UUIDs.
Never select a USB destination by display alias.

Enrollment supplies the trusted PSK. The receiver starts with no selected
group and learns the group ID and epoch from a local G1 locator with a keyed
canonical address or a fully authenticated GM7 announcement. Timing requires a
fresh nonce-bound JOIN. An owned ACL or periodic sync, including the standby
sync, defers a context change until bounded cleanup completes. Use `--standard-ble` for
PToB 1.0 reception through RC4. Omit it to include the separate RC9 service.

```sh
python firmware/corese/tools/live_build.py --standard-ble \
  --idf artifacts/corese-sdk/esp-idf \
  --dependencies artifacts/corese-deps \
  --out artifacts/corese-client \
  --enrollment artifacts/local/corese-enrollment.json \
  --device artifacts/local/corese-device.json \
  --registry artifacts/local/registry.json
```

The live build runs offline. Its receipt records the CoreSE board-support
revision and the shared W12 receiver revision
`27d8d92051a0562852fa62822bb8e50cd4c9c799`. It hashes the selected source
closure, generated target overlays, SDK controller, effective config and local
compiler inputs. The app is `target/ptob_corese.bin`. The inspector checks the
runtime build identity, PSRAM/client settings and linked radio scope.

The current receiver uses the T-Watch's advisory periodic-sync owner and
authenticated qualification to survey the active GM and up to three alternate
RC1/RC2 relays. Normal admission supports RC1–RC4. The active timing owner
keeps its original permission and cleanup deadlines. A standby sample can
trigger a fresh admission and controlled handoff. Fine timing still requires
authenticated reports matched to physical reception by the primary owner.
A healthy direct GM remains selected. A receiver following a relay starts its
first periodic survey after 30 seconds and subsequent surveys at 60-second
intervals. The shared loss and renewal paths handle shorter outages. The
`standby` field in `mesh diag` reports owner, surveys, qualified GM, qualified
relay, preference requests and completed handoffs, in that order.

Authenticated GM7 successor messages use the same receiver owner. Passive
management windows at 41–55 ms and 85–113 ms in each 250 ms UTC frame require
a recent physical timing capture. They carry diagnostic reports with their
original freshness and independently reported HOT readiness.

The [changelog](../../firmware/corese/CHANGELOG.md) keeps earlier receiver
revisions and backports with their original versions.

The fixed fine route drives otherwise unused GPIO6/7 with internal controller
signals. Confirm a bare CoreS3-SE with both pads free before enabling it. Never
substitute N30 GPIO4/5 or a board calibration. Graphics are in 8MiB quad PSRAM;
CPU0 retains the timing/BLE owner, CPU1 owns LCD and touch.

## Exact-device installation

The [manufacturer specifications](https://docs.m5stack.com/en/core/CoreS3-SE)
and [schematic](https://m5stack-doc.oss-cn-shenzhen.aliyuncs.com/498/Sch_M5_CoreS3_SE_v1.0.pdf)
identify16MiB flash,8MiB quad PSRAM, ILI9342C LCD and FT6336U touch. Public M5Stack
factory recovery is linked from that product page. Verify the downloaded recovery
image digest and partition compatibility before relying on it. No device backup
is implied or required for an authorized factory-first installation.

Before a write: verify VID/PID/USB serial and factory ROM MAC, exclusive ownership,
security state, flash size and actual partition metadata. A factory app is halted
by ROM reset; an installed PToB app must first finish its bounded maintenance drain.
Use an app-only writer restricted to the selected slot, preserving any bytes past
the final new-app byte within its last erased sector. Verify the complete actual
new application by readback, compare the protected prefix, and compare that tail.
Never run the broad `idf.py flash` recipe for an app-only installation: it includes
bootloader, partition and OTA metadata writes.

After boot, verify nonce/boot/source/build-bound complete CRC console responses,
PSRAM/display/touch initialization, current source and fine-counter health. Capture
`mesh diag` to verify independently advancing GM7 ANN/STATUS/ROLE/GNSS
receive counters, actual epoch birth/term, HOT readiness, HDOP known/value and
exact selected root/timing incarnation/mesh epoch, along with original expiry.
Producer advertisement counters alone do not establish client RF reception.
Capture
the current screen from the actual completed LCD framebuffer, and all nine
presentations with `ui render 0` through `ui render 8` using the on-device live
model and production renderer, without changing the visible screen. These
offscreen renders are explicitly identified as `ONDEVICE_LIVE_MODEL_RENDER`;
`ui snap` identifies `COMPLETED_LCD_FRAME`. Neither is optical readback. The bounded
presentation commands are `ui page 0` through `ui page 10`, `ui snap`, and
`ui capture` (read frozen metadata), and `ui pixels OFFSET`; they use fresh maintenance tickets and do not change timing
source, radio permission or model lifetime. Pixel chunks carry a frozen snapshot
ID and CRC. Page1 is the normal PToB instrument; page0 is the launcher.

Keep identities, keys, raw logs, enrolled firmware images and acceptance receipts ignored. Record
which transports and states were actually observed. Software tests of RC9 gates
or synthetic HOT/path fixtures do not establish live RC9 or failover acceptance.
Absolute UTC/RF endpoint accuracy requires separate independent measurement.

## Shadow/TZ overlay and review previews

The shared receiver handles coarse TZ wire ordering. The explicitly pinned
helpers in `firmware/corese/tools/precision_sources.json` serve rate-only
shadow evaluation. The build receipt records their source hashes and optional
thermal-field adaptations.

`preview.py` produces `shadow-review.png`, `diagnostics-sheet.png`, individual
clock/TZ/error-state PNGs and `preview.json` with source hashes and synthetic
fixture provenance. These are production-renderer mockups for review.

Console `ui page 8` / `ui render 8` selects/renders Shadow; existing pages0–7
retain their numbers. `shadow diag` returns the shadow population, quantiles,
run/gap/duration fields and TZ ID, signed offset, original deadline and counters
inside the existing bounded CRC response. It grants no source permission.

Pages9/10 select or render Reference Watch/Epoch Counter; pages0–8 retain their
identities. `ui watch` returns the published model's fractional time, selected
GNSS observation start/original deadline, reported flags/SV, HOT selection and
self-report timestamps, sampled hold fields and signed epoch birth/founder/age
inside the same nonce/boot/build/CRC boundary. It changes no source permission.

CoreSE0.1.28 allocates the complete bounded shadow workspace in PSRAM before
receiver admission. Its internal static allocation is one pointer; the NimBLE
host stack carries neither the history nor quantile scratch arrays. Allocation
failure refuses receiver initialization rather than falling back to internal RAM.

The 500 ms presentation grace uses the last physical-delivery deadline.
Console `readout` reports current/visible/duration-ms. The `cached_frames` and
`readout_drops` counters describe the display separately from receiver FOLLOW.

CoreSE0.1.33 records
`LTR553_RAW_1X100MS_BRIGHT_FLOOR150_PMIC_READBACK_V2`. The CPU1 display
owner probes only sensor address0x23, verifies its ID/configuration and polls with
bounded public-driver I2C operations. Backlight changes use M5GFX and verify the
AXP2101 enable/voltage registers; no direct clock/radio-owner work is added.
`ui light` is a bounded CRC diagnostic. The brightness commands are
`ui brightness auto` and `ui brightness N`, where32<=N<=255. No persistent setting
or new dependency is required. AUTO uses150–255; explicit manual settings may
use32–255. Ambient counts are uncalibrated; native framebuffer
captures cannot validate physical brightness. Verify actual sensor availability,
physical dark/bright response and receiver health on each installed unit.
