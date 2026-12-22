# Example 02 · A FreeRTOS receiver for existing applications

**Implementation and qualification plan.** [Example 02](README.md) now
includes the direct and RC1/RC2 paths, standalone export, one worker and
one disciplined software clock. The leaf can ask an idle rooted relay to
start serving it. It never serves children. A generic image is an offline
candidate until measured on its actual controller, board and workload.

The current implementation uses an uninterrupted eight-second training
window, stricter than the proposed 90% usability sampler below. Any missed
deadline ends continuous eligibility. Automatic selection uses a short
survey and a hop penalty, then stays on the working parent. Delivery history,
proactive mobile handoff and deeper paths remain future work. BLE admission runs in the host
context. The worker owns packet verification, pairing, fit and delivery.
The production goals below describe both the implemented core and the
remaining checks.

## What an application gets

Keep [the current calls](components/ptob_rx/ptob_rx.h) for start, host sync/reset,
read, status and asynchronous stop. Use the **AUTO mesh preset** for automatic
direct/relay selection, one-hop preference among relays, continuous periodic
reception, Refined fitting and no wall-clock writes. Also support relay-only
selection and a maximum depth. Never compile a mesh ID into the image.

Add one task-context read, `ptob_rx_read(&sample)`, that returns a coherent
snapshot. Include UTC ns, sample tick, clock generation, parent and root IDs,
depth, rate ppb, cumulative correction age, earliest expiry, tracking state
and known/unknown uncertainty. The precision read fails unless the PLL is
trained, the stream has settled and every permission is live. Keep functional
UTC via `ptob_rx_now_ns()` distinct from a precision guarantee. Neither API
returns stale UTC. Use a local monotonic clock for scheduling across generations.

Package the shared clock arithmetic and port sources inside the component
with one public header, build file, dependency pins and a minimal app. Build
that app in an empty project in CI. No sibling checkout, demo UI, registry,
private keys or operational board source should be required for offline checks.
Provide a resource checklist and a machine-readable build report with selected
features, timer ownership, SDK compatibility and measured size deltas.

## Ownership and timekeeping

| Owner | Responsibilities |
| --- | --- |
| Application | Own the BLE host, reset callbacks, address policy, sleep policy and credentials. Grant scanner access, one temporary connection, one periodic sync, GATT registration and a timer. |
| BLE port | Serialize stack calls on its host context. Capture the original radio event, event number, channel and capture generation. Copy bounded records. Never wait on the worker or use callback arrival as phase. |
| FreeRTOS worker | Authenticate, manage parent and deadlines, match pairs, fit and publish. Use static storage, a fixed queue and wake on input or the earliest deadline. |
| Portable C core | Accept timestamped events and explicit current time. Return actions and clock snapshots. No RTOS, SDK, wall-clock, GPIO or heap dependencies. |

Start with the existing six-report queue, eight capture slots and 4 KiB worker
stack as measurement baselines. Convert stack units per FreeRTOS port. Bound
discovery work separately so it cannot starve timing. Drop and count excess
records. A missing or ambiguous association cannot train. Reserve an independent
stop/reset signal. Tag queued operations and completions at creation so late
callbacks cannot adopt a reused handle.

Check BLE resource conflicts before starting. If another feature owns the
scanner, accept forwarded discovery records through the app's arbiter or return
busy. Never quietly change a shared random address, disconnect unrelated peers
or restart the host. Require explicit address ownership for the current JOIN
port. Unwind partial timer allocation in reverse order. On stop, invalidate
reads immediately, cancel owned procedures and wait for their exact completions
under one **2 s** drain deadline. Terminate a sync that succeeds during
cancellation. On timeout report a fault and keep disputed resources unavailable.
Support restart only after verified release, with a new generation.

Use three distinct times.

1. **Radio capture** supplies phase. Use the same free-running counter for
   capture and reads. Extend wraps under a monotonic guard. Check the counter
   during silence before half-wrap, reject ambiguous wraps and retire the
   generation on sleep discontinuity, rate change, reset or stalled counter.
   Keep the S3 controller hash, live dispatch checks and bracket limits in
   [the port](components/ptob_rx/receive_stamp.c). A new controller needs
   its own tested adapter. The 80 MHz latch still has a 500 ns descriptor grid.
2. **Boot uptime** owns retries, parent history, leases and supervision.
   Recheck deadlines at dequeue, commit and every read, even if the worker
   stalls. A FreeRTOS wake-up or a counter restart cannot extend a deadline.
