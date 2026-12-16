# RP1 PIO PPS shadow capture

Copyright (c) 2026 Jonathan Yantis. MIT.

Experimental tools that timestamp an existing PPS input in the Raspberry Pi
5's RP1 PIO block alongside the Linux GPIO interrupt. The M-HAT gateway uses
GPIO16 and the [standalone GPS reference](../gnss/README.md) uses GPIO6.
Capture leaves the selected chrony reference in place. The observer measures
period scatter and supports comparison with the host clock through markers.
Its timing is uncalibrated against UTC.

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
enable. One pushes its counter when the selected PPS input rises. The other pushes the same
counter when the host writes a token: a **marker**. The host reads its clocks
around each marker, so it knows the marker's time only to within that bracket.
A fit through marker midpoints maps PIO cycles to `CLOCK_MONOTONIC_RAW`, and
the adjacent clock reads carry that to `CLOCK_REALTIME`.

**Direct markers** are available on the M-HAT gateway. The host stores the token into the
query machine's TX FIFO register and loads the reply from its RX FIFO register
through `/dev/mem`, so the bracket holds two register accesses across the PCIe
link and no firmware call. **Firmware markers** go through the `rp1-pio`
driver's firmware interface and have a bracket several times wider. They are
the fallback, and in direct mode one marker in ten is a firmware marker so the
two kinds can be compared on the same capture. The GPS profile uses firmware
markers exclusively.

## Rapid shadow sessions

The paired observer runs from a workstation with the two existing, separately
enrolled Pi profiles. It requires authorization for both devices. Each Pi
retains its installed clock owners. The active reader uses GPIO6 on the GPS
Pi or GPIO16 on the M-HAT Pi, mailbox markers and read-only timestamps from
the Ethernet PHC identified by sysfs and the running transfer guard. No
timestamp mode, PTP role or clock setting is requested. By default the
observer relies on the interface's existing multicast reception.
The peer listens for domain 24 Ethernet Sync and Follow_Up frames from the
other Pi. Both directions require actual packet observations.

With `--independent-rx`, the target observer holds its own socket reference
to the primary PTP Ethernet multicast address on eth0. The other Pi keeps
the default behavior. Closing the socket releases this temporary reference.
This can preserve the reverse observation when the local serving guard
stops ptp4l. It gives no authority to serve. The observer records membership
before and after, Sync gaps in both directions, hardware receive timestamps
and sampled server status. An absent timestamp, a missing frame and a
withdrawn server have separate counts. Use the per-Pi `health.reception`
summary to inspect Sync frames between consecutive fresh off samples.
An interval of missing reception alone cannot identify a transmitter fault.

Choose a fresh run name in an existing private directory under `artifacts/`.
An example of a four-minute diagnostic window with ten seconds of baseline
follows. It operates hardware. The observers include a further 24 seconds for
launch and closure. Run the monitor in a second terminal after the first
observer record appears.

```sh
python3 -B -m gateways.pi5.pio.session artifacts/pi5 trial-01 \
  --gps ~/.config/ptob/pi5-gnss.json --ble ~/.config/ptob/pi5.json \
  --target ble --baseline 10 --seconds 240
python3 -B -m gateways.pi5.pio.monitor artifacts/pi5 trial-01 --target ble
```

