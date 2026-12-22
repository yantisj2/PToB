# M-HAT firmware changelog

Copyright (c) 2026 Jonathan Yantis. MIT.

## 0.7.7-bridge — 2026-12-15

Use a 140 ms marker interval with the matching Pi supervisor during
commissioned service. Passive monitoring stays at 200 ms. Shorten the
115200 baud header UART reply with a self-contained `mh7` array and
keep named fields on USB. Report peak source loop and renewal times.
The 300 ms map lifetime and fresh HOT confirmation requirement still apply.

## 0.7.6-bridge — 2026-12-15

Keep the wired source map and its original expiry through HOT takeover.
Fractional markers cannot discipline an inherited whole-second PPS clock.
Keep the preferred nominee's dwell across a STATUS expiry of less than
two seconds. Require renewed HOT confirmation before yielding.

## 0.7.5-bridge — 2026-12-15

Pass the selected unit name to the GM service after configuration. Report
the last retained controlled exit as boot, reason and detail. Reasons 1–7
represent startup, invalid map, source epoch, permit expiry, capture fault,
service error and service closure. This best-effort RAM record can be lost
across reset. It grants no permissions.

## 0.7.4-bridge — 2026-12-15

Add the signed GM03 standby join, live leader and HOT telemetry, shared
registry unit names and fallback priority 254. GM01 and GM02 retain the
quiet-mesh gate. The bridge still boots passive and expires each marker
independently.

## 0.7.3-bridge — 2026-12-15

Damp the first 2 µs of each external-clock phase innovation over one
second and apply the excess over one nominal marker interval. Preserve
publication continuity, source expiry and the 50 µs innovation limit.
The Pi can apply an optional fixed adjustment to the outgoing marker
labels using its private hardware binding.

## 0.7.2-bridge — 2026-12-15

The commissioned bridge accepts a distinct signed continuous-session
request. The existing ten-minute permit, passive boot, incumbent check,
fresh wired map and source epoch fences remain in force. Telemetry
identifies the lifetime so the Pi can enforce a short renewable window.

## 0.6.5 — 2026-12-15

Restore the ordinary passive acquisition scan after losing a periodic
train. Record the requested scan window in transport diagnostics. Preserve
the admission and retry budgets, eight-window RF qualification, 300 ms
live age and two-second local PPS deadline.

## 0.6.4 — 2026-12-14

Freeze a local UTC coordinate for the pin when the source envelope ends
during an existing hold. Preserve the original accumulated age deadline,
session, capture, scope and revocation fences. Count these compares
separately. Live lock and PTP admission never use the local estimate.

## 0.6.3 — 2026-12-14

Separate local pin continuity from the rolling RF quality veto after initial
qualification. Accept fresh, continuous, same-session updates for an existing
local projection while the RF score recovers. Preserve all live receiver
and network gates. Count rises armed during local recovery separately.
Defer JSON formatting while the planner is in the 40 ms high-cadence
window and has yet to arm the next pulse.

## 0.6.2 — 2026-12-14

Keep the 300 ms live correction gate and allow a local PPS estimate during
an age-only gap. Bound both edges to the same settled map, original authority
and two seconds of accumulated correction age. Report hold entries,
hold-assisted compares, age and expiry independently of live lock. Synthetic
tests exercise stale startup, source and session expiry, scope changes,
inherited age, timer wrap and the final permitted pulse.

## 0.6.1 — 2026-12-14

Require a steady finish to RF acquisition and use hysteresis on the rolling
quality gate. Keep all instantaneous clock, path and expiry checks. Increase
controller receive buffers to twelve, drain USB on a separate thread and add
per-boot missing-compare, cancellation and settling diagnostics. Synthetic
tests cover acquisition, dips, interrupted listening, missed slots and recovery.

## 0.6.0 — 2026-12-14

Use the current shared RC receiver with a board-specific 300 ms correction-age
ceiling and 250 ms shadow. Check projected freshness through pulse completion,
poll more frequently near the arm window, and expose planner counters.
Neither version establishes physical performance or UTC accuracy.

## 0.5.5 — 2026-11-02

Fix the PPS planner rejecting an otherwise admitted imminent pulse when the
one-second search endpoint lies beyond the projected source lease. Search for
the target or the first invalid tick, then retain the existing valid-crossing,
minimum-lead and complete-pulse expiry checks. No admission horizon is extended.

Production-projection tests reproduce the valid-rise/valid-fall case and reject
expired rising edges and pulses whose falling edge would outlive permission.
These are offline checks; hardware installation, availability and timing
qualification require separate evidence.
