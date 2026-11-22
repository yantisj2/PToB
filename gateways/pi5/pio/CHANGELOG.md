# PIO shadow development changelog

Copyright (c) 2026 Jonathan Yantis. MIT.

## 2026-11-22

- Publish the development pilots and the chrony poll-timing observations as a
  [selected evidence collection](../../../evidence/pi5/2026-11-21-pio/README.md)
  with an offline verifier that replays each capture through this analyser.
  Under `poll 2` no burst appeared in 8.2 hours, including a 5.3-hour
  overnight window with nine inferred wraps of the timing cycle.
- Add the valid pilot results to the README. The collection and these
  results are approved for publication; only the raw inputs stay private.
- Record a network time shift on the development gateway: every NTP server
  sampled reported time off by 5 and then 10 seconds, and chrony followed
  them over the PPS. The cause is not identified.

## 2026-11-21

- Add a streaming input-only RP1 PIO reader for long captures. It keeps the
  hardware-exercised 22-word program, tolerates the 32-bit counter wrap, records
  unanswered and late marker replies instead of stopping, and ends on a stop
  signal with complete terminal accounting.
- Record a tighter marker bracket that closes when the delivering firmware call
  returns, beside the original wide bracket. No selected hardware bracket
  measurements are published here.
- Add label extension from marker host times, a marker-only PIO to
  `CLOCK_MONOTONIC_RAW` to `CLOCK_REALTIME` mapping with causal and centred
  estimates, and the half-bracket identifiability limit on every estimate.
- Add replay with matched denominators, all tails, block scatter, Allan,
  modified Allan, time deviation, MTIE and an hourly table. Gaps stay gaps.
- Add an opt-in full-sample chrony `SOCK` feed for a `noselect` shadow source,
  a guarded attached pilot and a fixed-lifetime detached run with resumable
  fetch. The initial offline-only revision preceded the private pilots below.
  No selected pilot data or accuracy qualification is published here.
- Add offline unit tests and a native virtual-time model check.
- Search the kernel tree's raw user headers after libc's when compiling on the
  target; the first attached pilot attempt stopped at compile, before any PIO
  access. Add `--rt-marks` after a pilot taken while chrony was converging
  showed the realtime step's sensitivity to clock slewing. These attempts are
  distinct from the initial offline model checks.
- Treat a kernel interval that spans withdrawn pulses as a gap. The kernel
  sequence counts assertions, so a 900-second pilot with two source dropouts
  had counted two 100-second intervals as kernel period samples.
- Make direct FIFO markers the primary marker kind after a private prototype
  and a validation pilot on the development gateway. The reader maps the PIO
  FIFO window through `/dev/mem`, runs a staged probe, checks every direct
  reply through the firmware and falls back to firmware markers if the probe
  fails. One marker in ten stays a firmware marker for comparison.
- Label markers by kind, never mix kinds in one map, reject a direct reply
  that disagrees with host time without moving the counter anchor, and report
  where a firmware marker's event falls inside its own request.
- Extend the offline model with direct host FIFO access, a failed probe and a
  slow reply.
- Record an unresolved observation: chrony's own log shows the system clock
  oscillating by microseconds during the validation pilot and calm before and
  after, while the pulse train stayed steady in the PIO series. Other captures
  the same day were calm throughout, and one episode occurred with no capture
  running. Capture's contribution is not established.
- Follow up with short off/on windows and a passive observer of chronyd's
  sample timing. Private pilot notes report oscillation with no capture running
  and a correlation with late PPS processing. The shipped gateway template
  uses `poll 2` as a provisional mitigation. These short observations do not
  establish causality, long-run stability or independent accuracy.
