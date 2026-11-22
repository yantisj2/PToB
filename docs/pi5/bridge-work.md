# Pi timing bridge: next experiments

Copyright (c) 2026 Jonathan Yantis. MIT.

Start from the [Pi target](../../gateways/pi5/README.md) and its
[setup guide](setup.md). The complete measured M-HAT/GPIO baseline, including
all tails, is in the [selected results](../../evidence/pi5/2026-11-02/README.md).

## USB-connected T096 RC and SOF

The [Linux shadow observer](../../gateways/pi5/usb/README.md) records the USB
timing stream from a verified **T096 in RC mode** alongside the existing
M-HAT/GPIO timing path. The remaining work is to establish the correspondence
between device and host events and measure physical phase uncertainty. See the
[USB wire contract](../../clients/macos/usb/README.md) and the
[independent association proposal](usb-integer-association-witness.md).

1. Inventory the exact T096, installed RC/source-stream image, USB topology and
   recovery identity. Preserve source root/boot/epoch, frame/counter epochs,
   map generation and original admission/expiry. Keep credentials private.
2. Use the shadow observer to capture device SOF counters and frame identities
   with stock xHCI read brackets. Retain submission and completion bounds.
   Validate the corresponding host events with an independent observation of
   USB SOF.
3. Train causally: predict an observation using only the preceding fit before
   adding that observation. Withdraw on source/counter reset, ambiguous frame,
   expired map, disconnect or suspend/resume. Log invalid and warmup samples.
4. Compare a prescribed same-cohort window with the GPIO baseline using all
   pulses/observations, bias, RMS, centered SD, P99, maximum, tail counts and
   availability. Record observation rate, observer CPU load, host controller,
   hubs, clock ownership and thermal/power conditions. Do not pool unlike
   causal residuals, GPIO timestamps and chrony estimates into one RMS.
5. Introduce chrony input only after validating the shadow mapping, naming its
   source explicitly and defining an intentional switch from GPIO. Chrony
   remains the sole system-clock writer. Use an independent physical reference
   before making an output or UTC accuracy claim.

The [USB/SOF research ledger](usb-sof-research.md) records the stock Linux APIs
and the remaining host association and bias terms. Linux USB/SOF remains a
shadow input while the M-HAT PPS path supplies chrony.

## RP1 PIO PPS capture

The [PIO shadow capture](../../gateways/pi5/pio/README.md) timestamps the
existing GPIO16 PPS in the RP1 clock domain and maps it to the system clock
through host markers. Direct FIFO markers report a half-register-round-trip
association floor under a locally affine clock model, not a complete bound on
mapped-edge error. The directional PCIe split and mapping stability remain
open. The [pilot evidence](../../evidence/pi5/2026-11-21-pio/README.md) records
recurring system-clock oscillation with and without capture and a correlation
with late chrony PPS processing. These short windows do not establish a general
cause or long-run stability.

1. The gateway template uses `poll 2`, which showed no burst in 8.2 hours on
   the development gateway, including twelve wraps inferred from update
   spacing. That night every NTP server also reported time shifted by 5 and
   then 10 seconds and chrony followed them over the PPS; decide how the
   gateway should bound network time before serving it. Confirm `poll 2` over
   at least two full cycles with a passive observer before long runs, since a
   burst would dominate any system-clock series.
   Then run one fixed 24-hour window with the stock configuration. Keep every pulse, gap and tail. Follow with separately named
   idle, CPU-load, I/O-load, thermal-step and RP1 L1 populations.
2. Add the `noselect` chrony `SOCK` source in its own authorized window and
   compare its samples with `PTOB` for the same pulses. Chrony remains the sole
   system-clock writer and GPIO remains selected.
3. Measure the link split. A marker pin driven by the BCM2712 itself, such as
   the debug UART's transmit line re-muxed as a GPIO and jumpered to a header
   pin, never crosses PCIe and could calibrate the direct marker. It needs a
   wire, the serial console and care with a register the kernel also writes.
4. Check on the device whether the Ethernet timestamp clock and the PIO clock
   share one RP1 oscillator. If they do, PIO capture could act as the PPS input
   the native PHC lacks. This is unverified.
5. Capture a second PPS, such as a GNSS receiver's, on another state machine.
   Their difference is measured in the PIO domain with no host-clock mapping.
6. Use an independent physical reference before any accuracy claim. Scatter
   against the disciplined system clock is not accuracy.

## Ethernet output and reverse direction

First connect a suitable independent Ethernet peer to the existing forward
server. Record actual native PHC capabilities, UTC/TAI interpretation, L2/E2E
domain 24 configuration, timestamp modes, path/cable asymmetry and reference
uncertainty. Verify remote NTP/PTP delivery, then timing under idle/load and
planned source/link loss and recovery. A healthy wrapper or small user-space
PHC midpoint is insufficient for an accuracy claim.

For proposed external-PTP → PToB operation, an external PTP receiver would own
the PHC and a separately designed bridge would associate it with an nRF timer.
The present M-HAT image is RC-only. GM ingress/publication and a valid bridge
still require implementation. The native Pi PHC exposes no EXTTS/PEROUT pins;
a verified timing NIC with physical I/O or a measured USB/SOF bridge would be
needed. Preserve source provenance, timescales, admission and expiry, prevent
feedback to the originating domain, and drain clock owners before mode changes.

## Open quality boundary

The GPIO baseline passed its finite continuity criteria, while microsecond
tails remain. Their initiating cause is unresolved. New instrumentation and
filter/servo trials must be separate populations with the original configuration
as control. Preserve real spikes rather than removing them from reported data.
Use independent edge capture and bounded IRQ/clock-slew observation to distinguish
physical output error from host capture and feedback. Filtered estimates can
improve a servo's noise rejection without establishing physical accuracy.