Open [Shadow on the workstation](http://127.0.0.1:8791/shadow). This
companion to the GNSS bench uses local files, a loopback listener and one
shared snapshot producer. It exits after 20 minutes by default. Browsers
can disconnect without affecting acquisition. The main reader is a bounded
transient unit. If SSH fails, keep the partial observations and fetch the
completed reader file separately. The common and packet streams can have
unrecoverable gaps. Restarting the viewer replays complete local lines.

Paired sessions accept 10–3600 seconds of reader time and 5–180 seconds of
baseline. The observer budget also includes 24 seconds for launch and
closure. Use `--marker-ms 250` for four mailbox queries per second or keep
the 500 ms default. For an hour of reader time, start the monitor with
`--lifetime 3864` to include setup and closure. Keep the workstation awake
and the management links connected. The session checks local disk space
and the Pi checks reader storage before launch. A refused launch ends both
observers early. Preserve those partial streams under their original name.

For M-HAT telemetry with `pps_loss`, the selected second also shows the
current owner gate, usable windows, longest poll gap in that report and
last missed-compare evidence. Cross-check the [receiver flags](../../../firmware/mhat/README.md)
against RP1 and kernel edges. USB summaries count changes within each
receiver boot. When several slots disappear between reports only the last
has retained flags. Earlier reasons remain unknown. The paired age counters
exclude reset intervals and measure modeled clock availability, independent
of pulse delivery or PTP guard state.

After a completed paired session, the following offline commands check the
live bytes against the reader digest, write a summary, pulse CSV and analysis,
and package a self-contained replay. All outputs contain private bench data.
Use a new output filename. Add `--compare` with a previous run name of the
same target to compare selected elapsed seconds.

```sh
python3 -B -m gateways.pi5.pio.rapid artifacts/pi5 trial-01 --target ble --final
python3 -B -m gateways.pi5.pio.monitor artifacts/pi5 trial-01 --target ble \
  --export artifacts/pi5/trial-01.html
python3 -B -m unittest gateways.pi5.pio.test_rapid
```

The rapid summary uses fixed exploratory windows for a 780-second GPS
capture after 120 seconds of baseline, or a 240-second M-HAT capture.
Longer plans also get an `extension` interval through the planned end.
Workload labels describe planned windows. Confirm request records before
attributing load. The session command generates no HTTP workload and opens
no USB port. Optional local viewer and USB records are separate observations.

The `--observe-phc` reader option requires mailbox mode without a chrony feed.
Each marker adds `phc0`, `phcp` and `phc1` arrays with opening raw time,
PHC time, closing raw time in nanoseconds, and errno. These surround delivery
and reply retrieval. The intermediate PHC read adds work to the full bracket.
The causal comparison uses up to 16 earlier completed markers, requires eight,
and restarts after an invalid observation, segment break or suspected step.
Its direct estimate maps PIO cycles to PHC midpoints. Its host estimate maps
cycles to raw host time, then raw time to PHC. Neither changes a packet.

### Estimate edge times on the Ethernet clock

For offline analysis of a 100 ms mailbox capture with PHC reads, run

```sh
python3 -B -m gateways.pi5.pio.edge_phc path/to/capture.jsonl
python3 -B -m unittest gateways.pi5.pio.test_edge_phc
```

Each JSON line gives an edge index, its unwrapped tick and either an estimated
PHC time in nanoseconds or a reason the estimate is unavailable. Check the
final counts, resets and end record alongside the original capture and its
digest. The reader's eligibility checks and the independent kernel sequence
checks still apply.

The estimator fits RP1 drift against 80 previous mailbox midpoints. It uses
the last six marker groups for the faster offset change between host raw
time and PHC. It excludes markers within 2 ms of the edge, rejects estimates
older than 160 ms and discards history on a context change or discontinuity.
Mailbox asymmetry can introduce a fixed bias and can vary under load.
Compare intervals on common edges and verify phase with a separate reference.
This command has no output path to a clock, servo or transmitter.

The monitor separates missed pulse slots, overdue reports, stale data,
clock mapping and guard state. A 1.65-second silence timer and 20 µs short
bracket warning are diagnostic thresholds. Incident windows include up to
60 seconds before detection and 30 seconds after recovery. Cross-board
elapsed cursors are for inspection. Use each board's own monotonic times,
source identities and packet IDs for analysis. Absolute pulse labels and
one-way timing accuracy require additional evidence.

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
python3 gateways/pi5/pio/shadow.py pilot --target gps --name gps-01 --seconds 305 \
  --marker-ms 1000 --out artifacts/pi5/pio/gps-01.json
```

`pilot` stays attached for at most 900 seconds and replays its result. `start`
launches one transient systemd unit with a fixed lifetime and returns. `fetch`
resumes into a `.part` file and renames it only when the target's digest
matches. `stop` ends a run early with its terminal accounting intact.
`--markers mailbox` captures with firmware markers only.

The guarded call verifies the enrolled Pi model, factory serial, image and SSH
host pin. For GPS, prepare a private, owner-only
`~/.config/ptob/pi5-gnss.json` containing `host` (explicit `user@host`),
`serial` (16 lowercase hex digits from the Pi), `image_id` (the exact
`/var/lib/cloud/data/instance-id`), `identity_file`, `known_hosts` (with the
verified ED25519 key), and its `host_key_alias`. The two SSH access files must
be owner-only and outside the repository. Use `--connection` to select a
different profile.

Preflight checks the exact profile kernel, the requested RP1 L1 state, an
unclaimed PIO device, an existing PPS input and IRQ, a 200 MHz PIO clock and a
fresh timing source. On the M-HAT gateway it requires the admitted receiver
and CPU 3 PPS interrupt. On GPS it checks live GPIO6, selected `GPPS` and
fresh coarse `NMEA` UTC; the default expected L1 state is enabled. Use
`--l1` to declare a different population. Capture never changes that state.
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