3. **Model activation** happens after the follow-up passes validation. Preserve
   the prediction effective at the original capture for causal scoring. Fit
   outside the publication lock. Inside a short serialized commit, sample a
   fresh tick, recheck scope and expiry, project the old delivered value and
   the new target to that tick, then change rate and slew from the old value.
   Never install a correction retroactively. Test preemption between fit and
   commit with concurrent readers. Reject regressions within a generation.

Reuse [integer clock arithmetic](../components/ref_clock/ref_clock.h).
For the mesh preset adopt the [T096 receiver fit](../../../t096/src/rc_boundary.c)
with symmetric pairs of observations, actual elapsed intervals across dropped
frames and an independent endpoint sanity check. Require at least four
observations spanning 500 ms. Compare against the existing endpoint estimator
on identical traces. Scale from the port's actual tick frequency and convert
the oscillator error to the software clock's rate convention. Check both
signs with known drift. Refuse corrections outside the actuator's range.
For a small phase residual, spread the correction over one second. A jump
beyond the profile's continuity threshold withdraws precision and starts a
new generation. Test the T096 1 µs threshold against S3 descriptor noise
before selecting it. A missing rate fit cannot confer lock.
Leave the hardware oscillator and RTOS tick untouched. Physical trim needs a
separately characterized actuator and exclusive ownership. Keep POSIX discipline
optional and single-writer. Default to zero path calibration.

## Requesting a relay

1. **Discover locally.** Use G1 only for a direct GM. Authenticate each
   connectable SID 13 relay capability with the M1 mesh ID in that report. Require a rooted, loop-free path with
   distinct identities and no self hop. Accept an idle rooted offer even when
   its publishing bit is clear. Prefer sustained usable delivery over RSSI.
2. **Request service.** Connect to the selected relay, read its authenticated
   capability and check the path again. Send a normal RQ7 REQUEST (operation
   zero) with both identities and boots, a fresh challenge, nonce, increasing
   sequence, requested lease and offered path. Read and verify the matching
   response on that connection. A slot rescan is a different operation.
3. **Handle PENDING.** Disconnect, keep the candidate for a bounded retry
   and use a fresh challenge next time. PENDING can start demand. It grants
   no time and never resets acquisition or extends the previous lease.
4. **Handle READY.** Check the publication floor, path, root time interval,
   exchange age, source expiry and granted lease. Disconnect and synchronize
   to that parent's SID 12 train. Verify RC7 path MAC, origin proof, train,
   publication, capture epoch, event and channel. Require fresh mapped
   corrections before publishing. A changed path requires fresh admission.
5. **Renew or recover.** Renew in place while periodic reception continues.
   Preserve replay history and the last physical correction on agreeing
   renewal. On loss, stop publishing at the first failed gate. After bounded
   recovery, drain and choose another eligible parent. A mesh, boot, root,
   train, path, credential or capture-context change retires the old generation,
   pending pairs and fit. Require fresh authenticated admission.

