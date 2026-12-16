# Switch the M-HAT timing direction

Copyright (c) 2026 Jonathan Yantis. MIT.

The experimental bridge runs one [B504e image](../../firmware/mhat/README.md)
and one Pi 5 mode manager. It supports a live PToB receiver and a GPS-fed
GM path. The dashboard stops at GM preparation. A separate local USB
authorization is required for each on-air session.

## Use the dashboard

Open `/bridge` through a private HTTPS connection or a loopback SSH tunnel.
Select **Change direction**, check the destination, enter the dashboard
operator key and confirm. The key controls direction only. A switch briefly
interrupts timing, resets the HAT and reacquires the source. No flash write
or Pi reboot is required. Wait for fresh observations after each change.

| Direction | Signal path | What to verify |
| --- | --- | --- |
| PToB receiver | Local BLE discovery → fresh authenticated admission → GPIO16 PPS → chrony | Following, clock admitted, pulses present and PPS selected. Normal client exchanges are expected. |
| GM preparation | GPS server → Ethernet PTP client PHC → paired GPIO16 markers and UART labels → M-HAT timer | GPS following, map ready, 60 s check passed and BLE output locked. Radio scanning is passive. |
| Separately authorized GM session | Same wired input → native GM7 owner → BLE | The display distinguishes standby from reported service. Verify delivery with an independent receiver. Direction changes are disabled during a live session. |

Ethernet stays **client only** in both selectable modes on the shared bench.
Use the separate [outgoing PTP setup](clock-chain.md) only on an appropriate
segment. A fresh PToB receiver can discipline the system clock while the GPS
peer disciplines the Ethernet hardware clock independently.

The dashboard shows current samples, recent transitions and counts of withheld
updates per feed process. A stale report makes output unknown. An unconfirmed
incumbent can mean missed scans. Neither state establishes a quiet network.
The comparison and diagnostics pages remain available at `/comparison` and
`/diagnostics`. Use the receiver metrics only in receive mode.

## Firmware and offline checks

Follow the M-HAT guide for dependency requirements, verified identity,
enrollment, application bounds, recovery and readback. For a switchable
receive and passive preparation image, use a new ignored output directory.

```sh
python3 firmware/t096/tools/dependencies.py --lock firmware/mhat/dependencies.lock.json \
  --dest artifacts/mhat-deps
artifacts/mhat-deps/venv/bin/python firmware/mhat/tools/build.py --bridge \
  --deps artifacts/mhat-deps --out artifacts/mhat-bridge-01 \
  --module /absolute/private/mhat.json --enrollment artifacts/local/enrollment.json
```

For a unit intended for a later authorized trial, add
`--operator-key /absolute/private/operator.bin` **at initial build**. This
requires 32 independent random bytes in an owner-only file outside the
source tree. Keep the key, enrollment, image and dashboard token private
and separate. Only this build includes the runtime USB trial gate. The
`--bridge --controller-check` profile is for offline linking and the installer
rejects it. The standalone `--ptp-shadow` image lacks the role selector.

These checks use synthetic input and require no device, private keys or
enrollment. The C suite uses Clang with address and undefined behavior
sanitizers and TinyCrypt from the public lock.

```sh
python3 -B gateways/pi5/tests/reverse.py --deps artifacts/mhat-deps
python3 -B -m unittest discover -s firmware/mhat/tests
python3 -B -m unittest discover -s gateways/pi5/tests
python3 -B -m unittest discover -s gateways/pi5/dashboard/tests
```

Use `--jsonl` on the C suite driver for a private feed capture. It checks
label acknowledgments before replay. Client events and permit tests remain
simulated. Codec checks, local JOINs and relative timing cannot qualify
over-the-air service or UTC accuracy.

## Persistent bench configuration

The [unit files](../../gateways/pi5/bridge/) use a persistent installation
and a new private runtime for each boot. Start from the [gateway setup](setup.md)
with an isolated direct wired GPS peer and management over Wi-Fi. The original
gateway installer configures outbound PTP, so complete that work before the
bridge migration. Keep the original configuration, unit enablement, clock
owners and recovery information for rollback.

### Commission once

