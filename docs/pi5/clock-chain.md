# Ethernet clock ownership and recovery

Copyright (c) 2026 Jonathan Yantis. MIT.

The installed Pi 5 Model B receives GPIO PPS through Linux IRQ capture. Its
`gem-ptp-timer` PHC supports Ethernet packet timestamps, but reports zero external
timestamp channels, periodic outputs and configurable pins. The PPS capability
bit alone does not supply a physical PPS input. Read the actual PHC capabilities
with `remote.py inventory` before selecting another capture path.

## Clock owners

Chrony owns `CLOCK_REALTIME`: PToB PPS supplies phase, while network NTP supplies
coarse UTC seconds. The `ptob-phc2sys` supervisor owns system-to-PHC transfer.
`ptob-ptp4l` supervises a server-only Ethernet PTP process; it never follows a
network master or disciplines the system clock. Wi-Fi's separate PTPd service
has no clock-adjustment capability and uses an ARB timescale.

The PHC transfer runs even with Ethernet disconnected. Waiting for a PTP port
before starting this transfer would leave an old PHC ready to send stale time
when a cable is connected. The supervisor derives the operating TAI−UTC offset
from bracketed kernel `CLOCK_TAI`/`CLOCK_REALTIME` reads and passes it explicitly
to phc2sys. It refuses zero/unknown offsets and restarts transfer if the kernel
offset changes. Chrony's `leapsectz right/UTC` supplies the kernel leap table;
this operational mapping is not independent UTC verification. Pending leap or
unsynchronized chrony status withdraws Ethernet serving.

On Debian 13, `tzdata-legacy` supplies `/usr/share/zoneinfo/right/UTC`; the base
`tzdata` package alone does not. Provisioning and timing installation include
that dependency and refuse a missing leap timezone before configuring chrony.
A zero kernel TAI offset withdraws transfer and Ethernet serving. Do not work
around that fence by hard-coding an offset or inferring readiness from active
supervisor services. Verify the leap database and the observed kernel offset
after boot and after changes to the database.

The Ethernet supervisor starts its child only after three continuous seconds of:

- Fresh collector status, complete admitted receiver/PPS/chrony path and a
  current admitted source identity.
- Normal chrony leap status, a current transfer supervisor and matching PHC/TAI
  bindings.
- A PHC/system cross-read with a bracket no wider than 100 µs and a measured
  midpoint residual within 50 µs after removing the TAI−UTC offset.

The 50 µs check is a startup/recovery health fence. It does not establish
sub-microsecond accuracy. Its read bracket, midpoint residual and denominator
must accompany any measurements. The supervisor selects the shortest valid
`PTP_SYS_OFFSET_EXTENDED` triplet when the driver supports it. Older drivers
use adjacent userspace reads, which include scheduling and device-access
asymmetry. PHC cross-reads and phc2sys servo residuals describe local transfer.
Measuring Ethernet output or physical PPS error requires a separate observation.

A source incarnation, selected parent, TAI offset or transfer generation change
withdraws the child and restarts settling. Loss of PPS or control admission
withdraws serving on the next collector/guard update. The GPIO16 service
can bridge a live offer withdrawal under the conditions below.
Collector status older than three
seconds or transfer status older than two seconds also withdraws. Both wrappers
poll every 250 ms. Each has a five-second systemd watchdog and cgroup child
cleanup, so a stalled or killed supervisor cannot leave its child serving
indefinitely. CPU affinity confines wrappers and children to CPUs 0–2, preserving
the separate GPIO PPS IRQ assignment to CPU 3. PHC logs summarize 16 updates.

Clock class remains 248, clock accuracy and variance remain unknown, source is
internal oscillator, and UTC-offset validity/time/frequency traceability are not
asserted. A running supervisor means its policy is operating; inspect
`/run/ptob-clocks/server.json` to distinguish a waiting supervisor from a running
PTP child. Physical link and remote packet delivery are separate observations.

### GPIO16 continuity

The GPIO16 service defaults to `serve --pps-continuity` and the fixed server
role (`BMCA noop` and `serverOnly 1`). Use this profile on a dedicated
domain 24 L2 link with an assigned server. It does not elect a grandmaster.
The clock remains class 248 with unknown accuracy and internal oscillator
as its declared source. Never launch a second supervisor alongside the
service. The option is unavailable on the GPS profile and transfer role.
PTP startup and restart still require three continuous seconds of full live
admission. The option leaves the receiver, chrony selection, source admission
and all PTP quality declarations unchanged.

The GPIO16 continuity service reads `/run/ptob-dashboard/guard.json`.
The existing UART reader publishes each report independently of the
one-second dashboard and history cadence. Its eight-entry receipt buffer
uses Pi boot-time timestamps and omits rejected payloads. A skipped
report or collector restart forces live requalification. UART age must
remain below 2.5 seconds. Chrony evidence expires independently three
seconds after the query batch started. New pulses and reports cannot
refresh that evidence. Deploy the collector and supervisor together.