For optional mobile handoff, protect acquisition and short recovery windows.
Follow the [T096 automatic selection rules](../../../../docs/t096/build.md#recovery-after-a-gm-change)
for a healthy relay. Require eight seconds of repeated authenticated GM
observations and a matching locator at least as strong as the relay and
at least −70 dBm. Finish any current control operation first. Keep failed
parent cooldowns on uptime. A single strong advertisement cannot force churn.

Support [RC7 version 7/profile 5](../../../t096/protocol/rc_dynamic.h),
coarse revision 8 for RC1/RC2. Validate the 148-byte capability, 216-byte
control record and 190-byte timing record. A relay correction carries
parent TX nanoseconds and inherited age. The direct GR3 decoder uses 16 MHz
ticks. Normalize only after each wire path passes its own checks.

## Relay-only cold start

The [shared T096 and HT1 publisher](../../../t096/src/rc_dynamic_transport.inc)
sends one 185-byte connectable SID 13 advertisement. Verify the complete
layout below. Use the nonzero M1 mesh ID with the enrolled key and epoch
to check the [group MAC](../../../t096/protocol/group_auth.c) on the
capability in this same report. A cold leaf needs no prior GM contact.

| SID 13 bytes | Contents |
| --- | --- |
| 0–20 | Existing flags and 128-bit service UUID |
| 21–170 | Existing AD length and type followed by the 148-byte RQ7 capability |
| 171–184 | `0d ff ff ff 4d 31` followed by the current nonzero mesh ID, eight bytes little endian |

Reject offers with missing, duplicate, malformed or mismatched fields.
A GM locator and a previous relay report cannot supply missing context.
A verified offer can trigger a connection. Recheck the connected path,
challenge, nonce, lease and publication floor. PENDING grants no clock.
Require fresh authenticated admission and fresh physical pairs on every
new scope. Measure discovery latency, missed periodic events and RF duty
with an idle and an active relay before qualifying this change.

## Timers and correction age

**Settled tracking accepts cumulative age strictly below 375 ms.** At
375 ms precision expires. Charge inherited age once plus elapsed time from
the original local RX to the read, including follow-up and queue delay.
Round fractional microseconds up. With 200 ms already spent upstream, the
receiver has less than 175 ms left. Keep the 250 ms direct pair lookup
window separate from the lifetime of an already mapped correction.

| Timer | Proposed Example 02 behavior |
| --- | --- |
| Acquisition | Require age below 250 ms for direct and RC2, below 300 ms behind exactly one admitted RC7 relay. |
| Training | Require eight seconds of uninterrupted trained tracking in one scope and eight complete one-second samples averaging at least 90% usable time. Only a new mapped original can promote the clock. |
| Tracking | Use the strict 375 ms ceiling while settled. A newer eligible correction takes effect immediately. Loss of tracking, failed usability, withdrawal, an authenticated empty relay report or expiry resets extended eligibility. |
| Source and lease | Clip every read to the earliest applicable signed original/carrier expiry, causal freshness bound, lease, session and model deadline. Renewals, headers, duplicates, reads and local hold never restart correction age. |
| Direct JOIN5 | Retain the example's 20 s refresh, 5 s failed-refresh retry and 75 s freshness ceiling. JOIN supplies a replay bound. Only physical pairs earn clock permission. |
| Relay RQ7 | Request up to 360 s. Renew halfway through the actual grant. Allow 4 s for cold connection, 12 s for warm connection and 2 s for the connected exchange. Cap both renewal stages at the old lease. Allow for the publisher's 625 ms wait inside the exchange. |
| Recovery | Use jittered backoff and two ordinary relay starts per rolling minute spaced by 20 s. Reserve one extra cold start per minute at least 10 s after the last. A 15 s lack of physical progress during eligible reception can trigger BLE recovery. Silence, repeated PENDING and retries never grant additional time. |

See [T096 and HT1 stream qualification](../../../../docs/t096/diagnostics.md)
and [admission timing](../../../t096/include/rc_admission_policy.h).
Display grace and deep-path estimates cannot qualify a precision read.

## Tuning and release sequence

- **CPU and RAM.** Compile only the selected 2, 12 or 32 history slots.
  Start with 12 at 20 MHz. Keep the two-point teaching mode functional-only.
  Measure before reducing fit frequency. Keep every
  authentication, pairing and expiry check. A skipped fit cannot renew a map.
- **Radio.** Start with continuous periodic sync and stop broad scanning on
  lock. Budget discovery windows, surveys and retries independently. Test
  reduced tracking only on ports that can preserve original/follow-up pairs.
  In a 32-event fixture carrying only the previous correction, all events
  yield 31 pairs, alternate events yield zero and two on/two off yield eight.
  Reproduce this case before enabling savings. Report measured RF-on time.
- **Precision.** Compare the 80 MHz descriptor port and, separately, a
  [physical-edge adapter](../05_w12_precision_receiver/README.md). Keep
  calibration specific to the measured path and retain unknown physical bounds.

First preserve direct behavior in a clean copy build. Next add the relay
exchange and matching against independent vectors and the public codec.
Then run fault injection and the [bench protocol](validation/README.md)
per route and preset. Compare CPU time, wakeups, stack margin, flash,
internal RAM, queue high-water, radio-on time, time to lock and longest
outage with the same app without PToB.

The [age regression](validation/age_policy.c) runs in
`tools/check_02.py`. It takes the trained PLL and usability verdict as inputs.
Test the actual sampler and timer port separately. Exercise repeated PENDING,
lease rollover, delayed corrections, path changes, counter wrap, queue floods,
host reset, cancellation races and failed cleanup. Require zero expired reads,
backward steps within a generation, leaked owners or unbounded waits. Before
production use, propose a 72-hour loaded soak per supported route and 1,000
loss/recovery cycles. Record every failure and unavailable interval. Score
independent PPS separately from software stability. No hardware qualification
is claimed.

Copyright (c) 2026 Jonathan Yantis. [MIT](../LICENSE).