1. Verify the receiver Pi identity, image, HAT factory identifiers, installed
   source and recovery over USB and UART. Verify GPIO16, an idle PIO device,
   exclusive control of `/dev/ttyAMA0`, the hardware clock on `eth0` and the
   GPS peer identity. The client expects domain 24, L2, E2E, two-step Sync at
   8 Hz, PTP timescale, no leap pending and a 37 s TAI–UTC offset. Review that
   offset independently. A change requires a coordinated profile update.
2. On an isolated Ethernet cable with no DHCP server, use the example
   `ethernet.yaml` only for a matching Netplan-managed `eth0`. Check
   management routing before changing networking. NetworkManager can move
   these settings into its managed profile. Verify the active link-local
   method, carrier and successful wait-online unit after reboot.
3. Install `bridge_mode.py`, `bridge_boot.py`, `ptp_shadow.py` and
   `clock_chain.py` from the [tools directory](../../gateways/pi5/tools/)
   with `client.conf` in `/opt/ptob/pi5/bridge/`. Use root-owned files.
   Under its `dashboard/` directory install the dashboard server, history
   module and static files. The original telemetry collector stays in place.
4. Under `/etc/ptob/pi5/bridge/` (root, 0700) install three root-owned 0600
   files. The `operator` file holds an independent 32-character lowercase
   hexadecimal direction token. The `receiver.json` file uses the verified
   receiver profile with only the installed source hash in `allowed_sources`.
   The `profile.json` file contains `serial`, `image_id`, `client_sha256`
   (digest of the installed client configuration) and `binding`. Binding
   contains exactly `device_id`, `particle_id`, `source`, `version`, `uart`,
   `gps_mac` and `peer` (dotted wired PTP clock identity). Keep all boot IDs,
   process IDs, mesh selections, session keys and trial state out of it.
5. Place the four bridge service units in `/etc/systemd/system/`. Install
   the following drop-ins under the corresponding `.service.d/` directories.

| File | Unit | Purpose |
| --- | --- | --- |
| `chrony.conf` | `chrony` | Require preparation and bind the isolated runtime clock configuration |
| `telemetry.conf` | `ptob-telemetry` | Use the verified receiver binding |
| `dashboard.conf` | `ptob-dashboard` | Load the persistent UI under the existing unprivileged account |
| `outbound.conf` | `ptob-ptp4l`, `ptob-phc2sys`, `ptob-ptp-wifi` | Inhibit legacy transmitters while the bridge profile exists |

6. Drain the previous owners and preserve any volatile evidence before
   restart. Disable all three legacy services and independent startup of
   `ptob-telemetry`. Enable `ptob-reverse-client` and keep chrony and the
   dashboard enabled. Verify the unit graph with `systemd-analyze verify`.
   Only the manager should start the telemetry collector or wired feed.
   Remove superseded transient mounts by a controlled reboot after checking
   that the persistent profile, services and private management path are ready.

### What is restored

The preparation service checks the local profile before chrony starts. It
creates `/run/ptob-reverse` with a fresh Pi boot binding, the operator token,
client configuration, receiver binding and a chrony configuration with GPIO16
excluded. The client starts the manager. The manager reads
`/var/lib/ptob-bridge/direction`, checks the live process and UART owners,
confirms the HAT and starts one direction. It remembers only a successfully
started receiver or preparation role. First startup defaults to preparation.
An invalid saved role blocks restoration. An independently powered HAT may
retain its boot across a Pi restart. Its current identity and mode must still
match. A standalone HAT reset waits three seconds for selection and then
defaults to passive operation.

The manager removes PPS from chrony before issuing any measurement markers.
Preparation limits system slewing to 60 ppm. It pairs a kernel edge with the
HAT marker tick, bounds the PHC cross-reads and checks recent PTP management
and timestamped Sync data. UART carries the corresponding TAI label. A new
map requires 16 labels and expires at 300 ms without a fresh edge. Only
verified receive mode restores the original PPS policy. A boot or direction
change may incur an acquisition interval before current timing is available.

Check `/api/bridge`, the dashboard restart label, active units, `chronyc -n sources` and the PTP parent after every reboot. In preparation verify that
GPIO16 is absent from chrony. The private runtime `status.json` includes
the latest feed report and up to 32 transitions. The unit discards streaming
stdout. Save a bounded capture separately for research. An SSH tunnel from
a management machine needs reconnection after restart. The Pi dashboard
itself remains loopback-only with optional private HTTPS.