The GPIO16 profile requires current receiver diagnostics including
`pps_loss.hold`, the 300 ms correction limit and the two-second local
projection limit. Missing evidence keeps the server withdrawn. For strict
live-only service, remove `--pps-continuity` from the owned unit's start
command. To restore the earlier server selection delay as well, remove
`BMCA noop` from its configuration. Reload systemd and restart the owned
service outside a measurement window. Keep the GPS reference configuration
and any temporary client configuration separate from the fixed server.

An already running child may continue local time for less than 30 seconds
since the last observed live receiver report. The receiver must explicitly
report local tracking during a rolling RF dip (gate 2) or an active local hold
(gate 16 or 18). The latter retains the receiver's separate two-second
correction limit. Reported fit and correction ages must stay below two
seconds. A sequence of new authenticated corrections during RF recovery can
therefore span a longer interval than a single held correction. Repeated
reads never renew the last live report. Local PPS does not confer mesh
admission, extend a source lease or qualify UTC.

Each pass also reads the enrolled kernel PPS assertion. The last edge must
be under 1.5 seconds old. Pulse phase and period deviation from the system
clock are fenced at 50 µs. These checks are correlated with chrony's input.
They detect gross discontinuity and do not measure absolute timing error.
Telemetry must remain fresh (under 2.5 seconds including collector latency),
with advancing receiver and authentication counters, control admission,
periodic sync, full listening windows and unchanged context, path, source,
transfer and pulse history. A hard failure or local time limit withdraws
the child and requires full live requalification. The PHC and leap checks
still apply throughout.

Inspect `source_mode`, `local_continuity_s`, `edge_sequence` and
`live_guard_reason` in the server status. A running child in either local
mode serves unqualified time. The collector continues reporting the missing
live offer independently. The 30-second ceiling is a bench policy for
continuity tests, with no demonstrated error bound for that duration.

## Updating an installed gateway

```sh
python3 gateways/pi5/tools/remote.py clock-install
python3 gateways/pi5/tools/remote.py timing-status
```

The exact-device SSH guard applies. This narrow installer audits existing clock
process ownership, preserves the old owned Ethernet configuration under
`/var/lib/ptob/pi5/clock-chain-before`, stops both owned Ethernet units and installs
only their script/configuration. It preserves chrony, Wi-Fi PTP, UART collection,
M-HAT firmware and network configuration. A failed installation leaves Ethernet
PTP stopped and retains its backup. `timing-install` also installs the clock
supervisors for a new gateway.

The two supervisor status files report transfer direction, operating TAI offset,
freshness and startup fence observations. Kernel offset changes are exercised
by offline tests; a real leap second is not simulated by stepping the operating
system clock. Do not start a second clock writer or bypass the wrapper with a
direct ptp4l command. The installer refuses external chronyd/phc2sys/ptp4l,
ts2phc, timemaster, ntpd and timesyncd owners; manual changes after installation
still need an ownership review.

## Direct L2 P2P comparison

For a two-Pi bench, connect `eth0` directly and keep management on Wi-Fi. On
both Pis, verify advancing GPIO PPS, chrony selecting its local PPS reference
with normal leap status, hardware TX and RX timestamps (`ethtool -T eth0`),
and the same operating kernel TAI−UTC offset. Run one server and one client
at a time. For the reverse direction, restore the first pair of roles before
switching them.

| Role | Clock ownership and profile |
| --- | --- |
| Server | Keep chrony, the system-to-PHC transfer and the source guard running. Use a temporary server config with `delay_mechanism P2P`. Keep L2, domain 24, hardware timestamps, two-step mode and `priority1 248`. |
| Client | Stop the local Ethernet server and system-to-PHC transfer for the window. Keep chrony on local PPS. Use a bounded hardware `ptp4l` client on `eth0` with L2, domain 24, `delay_mechanism P2P`, `clientOnly 1` and `priority1 255`. Assign its own management socket. |

