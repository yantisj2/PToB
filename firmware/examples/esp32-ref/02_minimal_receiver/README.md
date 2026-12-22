# 02 · Minimal BLE time receiver

Add a software-disciplined UTC clock to an ESP32-S3 application with one
static FreeRTOS worker and the application's NimBLE host. The demo uses
automatic selection, Refined fitting and an application-owned wall clock.
It follows current T096 and HT1 transmitters and can request service from
an idle rooted RC1 or RC2 relay. It never publishes timing. The W12 adds a display and button.

This is an offline development candidate. [Design and remaining qualification](production-plan.md)
and [validation](validation/README.md) describe the limits.

## Where the time comes from

1. **Discover the mesh.** Enroll the group PSK and key epoch. The receiver
   discovers the mesh ID on air. In AUTO and RELAY_ONLY modes, a single
   rooted RC1 or RC2 relay advertising M1 is sufficient to start from an
   empty receiver. The relay still needs a live upstream timing path.
2. **Direct admission.** Open one short GATT connection and run
   JOIN5. The authenticated reply binds a coarse UTC sample and the source's
   boot, epoch and train to a fresh receiver nonce. A cold receiver has no
   trusted date with which to distinguish a new broadcast from a recording.
   The round trip bounds the age of the startup sample. Disconnect before
   following the periodic train.
3. **Relay admission.** In a complete SID 13 advertisement, M1 supplies
   a candidate mesh ID for verifying the RQ7 revision 8 capability in
   that same report. No GM reception, prior connection or saved mesh ID
   is required. The hint alone cannot select a parent or supply time.
   The receiver checks the advertised and connected
   paths, requests a lease and disconnects on PENDING. READY opens the
   authenticated path. The first UTC offset comes from the signed root
   origin. RC7 profile 5 supplies the parent TX time and inherited age.
   Renewal starts halfway through the grant while periodic sync continues.
4. **Track the broadcast.** A direct GM sends a GR3 advertisement and later identifies
   the precise transmit event in a follow-up. The S3 saves the receive
   timestamp and channel from the controller. The worker checks both MACs
   and pairs the original and follow-up by publication, event and channel.
   Those pairs supply the observations that steer the clock.

