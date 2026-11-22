# Pi 5 RP1 PIO pulse capture pilots and chrony poll timing

Jonathan Yantis. Observations and derived datasets: CC BY 4.0; code: MIT.
See [LICENSE.md](LICENSE.md). **Approved for publication** by the author on
22 November 2026: this selected, de-identified collection is public. Only the
raw captures and logs it was reduced from stay private.

This collection holds the development pilots behind the
[RP1 PIO PPS shadow capture](../../../gateways/pi5/pio/README.md) and the
chrony behaviour found while running them, from one Raspberry Pi 5 gateway on
21–22 November 2026 UTC. They are short development pilots on one unit. No
independent reference was connected, so nothing here measures accuracy against
UTC, and none of it is an acceptance result.

## What was observed

One 1 Hz pulse on GPIO16 was timestamped three ways at once: by an RP1 PIO
state machine on its free-running 40 ns tick, by the kernel's GPIO interrupt on
the system clock, and by carrying the PIO edge to the system clock through host
markers. The same pulse disciplines that system clock through chrony.

### Captures

Every capture completed through the tracked tool is included whole.

| Capture | Markers | Duration | Pulses / missing | PIO period scatter, 60 s blocks (median) | Interrupt period scatter, 60 s blocks (median) | Interrupt minus PIO edge (mean) | Marker bracket (mean) |
| --- | --- | --- | --- | --- | --- | --- | --- |
| `firmware-120s` | firmware | 120.0 s | 120 / 0 | 54.4 ns (1 block) | 15070 ns | 4.49 µs | 9.26 µs |
| `firmware-900s` | firmware | 900.0 s | 680 / 220 | 48.3 ns (9 blocks) | 520.1 ns | 4.42 µs | 9.36 µs |
| `direct-300s` | direct | 300.0 s | 300 / 0 | 50.8 ns (4 blocks) | 10182 ns | 6.39 µs | 1.23 µs |
| `direct-90s-a` | direct | 90.0 s | 89 / 1 | no full block | no full block | 6.08 µs | 1.31 µs |
| `direct-90s-b` | direct | 90.0 s | 88 / 2 | no full block | no full block | 6.53 µs | 1.28 µs |

Read the table with these points in mind:

- **The PIO series is the steady one.** Its second-to-second period scatter
  stayed near 50 ns in every capture with a full block, while the interrupt
  series ranged from 0.5 µs to 15 µs. Whole-capture PIO scatter is 49–103 ns
  and includes slow oscillator wander.
- **The large interrupt figures are chrony, not the interrupt.** The interrupt
  series is measured on the system clock. `firmware-120s` and `direct-300s`
  overlapped the chrony bursts described below, which moved that clock by tens
  of microseconds. `firmware-900s` is the only long capture taken while chrony
  was calm.
- **The interrupt reads later than the PIO edge.** With direct markers the
  mean difference was 6.1–6.5 µs. The firmware-marker figure near 4.4 µs is
  smaller because a firmware marker's midpoint itself reads late; the two
  marker kinds are separate populations and are not pooled.
- **A bracket is not an accuracy.** A direct marker is bracketed by two
  register accesses about 1.2–1.3 µs apart, so its time is known to ±0.58 µs
  under the capture's clock model. The split between the two directions of
  the link is unknown.
- **The pulse source dropped pulses.** `firmware-900s` has 220 missing seconds
  from pulse-source outages. Missing pulses are gaps; none is interpolated.
  No capture lost an edge in the PIO FIFO or rejected a direct marker.

### chrony poll timing

The `chrony/` tables cover 52405 s (14.6 h) of the gateway's chrony tracking
log. A passive observer ran for part of the first 15048 s; the rest was read
back from the log the next morning. chronyd was restarted three times by the
operator. Runs 0–2 used `poll 0 dpoll 0` on the PPS refclock and run 3 used
`poll 2 dpoll 0`.