### Wired renewal and standby diagnostics

Commissioned 0.7.7 uses a 140 ms target marker spacing during a supervised
session. Passive operation and earlier images use 200 ms. The header UART
stays at 115200 baud. During the session it sends a self-contained JSON
array under `mh7`, with fields ordered as in `MH7_FIELDS` in
[`ptp_shadow.py`](../../gateways/pi5/tools/ptp_shadow.py). Use the matching
Pi feed and binding checks. The Pi expands each report before validating
it. USB retains the named fields. No identity, nonce or timing claim is
carried forward from a previous message.

Check the interval from the previous edge to each subsequent report
using the 16 MHz timer. With consecutive labels, subtract the previous
`edge_tick` from the current `tick` and divide by 16 for microseconds.
This includes reporting delay. `renew_peak_us` measures the maximum age
at receipt of a replacement label and `loop_peak_us` measures the largest
interval between source loop samples. Both include passive warm-up.
The old map must still be live when the replacement is published.
The shorter cadence leaves the 300 ms expiry and the 125 ms individual
label limit intact.

Distinguish the standby's `hot` flag, the incumbent's preferred nominee
and its `ordinary_hot_confirmed` field. A missing fresh STATUS can clear
confirmation while nomination and local arming persist. Only request a
planned handoff with fresh confirmation of the same boot. Track a change
in `hot_changes` even if two successive polls name the same standby.

For a retained `last_exit` with reason 2, the third value identifies the
first failed check when available. Match the first value to the exited boot.

| Detail | Observation |
|---|---|
| 1 | Command boot, challenge, sequence or checksum mismatch |
| 2 | Edge or TAI label rejected by the map |
| 3 | Unexpected command or marker state |
| 4 | UART overflow or incomplete frame timeout |
| 5 | Missing or late marker completion or busy echo path |
| 6 | Label timeout |
| 7, 8, 9 | Map expired while awaiting a label, with an armed marker, or idle |
| 10 | Other loss of native mapping, including publication failure |

## Commissioning a fixed phase adjustment

Starting with 0.7.3 the private Pi profile binding accepts an optional
`gm_phase_ns` signed integer from −10000 through +10000. Omission means
zero. A positive value advances the outgoing clock. Apply it only after
checking a repeatable signed bias with a separate GNSS witness. Keep the
setting specific to the tested Pi, peer, image, HAT and path. Requalify
after changing the hardware, receiver calibration or timing stack.

The feed adds this value once to the interpolated TAI label. The raw PHC
cross-reads, kernel edge, Ethernet clock, receive-mode PPS and client
calibration are unchanged. The dashboard shows the configured adjustment.
For acknowledged labels verify that `receiver.tai_ns - raw_tai_ns` equals
`gm_phase_ns`. Acknowledge the first corrected labels in passive mode
before commissioning a session. Never apply a live phase step or use the
witness as feedback. Keep acquisition gaps and test the correction on new
data with the same input and receiver configuration.

If a passive, unqualified receiver reports rejected markers or sends
another status while the feed awaits an echo, the feed discards its
pending transaction and repeats the startup delay. The continuous GM
still requires uninterrupted map freshness and valid acknowledgements.

## Recovery and trial boundary

Investigate blocked startup through the prepare, mode manager, telemetry and
feed journals. Never copy a prior boot binding or trial window into place.
To roll back, isolate the Ethernet segment, stop the manager and feed, verify
markers have ceased, and restore an approved receiver before enabling any
PPS consumer. Stop the client, remove only the bridge units and drop-ins,
restore the original interface and service settings, and verify ownership
before reconnecting. Avoid running the old server alongside the GPS peer.

Keep the incumbent running during preparation. Before a separately approved
trial, establish an independent UTC comparison and a defensible coarse error
bound. Arrange an independent client and a way to end the test. Each entry
path requires a qualified wired source and a fresh authenticated USB permit.
It binds the device, boot, discovered context, wired peer, source epoch,
a tick less than five seconds old, offset and reviewed bound (1–50,000 µs).
The [verifier](../../firmware/mhat/include/bridge_permit.h) rejects a stale or
mismatched permit. The dashboard cannot create one.

