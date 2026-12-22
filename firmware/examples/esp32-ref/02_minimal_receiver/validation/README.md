# Bench validation for Example 02

Run the ordinary offline check from the repository root. Add the optional
public TinyCrypt checkout from the T096 dependencies to exercise the actual
T096 wire codec in both directions. Only this interoperability test needs it.

```sh
python3 firmware/examples/esp32-ref/tools/check_02.py --sanitize --verify-images \
  --tinycrypt artifacts/deps/modules/crypto/tinycrypt/lib --soak-hours 72 \
  --out artifacts/esp32-ref-02-interop
```

Use fresh output. The accelerated run feeds decoded synthetic direct, RC1
and RC2 observations at both counter rates. It tests wrapped event numbers,
drift of both signs, follow-up latency, same-scope renewals and publication
continuity. The separate host-owner fixture supplies fake controller completions,
including a successful sync during cancellation and a missing completion.
Both AUTO and RELAY_ONLY start without a cached mesh or visible GM.
The optional codec test runs the shared T096/HT1 advertisement builder
with a fake Zephyr data setter. It checks RC1 and RC2 discovery, every
truncation and single-bit mutation of the 185-byte report, mismatched
credentials, two mesh IDs sharing a key, PENDING, READY and RC7 tracking.
It uses synthetic identities and TinyCrypt. These tests cannot
measure controller scheduling, wall time, stack headroom or RF behavior.

The host test and the offline native build check parsing, scope and model
arithmetic, compilation, image inspection and renderer output. Hardware
accuracy, radio duty, sleep current and physical button behavior need fresh
measurements. This directory keeps the bench protocol outside the copyable
receiver. Keep real captures, enrollment and lab logs under ignored local
artifacts.

Use the separately authorized exact W12 and a verified recovery image.
Identify the already serving T096 or HT1 GM and verify its installed GR3 profile
without disrupting its service. Use the lab's bounded app-only write,
application readback and protected-prefix comparison. Keep its install record
separate from the test data.

For a relay-only bench run, isolate the leaf from G1 and GM timing while
keeping the relay upstream healthy. Start with no saved context. Test an
idle and a publishing relay at each supported depth. Confirm the leaf
selects the expected relay, PENDING gives no time, and READY plus matched
pairs yields UTC. The offline host test also requires rejection of offers
missing M1 even with fresh G1 in range. Test a mesh change and verify new admission
before the first new clock generation.

Cold-start the receiver without a USB console and watch it reach UTC from the
serving T096 or HT1. With USB connected, use `status` to observe the source, UTC and
validity. A host UTC reading can be recorded separately for a rough shadow
comparison. Record the host clock's uncertainty and USB observation latency
with that comparison. Use independent PPS for precision scoring.

Run a status-only stability check through repeated JOIN refreshes. Record the
build, sample interval, GM, `refresh_attempts`, `refreshes` and every unavailable
reading. If a refresh stalls, record whether the receiver reacquires after
the 75-second limit. Status samples measure availability at their sampling
interval. Use an independent PPS capture for phase error.

Where the lab can isolate the receiver's RF path without changing the GM,
verify loss and reacquisition with USB disconnected. Exercise `stop` and
verify that radio and counter owners drain within the two-second deadline.
Repeat cold start and recovery for each profile before measuring steady-state
precision.

Measure against a separate, qualified PPS reference. Record reference and
electrical uncertainty and confirm the actual W12 route before use. For Basic
and Refined, bracket POSIX reads around captured PPS and report that aperture.
For Fine, compare the high-resolution model at independently captured PPS
edges. A physical output has its own endpoint and validation. Where a path
correction is needed, first measure signed clock error in a training window
with independent PPS. The negated median is one simple fixed correction. Bind
it to the receiver, grandmaster and measured setup. Freeze it before a disjoint
validation window and retain the raw and corrected results with their own
denominators. Keep UTC and relative results separate.

For each profile record 600 consecutive PPS opportunities at idle and under
representative app load. Gate on at least 99% valid coverage and the profile's
99th-percentile absolute error target. For Fine, start scoring at the first
PPS after 120 seconds of continuous valid training on one authenticated scope.
Set an acquisition deadline and report a failure to reach that warmup. Keep
cold-start and reacquisition measurements separately. Report signed bias, RMS,
P99, maximum, misses and longest outage. If receiver or witness evidence is
missing, retain the denominator.

Compare with the same app without the receiver. Record incremental flash,
internal RAM, stack high-water, CPU time, acquisition latency and measured
radio-on time where available. Test shorter listen windows only after the
continuous baseline passes. Choose the smallest configuration that still
passes the timing and coverage gates.

Copyright (c) 2026 Jonathan Yantis. [MIT](../../LICENSE).