With `poll 0`, the moment within each second when chronyd processed the pulse
drifted later, by 0.9–1.1 ms per second in these runs, and wrapped back to
zero at 6876 s. Under `poll 2` it drifted by 0.4–0.5 ms per second. The clock burst into oscillation when that moment was late
in the second and chrony held some minutes of sample history:

| Window (elapsed s) | Refclock options | Processing moment in the second | Largest offset | Frequency swing |
| --- | --- | --- | --- | --- |
| `poll0-calm` 5880–6540 | `poll 0` | 0.14–0.82 s | 2.3 µs | 0.34 ppm |
| `poll0-burst` 6540–6883 | `poll 0` | 0.82 s to the wrap | 25.7 µs | 15.2 ppm |
| `poll0-restart-late-phase` 7620–7740 | `poll 0`, fresh restart | 0.93–1.00 s | 0.12 µs | 0.03 ppm |
| `poll0-control-early` 7800–8220 | `poll 0` | 0.27–0.83 s | 1.4 µs | 0.21 ppm |
| `poll0-control-late` 8220–8459 | `poll 0` | 0.83–0.95 s | 24.2 µs | 10.8 ppm |
| `poll2-late-phase` 9300–9639 | `poll 2` | 0.82–0.87 s | 1.3 µs | 0.08 ppm |
| `poll2-passive-1` 10561–12171 | `poll 2` | 0.09–0.92 s | 1.7 µs | 0.09 ppm |
| `poll2-passive-2` 13260–15049 | `poll 2` | 0.18–0.97 s | 1.4 µs | 0.08 ppm |
| `poll2-overnight` 15049–34221 | `poll 2` | not observed | 1.6 µs | 0.29 ppm |
| `poll2-after-shift` 45501–52406 | `poll 2` | not observed | 1.9 µs | 0.22 ppm |

What this does and does not show:

- **Capture did not cause the bursts.** No capture ran during either control
  window, and the late one burst. `direct-90s-a` ran in the calm window and
  chrony stayed calm. `direct-90s-b` started at 6569 s, after the burst had
  begun.
- **Late timing alone was not sufficient.** A chronyd restarted directly into
  the late part of the second, with no sample history, stayed calm for the two
  minutes observed.
- **The mechanism is not established.** The tables show the correlation with
  processing moment; they do not explain it.
- **`poll 2` showed no burst in 8.2 h, but its wraps are inferred.** It showed
  no burst across 0.09–0.97 s of the cycle in two observed windows, and none
  in the 5.3 h overnight window, where no update exceeded 1.6 µs. The
  observer was not running overnight. Nine updates there arrived 5 s after
  the last instead of 4 s, about 39 minutes apart, which matches the drift
  rate and is taken as nine wraps. No such update occurs in the observed
  windows, which contain no wrap. This is one unit and one night, not a
  qualification.
- **One burst has no timing data.** `poll0-direct-300s-overlap` (900–1373 s)
  reached 46.9 µs while `direct-300s` ran. The observer was not yet running,
  so the processing moment is unknown and that burst cannot be assigned a
  cause from this collection. It prompted the later controls.
- **Outages and restarts are in the data.** The pulse source stopped for
  663 s, 922 s, 913 s and 112 s within the observed part, and skipped single
  pulses throughout. Each chronyd restart stepped the clock by up to about
  2 ms while it first followed a network source. [chrony/blocks.csv](chrony/blocks.csv)
  lists every 120 s block with data, including those.

### Network time shift

Twice during the night every NTP server chrony sampled reported time shifted
from the gateway by seconds, with ordinary round-trip delay:

| Elapsed s | NTP offset reported | Then |
| --- | --- | --- |
| 34234 | −4.85 s | chrony slewed the clock to follow; PPS rejected as a falseticker |
| 35576 | +4.85 s | chrony followed back; PPS selected again |
| 38972 | −10.12 s | chrony followed; PPS rejected for 1.8 h |
| 45277 | +10.13 s | chrony followed back; PPS selected again |

