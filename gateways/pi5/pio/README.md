# RP1 PIO PPS shadow capture

Copyright (c) 2026 Jonathan Yantis. MIT.

Experimental tools that timestamp the Pi gateway's existing PPS input with the
Raspberry Pi 5's RP1 PIO block instead of a Linux GPIO interrupt, and relate
that count to the system clock. They observe GPIO16 alongside the unchanged
[M-HAT/GPIO chrony path](../README.md). They never set a clock, and nothing
here has been qualified on hardware.

Read the [Pi setup](../../../docs/pi5/setup.md),
[timing notes](../../../docs/pi5/timing.md) and
[clock ownership guide](../../../docs/pi5/clock-chain.md) first. Capture
operates the enrolled Pi and needs separately authorized exact-device scope.
Replay and every check below run offline.

## What is measured

| Series | Clock | Contains |
| --- | --- | --- |
| `pio` | Free-running RP1 clock, 40 ns ticks | Pulse source and RP1 oscillator; no host clock |
| `kernel` | Disciplined system clock | GPIO interrupt latency and chrony's own slewing |
| `mapped` | Disciplined system clock | PIO edge carried across by host markers |

The three series observe one physical input through different paths. None is an
independent reference, and they are never pooled into one figure.

Two state machines share a 22-word input-only program and one synchronous
enable. One pushes its counter when GPIO16 rises. The other pushes the same
counter when the host writes a token: a **marker**. The host reads its clocks
around each marker, so it knows the marker's time only to within that bracket.
A fit through marker midpoints maps PIO cycles to `CLOCK_MONOTONIC_RAW`, and
the adjacent clock reads carry that to `CLOCK_REALTIME`.

**Direct markers** are the primary kind. The host stores the token into the
query machine's TX FIFO register and loads the reply from its RX FIFO register
through `/dev/mem`, so the bracket holds two register accesses across the PCIe
link and no firmware call. **Firmware markers** go through the `rp1-pio`
driver's firmware interface and have a bracket several times wider. They are
the fallback, and in direct mode one marker in ten is a firmware marker so the
two kinds can be compared on the same capture.

## Pilot results

Five development pilots on one gateway, 90 to 900 seconds each, with no
independent reference. The
[evidence collection](../../../evidence/pi5/2026-11-21-pio/README.md) holds
every capture, the chrony tables and a verifier for each figure below.

| Quantity | Result | Population |
| --- | --- | --- |
| PIO period scatter | 48–54 ns | Median of 60 s blocks; 3 captures, 14 blocks |
| Interrupt period scatter | 520 ns | Median of 60 s blocks; the one long capture taken while chrony was calm |
| Direct marker bracket | 1.23–1.31 µs, so ±0.58 µs | 3 captures, 960 direct markers |
| Firmware marker bracket | 9.3–9.4 µs, so ±4.4 µs | 5 captures |
| Interrupt later than PIO edge | 6.1–6.5 µs | 3 direct-marker captures |
| Edges lost in the FIFO, markers rejected | 0 | 1277 pulses, 5 captures |

These are scatter and bracket figures, not accuracy. The interrupt series is
on the system clock, so two captures that overlapped a chrony burst show
interrupt scatter of 10–15 µs; that is chrony moving the clock. The limits
below apply to every row.

## Limits that matter

- **Scatter is not accuracy.** The marker path's asymmetry is unknown. Each
  report gives a half bracket as an association floor under a locally affine
  clock model. It is neither a complete mapped-edge error bound nor a
  confidence interval; clock nonlinearity and mapping error remain separate.
- **A direct marker is bracketed, not calibrated.** Its bracket is about one
  register round trip, and the split between the two directions of the link is
  unknown. A small bracket alone cannot establish the mapped clock's accuracy;
  an independent path is needed to measure that split.
- **A PPS refclock cannot veto wrong network time.** It supplies phase only.
  When every NTP server the development gateway sampled reported time shifted
  by 5 and then 10 seconds, chrony followed them and rejected the PPS.
  Capture then records a clock that is wrong by whole seconds.
- **Direct markers need root, `/dev/mem` and a kernel that allows mapping
  device memory.** A staged probe confirms through the firmware that a host
  store reaches the FIFO and a host load pops it. If it fails, the capture
  falls back to firmware markers and says so. Every direct reply is checked
  through the firmware afterwards; one that disagrees with host time is
  dropped and fails the quality gate.
- **A firmware marker's midpoint is biased.** Its `put` bracket ends when the
  call that delivers the token returns and its `wide` bracket after the reply
  is fetched. The token is consumed early in the call, so both midpoints read
  late. The replay's cross-check reports where the event falls. Marker kinds
  are never mixed in one map; report each as its own population.
- **Check chrony over the capture interval.** On the development gateway the
  system clock oscillated by microseconds for a few minutes in every twenty or
  so, with or without a capture running. With `poll 0 dpoll 0`, chronyd's
  once-a-second read of the PPS drifts later within the second; the bursts
  begin once it processes each pulse most of a second late and end when the
  read wraps past the pulse, which also skips one sample. A capture started in
  the calm part of that cycle left chrony calm. The gateway configuration now
  uses `poll 2`, which showed no burst in 8.2 hours on that gateway, with
  no update beyond 1.9 µs; its wraps there are inferred from update spacing.
  With `poll 0` the bursts reached 24–26 µs. Compare chrony's
  `tracking.log` with the capture interval before using the system-clock
  series; the `pio` series does not depend on it. The
  [pilot evidence](../../../evidence/pi5/2026-11-21-pio/README.md) holds the
  captures and chrony tables.