A separate root-only `trial-window.json` permits continued wired updates
during the trial. It must match the HAT boot, source, peer, Pi boot, epoch
and context with a future `until` on CLOCK_BOOTTIME at most 660 seconds
away. This file grants no radio permission. The signed USB command selects
the lifetime. The mode field remains `gm-trial` for compatibility.

For `GM01` and `GM02`, establish network isolation or positive incumbent
shutdown. The HAT requires a previously observed signed role, at least
30 seconds since the last one, no incumbent and eligible election state.

* `GM01` expires on the device after ten minutes at most.
* `GM02` requires a commissioned bridge from 0.7.2 onward and a separate positive
  decision to run continuously. The firmware reports `continuous: true`.
  The Pi requires the same flag in a short window with at most 15 seconds
  remaining. A local supervisor must renew it atomically while source,
  identity, independent bound and client checks remain good. Removing
  the window or losing supervision stops the supply of new labels. Never
  restore a window from disk. The hardware relies on the Pi for this
  supervisory deadline and separately expires each map at 300 ms.

* `GM03` (from 0.7.4) joins an existing election under the same continuous
  supervision. Use 0.7.6 or later for HOT takeover. Earlier implementations
  can feed fractional markers to the inherited clock's whole-second PPS
  discipline. The corrected implementation retains the wired clock and its
  original expiry across takeover. Keep the incumbent serving during entry.
  The 88-byte permit includes the
  leader ID and publication boot at byte offsets 56 and 64, covered by the
  final 16-byte authenticator. Both must match a fresh signed role and the
  selected incumbent. A device boot ID can differ from its publication boot.
  A new GM7 owner qualifies from scratch. Priority 254 ranks behind the
  ordinary priority of 128. It can take over when the preferred clock yields
  or disappears. Before requesting a yield, verify the HAT reports `hot`
  with the expected leader and boot, and the serving clock confirms that
  exact standby and boot. Track loss and reacquisition on an independent
  client through both transitions. A nomination alone gives no continuity
  guarantee.

No grant survives map loss, epoch change, controller failure or reset.
Stop the supervisor and wired feed to withdraw. Confirm passive operation.
Verify passive recovery and rebind after reset before
resuming service. Never infer client lock from the local serving indication.

## Independent PPS witness

On a separately authorized T096, record the factory identity, installed
build, current boot, role, network and physical GNSS/PPS counters through
the exclusive USB console. While the incumbent serves, check that the
shadow cursor remains fenced. A serving GM cannot measure itself. Leave
it serving until the planned cutover. Keep a separate path to restore the
incumbent if the trial ends early.

During the approved test, verify confirmed RC operation before requesting
the independent [shadow PPS session](../t096/diagnostics.md#on-demand-display-and-shadow-pps-diagnostics).
Save the starting hardware edge counter before collecting, then read the
raw cursor at least once per second and drain available records. Preserve
the whole acquisition period and enough tail for late edge association.
Match root and boot to the M-HAT trial over its independent console. A
different root, local hold, other input or missing fix cannot supply a live
BLE phase sample. Never use USB delivery time as the physical PPS timestamp.

For offline analysis supply one JSON line per decoded shadow reply with
`op` set to the shadow command including its cursor, and `payload` or `r`
set to the full device reply. Use the actual starting counter, transmitting
root and its current boot. Keep output under ignored artifacts.

```sh
python3 -B gateways/pi5/tools/bridge_witness.py "$PRIVATE_CAPTURE" \
  --root "$OBSERVED_ROOT" --root-boot "$OBSERVED_BOOT" --start "$EDGE_CURSOR"
```

The report preserves the observed edge denominator including unread tail
records. It groups accepted phase samples by path, capture epoch, train and
correction. It includes acquisition and supplies no UTC error bound.
The separate `projected_ble_local_hold` section describes the T096 local
projection at GNSS edges, including the number of adjacent pairs with
advancing accepted corrections. The receiver can publish this estimate
even during active reception. Treat neither its age nor an advancing
counter as evidence of live lock. Keep these records outside the direct
BLE phase population.