- **The gateway clock did not move first.** PPS samples stayed within a
  microsecond of the second for about half a minute after the NTP offsets
  shifted. A clock step of 4.85 s or 10.12 s would have displaced them by
  more than 100 ms.
- **chrony followed the network.** A PPS refclock supplies phase only and
  takes the second from NTP, so it was outvoted. The gateway served time that
  was wrong by 5 s for 22 minutes and by 10 s for 1.8 hours.
- **The cause is not identified.** Seventy-three samples from seven servers
  agreed on each shift, which points upstream of the gateway and before the
  servers, but nothing here shows where.
- **It is unrelated to the poll setting and to capture.** No capture ran, and
  the poll timing above concerns sub-microsecond phase.

The `ntp-shift` window (34221–45501 s) holds these rows. Elapsed times inside
it are on the shifted clock.

## Files

| Path | Content |
| --- | --- |
| `captures/*.jsonl` | De-identified reader records: every edge, marker, kernel pulse and status sample |
| `reports/*.json` | The tracked analyser's report for each capture: counts, populations, tails, Allan tables and limits |
| `pulses/*.csv` | Per-pulse table for plotting; blank cells are unknown, not zero |
| `chrony/tracking.csv` | chrony `tracking.log` rows: frequency, offset and error estimates |
| `chrony/refclock.csv` | chrony `refclocks.log` rows for the PPS refclock; coverage is partial |
| `chrony/ntp-samples.csv` | chrony NTP measurements for four intervals around the network time shift; servers are aliases |
| `chrony/processing.csv` | When chronyd wrote each refclock row, from the log's modification time (4 ms steps) |
| `chrony/kernel-pps.csv` | Kernel PPS assertions seen by the observer, with a rebased sequence |
| `chrony/events.csv` | Capture intervals and chronyd restarts on the chrony time axis |
| `chrony/blocks.csv` | 120 s summary of the tables above, regenerated by the verifier |
| `code/reduce.py` | The reduction from private inputs; documents selection, not rerunnable from a clone |
| [manifest.json](manifest.json) | Selection, de-identification, file hashes, window definitions and stated results |

`elapsed_s` in the chrony tables counts from the first tracking row. The two
firmware captures predate that row and appear in `events.csv` with negative
times. Tracking rows are missing from 1373 s to 3556 s, when no log was
retrieved, and during pulse-source outages. Refclock rows after 15048 s
cover only the intervals around the network time shift.

## De-identification and selection

Each capture's two host clocks are shifted by a constant, the realtime clock by
whole seconds so the phase within the second is unchanged. The kernel pulse
sequence is rebased and the source cohort replaced by an alias. The reduction
replayed each private original and its de-identified copy through the analyser
and required identical reports. Host identity, addresses, enrollment, absolute
times and paths are excluded.

Excluded as earlier development material: one pilot whose reader failed to
compile before capturing anything, one prototype direct-marker experiment made
with a reader that predates the tracked one, and register round-trip probes.
The captures were recorded by earlier revisions of the reader than the tracked
one; all are replayed here with the tracked analyser.

## Verify

From the repository root, with Python 3.9 or newer and no hardware:

```sh
python3 evidence/pi5/2026-11-21-pio/verify.py
```

It checks file identity, replays every capture through
`gateways/pi5/pio/analyse.py` and compares the result with the stored report
and per-pulse table, then recomputes the block table and every figure in the
tables above. If the analyser changes later, run the verifier at the commit
that added this collection. To replay one capture by hand:

```sh
python3 -B gateways/pi5/pio/shadow.py analyse --capture evidence/pi5/2026-11-21-pio/captures/direct-300s.jsonl --markers direct --out artifacts/direct-300s.json
```

Checksums establish identity, not accuracy.
