# Pi gateway dashboard product

<!-- impeccable:product-schema 1 -->

## Platform

web

## Stack

Confirmed: lightweight Python service with plain HTML, CSS and JavaScript,
served by the Raspberry Pi 5. No frontend build runtime is required on the Pi.

## Users

The gateway developer compares the BLE and Ethernet timing paths remotely,
including from a phone. The developer also needs the M-HAT and clock-chain
diagnostics when either path loses timing.

## Product Purpose

Lead with the difference between the PToB-disciplined system clock and a
GPS-sourced Ethernet PHC on the same Pi. Show both paths' readiness, paired run
progress and the measured populations. Keep receiver diagnostics easy to find.

## Operating Context

Regular Raspberry Pi 5 with Particle M-HAT and B504e. GPIO16 receives PPS via
module D2/RTS. NTP supplies coarse UTC. The direct hardware-timestamped Ethernet
link is a bench path. Wi-Fi carries management traffic. The user chose private
Tailscale access for the PToB gateway.

## Capabilities and Constraints

Live status must come from the installed device and carry observation age.
Receiver admission, PPS edges, selected chrony source, NTP replies and PTP
transport are separate observations. Unknown accuracy must remain unknown.
The nRF runs an experimental authenticated periodic-advertising leaf;
it exports admitted timing and hardware-scheduled PPS when its clock offer is valid. Wi-Fi PTP uses
software timing and an application-specific timescale. The Ethernet comparison
uses a hardware PHC and retains its own clock ownership. Opening the dashboard
is read-only.

## Brand Commitments

PToB. Clear technical English, explicit units and candid evidence limits.

## Evidence on Hand

Private device receipts, chrony output, PPS counters, verified nRF startup and
bounded Wi-Fi NTP/PTP wire tests exist locally. They contain device identifiers
and raw lab observations and must not be copied into tracked UI fixtures.
No independent UTC or sub-microsecond output qualification exists for this port.

## Product Principles

- Lead with the actual timing path and the first unavailable stage.
- Separate liveness, selection and measured accuracy.
- Preserve unavailable and stale data rather than filling it with plausible values.
- Keep diagnostics readable and exports useful without exposing credentials.

## Timing Investigation

One-second paired snapshots characterize clock agreement, PTP servo behavior,
receiver fit and integer-nanosecond GPIO PPS observations. The operator can
inspect samples, switch windows and export the complete run. Missing data,
context changes and counts remain visible. Collection runs independently of
the browser.