- **A slewing system clock blurs the mapped series.** `CLOCK_REALTIME` is read
  from a line through the nearest markers. While chrony is converging and
  changing its rate every second, that line is wrong by microseconds, in the
  `mapped` series only. `--rt-marks 2` follows the clock more closely at the
  cost of read noise. Judge capture precision from the `pio` series, and
  compare `mapped` with `kernel` only once chrony has settled.
- **The counter wraps every 171.8 s.** Labels are extended from marker host
  times. A reader silent for more than 100 s leaves its queued edges unplaced,
  and they are counted, not guessed.
- **The RP1 clock is uncalibrated.** PIO periods carry its rate offset and
  wander. Use the 60-second block and Allan figures for short-term scatter.
- **Seconds are correlated.** Repeated pulses are not independent trials.

## Offline verification

From the repository root:

```sh
python3 -B -m unittest gateways.pi5.pio.test_pio -v
python3 -B gateways/pi5/pio/native_tests.py --out artifacts/pi5/pio-native-check
```

The unit tests use the standard library and synthetic clocks. They cover the
program's instruction model across the counter wrap, label extension, marker
bias, missing pulses, stability arithmetic, the chrony sample layout and the
capture runner. The native runner compiles `reader.c` with `cc` against a
virtual-time model in `tests/` and writes a receipt to a new directory under
ignored `artifacts/`. It builds a second copy with UBSan; pass
`--sanitizer address,undefined` where AddressSanitizer starts normally. The
model's latencies and rates are invented. Passing shows the bookkeeping is
right, not how a Pi behaves.

## Capture

Each capture has a new lowercase name; the Pi refuses to reuse one. Reports go
to unused paths in an existing directory under ignored `artifacts/`.

```sh
mkdir -p artifacts/pi5/pio
python3 gateways/pi5/pio/shadow.py pilot --name pilot-01 --seconds 120 \
  --out artifacts/pi5/pio/pilot-01.json
python3 gateways/pi5/pio/shadow.py start --name day-01 --seconds 86400 \
  --out artifacts/pi5/pio/day-01.start.json
python3 gateways/pi5/pio/shadow.py status --name day-01 \
  --out artifacts/pi5/pio/day-01.status-01.json
python3 gateways/pi5/pio/shadow.py fetch --name day-01 \
  --out artifacts/pi5/pio/day-01.jsonl
```

`pilot` stays attached for at most 900 seconds and replays its result. `start`
launches one transient systemd unit with a fixed lifetime and returns. `fetch`
resumes into a `.part` file and renames it only when the target's digest
matches. `stop` ends a run early with its terminal accounting intact.
`--markers mailbox` captures with firmware markers only.

The guarded call verifies the enrolled Pi model, factory serial, image and SSH
host pin. Preflight then requires the reviewed kernel, the requested RP1 L1
state, no other PIO holder or diagnostic probe, GPIO16 already an input, the
PPS interrupt on CPU 3, a 200 MHz PIO clock and a complete admitted source.
For direct markers it takes the FIFO window's address from the kernel's own
resource list and refuses anything but one 32-byte `pio` resource. A fault on
a register access would stop a kernel that does not reboot on panic, so the
receipt records that setting.
The reader claims two state machines and performs no GPIO mux, direction, pull
or output operation. Its only register writes outside the driver are marker
tokens to the query machine's TX FIFO. It loads no module and changes no
clock, IRQ, PPS driver, chrony configuration or firmware. Closing the device
releases its state machines. A cleanup record compares GPIO, clocks, L1, governor, IRQ placement
and chrony's configuration before and after.

A source change or PPS withdrawal does not stop a long run. Each second's
eligibility and an opaque source digest are recorded, and replay reports the
eligible pulses as a separate population. Keep failed and partial captures. Do
not extend a window or select a favourable one.

## Replay

```sh
python3 gateways/pi5/pio/shadow.py analyse --capture artifacts/pi5/pio/day-01.jsonl \
  --out artifacts/pi5/pio/day-01.report.json --csv artifacts/pi5/pio/day-01.pulses.csv
```

The report gives every denominator, period and phase populations with all
tails, 60-second block scatter, overlapping Allan, modified Allan and time
deviation, MTIE for the system-clock series, marker brackets and an hourly
table. It names the marker kind that mapped the edges. `--markers` selects
one; `auto` prefers direct markers when the capture has any. Missing pulses are gaps. They are never interpolated and never counted
as period samples. The CSV has one row per PIO edge; a blank cell is unknown.

## Chrony shadow source

`--chrony-sock PATH` sends each causally mapped edge to an existing chrony
`SOCK` refclock. See [the example](chrony-pio-shadow.conf.example). Adding that
line restarts the clock owner and is a separate authorized change; these tools
never edit chrony's configuration. With `noselect`, chrony logs the PIO samples
beside the live `PTOB` source and does not use them. Samples are full,
non-pulse samples: chrony 4.6 negates the offset of a pulse-form SOCK sample.
The whole second comes from the system clock, and a sample more than 100 ms
from a second is withheld.

Promotion to a selected source needs a measured link split or an independent
physical reference, an intentional switch from GPIO, and confirmation on more
than one unit and night that chrony's `poll 2` setting stays stable as its
sample timing drifts. See the
[bridge plan](../../../docs/pi5/bridge-work.md#rp1-pio-pps-capture).

The reader includes the target's installed `misc/rp1_pio_if.h`; no kernel
header is copied here. See [notices](../NOTICE.md) and
[provenance](source-provenance.json).
