# Pi timing monitor

Copyright (c) 2026 Jonathan Yantis. MIT, including these documentation screenshots.

A web view of the paired BLE and Ethernet timing comparison, with
M-HAT, chrony and service diagnostics available separately. The device runs a small Python service
with plain HTML/CSS/JavaScript; it requires no frontend framework or external
assets. Use the [Pi setup guide](../../../docs/pi5/setup.md) to install it.

## Paired comparison

The front page plots the PToB-disciplined system clock minus the GPS-sourced
Ethernet PHC on the same receiver. A second plot shows the Ethernet receive
servo offset. The BLE plots show GPIO16 PPS phase and let the operator switch
between the M-HAT fit RMS and chrony tracking RMS. Statistics use eligible
observations from the selected window before rendering. Clock transfer,
receiver fit and system-clock estimates have distinct measurement boundaries.

Use the window control to inspect the latest paired run. The plots share a time
cursor. Hover, tap or use the arrow keys on a plot to inspect an observation.
Export the full paired run as JSON, including acquisition and ineligible rows.
The `/api/comparison` endpoint serves the active or latest run and available
samples. A completed window remains visible with its start time. The front page
shows recorded BLE history when no paired run exists. The live status row
continues to show both paths independently. See the [paired capture procedure](../../../docs/pi5/clock-chain.md#30-minute-ble-and-ethernet-capture).

## Gateway diagnostics

![Generic Pi timing monitor overview](images/overview.jpg)

The screenshots show an earlier frontend render with **illustrative synthetic data**.
Current charts also distinguish reported holdover estimates and timing interruptions.
Names, identities, dates and values are examples, not laboratory measurements.
They contain no real device, network, account or private-access details. Actual
[measured results](../../../evidence/pi5/2026-11-02/README.md) remain a separate,
checksummed population.

Each timing stage has its own state and observation age. “Complete” requires
fresh admitted receiver timing, current PPS and selected PTOB in chrony. Holdover
is explicit when PPS stops, even if chrony keeps selecting its previous source.
Ethernet readiness uses fresh PHC-transfer and PTP-server guard state; a running
supervisor does not by itself mean a child is serving. Link absence remains
visible. None of those states measures output accuracy.

The receiver panel separates missed timer slots since M-HAT boot from GPIO16
gaps since collector startup. A gap requires consecutive kernel assertions at
least 1.5 seconds apart in both kernel timestamps and monotonic observations.
The last such gap remains visible after recovery. A skipped kernel sequence
is counted separately because an observer may miss a sample. During an ongoing
outage, use edge age and the receiver's current run of missed slots. See the
[firmware diagnostics](../../../firmware/mhat/README.md) for settling and loss flags.

When local holdover is available, the receiver shows the output mode, age
limit and hold-assisted rises. A held pulse can keep GPIO16 continuous while
the live clock is unavailable. The [GPIO16 server](../../../docs/pi5/clock-chain.md#gpio16-continuity)
requires full live admission at startup. During bounded local continuity
the dashboard shows the local PTP mode and seconds since live timing. The
receiver and historical samples retain their original admission state.
Local tracking during RF recovery means fresh corrections are steering an
already qualified pin while the rolling quality score remains below the live
threshold. Recovery and holdover counts can overlap on a single pulse.

The direct Ethernet panel reports local PHC residual and read bracket, and
shows the active role and peer port during an instrumented P2P test. A peer
result is labeled separately from the live system and PHC observations.

Source reporting separates the admitted GM from the immediate BLE parent,
shows source incarnation and recovery progress, and retains the last valid root
as history after withdrawal. Signed role reports describe received announcements;
they are not current timing admission or independent proof of GM liveness.
Stale observations and a lost dashboard connection withdraw current-source claims.

## Charts and exports

![Generic offset and RMS charts with illustrative data](images/charts.jpg)

The history view compares PTOB adjusted samples, chrony last offset and RMS,
PTOB regression scatter, nRF internal fit RMS/drift, and GPIO PPS phase/period.
Nanosecond units describe resolution; each metric has a different measurement
boundary. Repeated servo estimates are snapshots, not independent updates.

Select one minute through six hours, inspect by pointer/touch or arrow keys,
and export the full window as CSV. The table reports population, mean, RMS,
centered standard deviation, absolute percentiles and extrema before chart
reduction. Lines retain real missing measurements and source changes; isolated
points remain visible. Fresh chrony responses during PPS holdover appear as
dashed estimates, with their state and measurement age, and stay outside the
live timing statistics. Receiver fit gaps are not filled with old values.
Inspection reports the recorded reason for a timing interruption; collection
gaps and source changes have separate counts. Series use their own clock scope,
so admission changes do not break unrelated receiver drift estimates.
Display settling never blanks otherwise valid observations. Legacy readiness
annotations remain in CSV for audit; they are not timing permission or a reason
to discard initialization and recovery measurements.
Block means use unique contiguous PPS edges with denominators and
correlation, without assuming independent errors or a square-root accuracy gain.

History is recorded at 1 Hz, held locally for up to 24 hours and written in
10-second batches. Status refreshes every two seconds; history refreshes every
ten seconds. Large HTTP responses use negotiated gzip compression to reduce
transfer load without removing measurements or extrema. The collector commits
its last history batch on a normal service stop and continues without a browser
open. These histories belong to the receiver collector. The collector releases
the UART during GPS input.

## Switchable bridge

When the separate [mode manager](../../../docs/pi5/reverse.md) is installed,
the landing page shows the bridge. The persistent profile displays the saved
restart direction in the footer. A Pi reboot restores the last confirmed
receiver or preparation direction with new timing checks. No trial permission
survives reboot. Open `/comparison` for the paired plots or
`/diagnostics` for receiver details. Reading any page is passive. The explicit
direction change requires an operator key and restarts the HAT. The web service
has no firmware writer, clock device access or GM release command. A root-owned
Unix socket mediates role changes. Use a verified loopback tunnel or private
HTTPS origin. Keep both operator credentials out of URLs and exports.

## Files, API and access

| Component | Responsibility |
| --- | --- |
| `collector.py` | Exact-source UART validation, source state, cached clock/service observations and history |
| `history.py` | Integer-nanosecond parsing, bounded SQLite storage, gaps and full-population statistics |
| `server.py` | Loopback HTTP service and fresh owned-guard observations |
| `static/` | Status rendering, responsive layout and SVG timing charts |
| `preview.py` | Loopback-only synthetic preview for documentation, without hardware/profile access |

`GET /api/status` returns current observations with freshness and actual guard
state; `/api/export` downloads that status. `/api/history?seconds=300` returns
the chosen window and full statistics; `/api/history/export?seconds=300`
downloads every recorded snapshot. Live state lives under `/run/ptob-dashboard/`
and history under `/var/lib/ptob-dashboard/`. Factory validation stays in the
private collector binding; exported source identities and history can still be
sensitive. Review/redact real exports before sharing.

The installed listener is `127.0.0.1:8080`. Use your own verified SSH forward or
operator-owned private VPN/HTTPS access as described in the setup guide. No
private hostname, tailnet identity, IP address, login URL or credential is
included in this README or its screenshots. Public web exposure is not configured.

## Reproduce a generic preview

From the repository root, Python 3.9+ is sufficient:

```sh
python3 -B gateways/pi5/dashboard/preview.py --port 8090
```

Open `http://127.0.0.1:8090/`; `/diagnostics#trends-title` opens the gateway
history panel. Add
`--holdover` to demonstrate source withdrawal, or choose another unused port.
Stop with Ctrl-C. This serves the production static files with synthetic status
and history and changes only the demo/private-access labels in the preview HTML.
It reads no receiver profile, raw capture, registry, private key or hardware.
It is not installed as a device service or a substitute for the live monitor.

[`images/manifest.json`](images/manifest.json) records the screenshot and
frontend/preview identities. Captures show the page content without browser
chrome and were inspected for generic identities and readable charts.