The higher numeric priority makes the client rank behind this server in
linuxptp's best-master comparison. `clientOnly 1` alone can leave a client
with default priority 128 in `LISTENING` against the server's priority 248.
Use verified SSH identities, a rollback path and a bounded run on both hosts.
Restore the normal guarded E2E profile and the local system-to-PHC transfer at
the end of each direction, including after interruption. Verify the restored
clock owners and leave chrony running throughout. [linuxptp configuration](https://www.linuxptp.org/documentation/ptp4l/)

Sample `GET PORT_DATA_SET`, `GET PARENT_DATA_SET`, `GET CURRENT_DATA_SET`
and `GET TIME_PROPERTIES_DATA_SET` once per second. Keep all acquisition and
failure samples. For the synchronized population, require `SLAVE`, the exact
server clock identity, P2P `delayMechanism` (2), positive `peerMeanPathDelay`
from `PORT_DATA_SET`, and matching PTP timescale and UTC offset. Calculate the
client servo RMS from `offsetFromMaster`. Report the denominator and peer delay
separately. Bracket any system-to-PHC comparison, record its bracket widths,
and label which process owned each PHC at the time of the read. These internal
comparison metrics leave absolute UTC and cable asymmetry unqualified.

### 30-minute BLE and Ethernet capture

Run the standalone GPS Pi as the guarded P2P server and the M-HAT Pi as the
client. On the M-HAT Pi, chrony continues to discipline `CLOCK_REALTIME` from
PToB PPS. Client `ptp4l` disciplines only the Ethernet PHC from the GPS Pi.
This gives both clocks to one observer. Record **PToB system TAI minus the
received GPS-sourced PHC** as a signed difference using a bracketed read. The
sign and mean are useful alongside RMS and tails. The result includes both
clock references and the whole transfer paths.

Start the fixed 1,800-second window once the client has the expected peer in
`SLAVE`, both local PPS sources are current, and the server guard is ready.
Retain acquisition and stop early on a real loss of carrier, guarded serving,
local PPS, authenticated BLE context, or the verified peer. Keep partial runs
and reasons. Count observer losses separately and restore both normal
system-to-PHC and server roles after each attempt. The M-HAT system clock stays
under chrony throughout.

Keep the following for the same interval.

- One-second receiver observations with local timing validity, the servo
  offset, P2P delay, signed clock difference and full system/PHC read bracket.
- Server clock transfer residuals and read brackets, along with the exact PTP
  profile, peer identity, timescale, configuration and recovery outcome.
- Original linuxptp receive logs. The bench's `logSyncInterval -3` and
  `summary_interval -4` retain native updates while the dashboard shows the
  one-second management view. Report both populations separately.
  [linuxptp timing options](https://www.linuxptp.org/documentation/ptp4l/)
- The two raw PPS assertion streams from a read-only 20 Hz GPIO observer,
  including timestamp, sequence, monotonic observation time and read failures.
  Record opportunities, unique pulses and gaps. Keep GPIO phase relative to
  local system time separate from phase disagreement between the two clocks.
- M-HAT version and source lineage, receiver fit, authentication and PPS
  counters, chrony selection and servo estimates, and GPS fix/cadence. Record
  link speed, hardware/software versions, workload changes and any RF or antenna
  moves. Preserve the clock owner, boot and image evidence privately.

From a saved run, the offline `gateways/pi5/tools/paired_capture.py` takes
`--client`, `--server`, `--client-gpio`, `--server-gpio` and `--ptp-log`. Pass
`--ptp-monotonic-to-boottime-s` using the measured receiving-host clock offset
to align the linuxptp log, and new ignored `--out` and `--csv` paths. Its report
keeps durations, checks, evidence hashes, denominators, signed means, RMS,
absolute tails and minute-by-minute agreement. The exported dashboard data are
a display subset of the private run evidence.

Use this comparison to quantify steady-state agreement, jitter and availability
under the measured conditions. A shared reference and an independent physical
witness are needed to attribute absolute UTC error or isolate one link's error.
Range, power, coexistence and recovery require their own measurements.

## Prior work and the hardware boundary

Jeff Geerling's [CM4 PTP experiment](https://www.jeffgeerling.com/blog/2022/ptp-and-ieee-1588-hardware-timestamping-on-raspberry-pi-cm4/)
compares physical PPS outputs from two CM4 PHY clocks. The CM4 IO timing pin and
PHY are different from ordinary Pi 5 GPIO. His
[Time Pi configuration](https://github.com/geerlingguy/time-pi/blob/master/example.config.yml)
uses a PHC-first design with a NIC hardware PPS input and PHC-to-system transfer.
Its NIC-reset/edge/whole-second recovery experience motivates explicit clock
ownership, timescale handling and watchdogs here. This implementation was
written independently; no GPL Time Pi code was incorporated.

[Switchberry](https://github.com/Time-Appliances-Project/Switchberry) adds a
hardware transparent-clock switch, a DPLL and physical timing I/O. Its residence
time correction addresses network forwarding, while this gateway's GPIO IRQ
capture remains upstream of the PHC. Adding a transparent-clock
switch does not remove GPIO IRQ capture error. Neither its hardware features
nor a demonstration's PPS comparison qualifies this Pi gateway under load.

Direct PPS-to-PHC capture requires a different, verified PHC with an accessible
EXTTS input, supported driver and suitable voltage/edge handling, plus physical
wiring from the M-HAT. A compatible NIC/TimeHAT or a Compute Module timing carrier
is a candidate, not installed functionality. No GNSS addition is required to
carry PToB PPS. Independent PPS comparison and Ethernet slave measurements,
including source loss, link flaps, cable delay and idle/load populations, remain
necessary before a below-one-microsecond output claim.