**Transmitter requirements.** Direct GM reception uses G1 discovery,
JOIN5 and GR3. Every relay offer must include the RQ7 capability and
[M1 mesh ID](production-plan.md#relay-only-cold-start) together in one
185-byte SID 13 report. The receiver ignores incomplete offers even if
it can see a GM or has previously authenticated the same relay. The two
discovery paths never share a mesh ID cache.

For direct service the receiver checks signed expiry against elapsed monotonic time from JOIN
and checks each pair against the latest accepted event. The short JOIN grant
must be live when the session opens. It supplies coarse time for replay checks.
Fresh GR3 pairs can arrive later and earn their own signed clock permission.
The receiver tries a short background JOIN after 20 seconds to refresh its
coarse UTC sample while broadcast tracking continues. A successful refresh
preserves the fit, replay watermark and current signed clock deadline. Failed
refreshes retry after five seconds. After 75 seconds without a fresh
authenticated sample, or when the source context changes, the receiver retires
the current scope and reacquires. It withdraws UTC as soon as signed clock
permission expires.

A replay inside a live freshness window remains possible. A group PSK
authenticates group membership, and each holder can produce a valid group MAC.
Applications should test `ptob_rx_now_ns()` on each use. The USB console
provides status for an optional host UTC shadow comparison.
[PToB protocol contracts](../../../../protocol/README.md) ·
[T096 replay limits](../../../../docs/t096/gm7-implementation.md#wire-diagnostics-and-replay-limits) ·
[S3 timestamp notes](../docs/esp32s3-port.md).

## Copy it into an application

Use the public ESP-IDF v5.5.5 pin in [dependencies.lock.json](../dependencies.lock.json).
The S3 adapter checks the controller archive and live dispatch slots. The
example's [sdkconfig.defaults](sdkconfig.defaults) shows the BLE 5 extended
scan and periodic sync settings, one connection and one sync slot, and the
required CPU0 host and controller placement at 240 MHz. JOIN uses both GATT
roles and a 247-byte preferred ATT MTU. The demo uses the high-resolution
system timer for POSIX time during a boot. For an existing app, merge those
requirements with your settings. ESP-IDF's periodic-advertising option also
enables its sync declarations on this pin. Example 02 never starts an advertiser.
Keep the counter and controller awake and at their checked rates during reception.

From the repository root, set `APP` to an existing project. Export to a
fresh directory. The exporter includes the timer, clock, pins and notices.
No enrollment or board binding is included.

```sh
python3 firmware/examples/esp32-ref/tools/export_02.py --out "$APP/components/ptob_rx"
```

Merge the required settings from `sdkconfig.example` and add
`PRIV_REQUIRES ptob_rx` to your application's component registration.
Call `ptob_rx_start()` after NimBLE initialization and before starting its
host task. Chain `ptob_rx_host_sync()` and `ptob_rx_host_reset()` from your
existing sync and reset callbacks. Reserve the scanner, one connection slot,
and one periodic sync for the component. It registers the JOIN service and
sets the controller's static random address for the discovered mesh. Apps
that also own any of these resources need to coordinate their BLE lifetimes.

```c
#include "ptob_rx.h"
#include <string.h>

/* After NimBLE initialization and before the host task starts. */
PtobRxConfig receiver = {
    .key_epoch = group_key_epoch,
    .route = PTOB_AUTO,
    .allow_address_change = true,  // Reserve the random address first.
    .scan_percent = 50,
};
memcpy(receiver.key, group_key, sizeof receiver.key);
if (!ptob_rx_start(&receiver)) return; /* Report setup failure in your app. */

/* From application code after the existing NimBLE host starts. */
PtobRxStatus sample;
if (ptob_rx_read(&sample)) {
    use_utc(sample.utc_ns);
}
```

After stopping, wait for `PTOB_STOPPED` before reassigning the BLE and
counter resources. To resume on the same live host, call `ptob_rx_resume()`
from its CPU0 context after the verified stop. Host reset or failed cleanup
requires a fresh boot. An existing scanner can defer discovery. The application
must release it before the receiver can establish periodic sync.

Choose `PTOB_DIRECT` (GM only), `PTOB_AUTO` or
`PTOB_RELAY_ONLY`. Set `max_depth=1` to exclude RC2. All modes require
ownership of the random address for fresh admission. Mesh modes require the
explicit flag above. `scan_percent` controls discovery only. Tracking keeps
every periodic event. The receiver scores discovery by RSSI with an 8 dB
penalty per hop and keeps a live parent through renewal.

**Two read contracts.** `ptob_rx_now_ns()` returns functional UTC while
the authenticated clock is current. `ptob_rx_read()` additionally requires
a trained fit, eight seconds of continuous tracking and cumulative age
strictly below 375 ms. Acquisition uses 250 ms for direct and RC2 and
300 ms for RC1. Missing that deadline resets training. Basic supplies
functional time only. Check the generation after reacquisition. A settled
fit has no independent error bound. The rate and phase steer a software
clock. Physical oscillator trim and the RTOS tick remain untouched.

Set `discipline_posix` only when this worker is the sole writer of the wall
clock. `step_on_first_lock` permits one initial `settimeofday()`. Subsequent
corrections use paced `adjtime()` with measured read brackets. Time expiry
cancels a correction the worker still owns. Use `ptob_rx_now_ns()` for the
counter-based clock or `gettimeofday()` for application wall time in whole
microseconds. Check receiver validity before treating wall time as fresh.
[ESP-IDF system time](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32s3/api-reference/system/system_time.html).

The demo starts with zero phase correction. Calibration applies only on direct paths. An application with an independent
PPS calibration can set `phase_source_id` to the measured grandmaster's ID and
`phase_adjust_ns` to the signed correction before starting the receiver. A
positive correction advances delivered UTC. The accepted range is ±50,000 ns.
Measure the correction for the local receiver and RF path, then freeze it before
testing a fresh window. It applies to the published clock for that source after
the packet checks and fit. [Calibrate and score against PPS](validation/README.md).

## Choose a profile

All three profiles use the same worker and public API. Select `PTOB_TIER`
in CMake for a copied component or `--tier` for the standalone demo.

| Profile | CMake | Change | Acceptance target |
| --- | --- | --- | --- |
| Basic | `0` | 20 MHz GPTimer, 20 µs receive bracket ceiling, two-point history, functional only | POSIX clock under 100 µs |
| Refined | `1` | Same timer, 12 µs receive bracket ceiling, 12-point centered rate fit and phase averaging | POSIX clock under 10 µs |
| Fine descriptor | `2` | 80 MHz MCPWM software capture latch, 32-point fit covering up to four seconds | Counter-based clock under 1 µs |

Fine descriptor keeps 12.5 ns local counter ticks and uses the controller's
500 ns receive timestamp grid. The longer fit tolerates sparse anchor pairs.
When the signed clock deadline expires, the receiver withdraws UTC while it
listens for fresh pairs. The receiver waits up to five seconds for its first
pair and up to five seconds from the most recent accepted pair while tracking.
The fit can reuse recent points on that train, and the replay watermark
survives the outage. Two fresh pairs restore publication. A source or counter
change retires the whole fit. A relay has a 15-second physical progress
supervisor after its first pair. These recovery windows grant no time.
[Fine bench gate](validation/README.md).

The worker has a 4 KiB static stack, a six-report handoff and bounded sample
history. The S3 adapter retains up to eight reports. Host memory, controller
memory, radio duty and active CPU time are separate costs. The W12 demo only
sends OLED pixels when its framebuffer changes.

## Build the W12 demo

Use the collection's builder from the repository root. The inputs below refer
to owner-only files under ignored `artifacts/`. The builder uses the operational
enrollment's `psk` and `key_epoch`. It discovers the mesh on air. Use the
already verified factory W12 binding and shared display registry.

```sh
python3 firmware/examples/esp32-ref/tools/build_02.py \
  --idf "$IDF_PATH" --tools "$IDF_TOOLS_PATH" \
  --enrollment artifacts/local/enrollment.json \
  --board w12 --device-config artifacts/local/w12.json \
  --registry artifacts/local/registry.json \
  --tier basic --out artifacts/esp32-ref-02-basic
```

For the USB-only demo use `--board generic` and omit `--device-config`.
Use `--w12-lora-present` only on a W12 with the reviewed LR2021 rails.
The output is `target/esp32_ref_02.bin` with an offline build receipt. The
native builder uses the shared retention lifecycle. For a future bench test,
verify the exact W12, current T096 or HT1 transmitter profile, recovery image and
ownership with the lab operator. [Hardware validation](validation/README.md).

## Read the OLED

These images come from the firmware's 128 × 64 framebuffer at 4× scale.
The time and counters are illustrative. Panel colors are approximate.

| Waiting | Clock | Info | Time lost | Power-off |
| :---: | :---: | :---: | :---: | :---: |
| <img src="images/w12-waiting.png" width="256" alt="Waiting for BLE time. UTC is unavailable."> | <img src="images/w12-clock.png" width="256" alt="Valid UTC, T096 GM source, and system clock owned by BLE."> | <img src="images/w12-info.png" width="256" alt="Info shows timing pairs, rate, misses and queue drops. RF error is unknown."> | <img src="images/w12-lost.png" width="256" alt="Time lost. UTC is unavailable while the receiver reacquires the GM."> | <img src="images/w12-off.png" width="256" alt="Power off. Release the button while the receiver drains."> |

The receiver starts on power-up. The OLED holds **WAITING** through discovery,
JOIN and the first timing pairs. If valid UTC drops out, it shows **TIME LOST**
until the clock recovers. `status` over USB shows the radio stage, source and
power state. Compare `refresh_attempts` with `refreshes` to see how often the
receiver tries a refresh and how often it succeeds. `stop` drains the receiver
and leaves USB available.

Tap the button to switch between Clock and Info while time is valid.
The clock shows UTC from the receiver's model and names the immediate parent. **SYSTEM CLOCK BLE** means the
demo has taken ownership of the POSIX wall clock. Info shows accepted pairs,
rate in parts per billion, originals aged out of the pending table, and worker
queue drops. An RF accuracy measurement needs an independent reference.

Hold the button for four seconds, then release it. The W12 waits for the BLE,
worker and timer owners to stop within the original two-second deadline, then
turns off its OLED and enters deep sleep after a stable release. A later press
wakes it. A drain or sleep error stays on **OFF FAILED** with USB status.
The standalone W12 demo owns the full NimBLE host. The copyable task releases
only its own receiver resources.

## Read the code in this order

1. [ptob_rx.h](components/ptob_rx/ptob_rx.h) gives the small application API.
2. [receiver_clock.c](components/ptob_rx/receiver_clock.c) shows the pair lookup,
   bounded rate estimate and gradual phase steering.
3. [ptob_rx.c](components/ptob_rx/ptob_rx.c) owns the worker, source lifetime and
   optional wall-clock discipline.
4. [relay_wire.c](components/ptob_rx/relay_wire.c) handles relay capability,
   request, reply and RC7 timing. [tracking.c](components/ptob_rx/tracking.c)
   enforces acquisition and settled correction ages.
   [direct_wire.c](components/ptob_rx/direct_wire.c) reads JOIN5 and GR3.
   [join_nimble.c](components/ptob_rx/join_nimble.c) owns each short connection
   from request through disconnect. [rx_nimble.c](components/ptob_rx/rx_nimble.c)
   starts periodic tracking and schedules background refresh and reacquisition.
   [receive_stamp.c](components/ptob_rx/receive_stamp.c) isolates the ISR hook.
5. [screen.c](main/screen.c) is the W12 renderer. [main.c](main/main.c) wires
   the standalone demo, USB and button together.

Run the deterministic host checks from the repository root. The same command
regenerates and compares the README images.

```sh
python3 firmware/examples/esp32-ref/tools/check_02.py --sanitize --verify-images \
  --out artifacts/esp32-ref-02-review
```

Copyright (c) 2026 Jonathan Yantis. [MIT](../LICENSE).
