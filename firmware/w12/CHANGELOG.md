# W12 changelog

## 0.2.88 — LR62 clock forecast

- Test six consecutive W12 timing pairs for an isolated 16 µs capture
  shift. Blend a five-point line with a six-point quadratic forecast.
  Keep the original fit on gaps or inconsistent histories. The stored
  timestamps and initial training gate stay unchanged.
- Use the LR62 phase and rate target directly within the existing
  common-clock slew limits.

## 0.2.87 — P1 LR62 receiver candidate

- Raise the W12 LR2021 receive center by 20 kHz on SYNC and FOLLOW.
  Keep META at 922.4 MHz, normal LF gain and the original hop lead.
- Use a provisional 100,678,680 ns HeaderValid delay with that trim.
  The measurement is relative to a local shadow PPS input on one path.
  Other boards retain their existing settings.
- Score fixed LR62 captures offline, rejecting mixed settings and sweeps.

## 0.2.86 — P1 SR timing candidate

- Apply the provisional SR shadow PPS delay and a seven-pair rate forecast
  on W12 LoRa receivers. Preserve the original training and expiry gates.
- Reject HF observer delays that would select the SR profile. Exclude idle
  counters belonging to a previous capture from the shadow loss report.

## 0.2.85 — P1 LoRa receiver timing candidate

- Use separate LR2021 receive delays for MR and HF. Apply the six-pair
  MR rate forecast and feed calibrated MR and HF targets to the common
  clock within its existing slew limits. The fits remain unqualified.
- Retain automatic discovery, BLE, RC9 and the ordinary hardware profile.
  Keep GNSS shadow measurements and delay overrides on the separate
  [L76K observer](../../docs/w12/lr2021.md#mr-sr-and-hf-bench-comparisons-with-an-l76k).

## 0.2.75 — Standard LoRa SR candidate

- Add passive SF8 reception, a five-second cadence and the ticketed USB
  `lora sr` action. Switching profiles requires an acknowledged receiver stop.

## 0.2.74 — P1 dual receiver candidate

- Add [passive MR and LR selection](../../docs/w12/lr2021.md), cadence on the portrait dial and a display-only acquisition estimate. Keep Standard BLE and legacy device builds separate.

## 0.2.72 — Receiver updates since the first 0.2.72 build

- Give new relay connections four seconds and same-parent renewal up to
  twelve seconds to connect. Bound the exchange by the original lease.
  Exercise delayed admission and expiry with the offline client fixtures.

- Preserve the RC1 clock face through brief same-scope correction-age gaps.
  The local oscillator advances the display for up to 250 ms while
  corrected time, precision lock and relay permission remain withdrawn.

- Apply a 300 ms accumulated correction age limit to W12 precision eligibility
  behind one authenticated RC7 relay. The last mapped original sets the age
  deadline. Functional FOLLOW retains its existing acquisition budget.

### Offline checks on 2026-12-15

The shared RC7 permission suite passed 37 model, 23 native client and 97
server cases. The W12 baseline passed all 26 priority cases. Separate recovery
tests exercised delayed admission and authenticated reacquisition. Estimated
relay output remains unqualified.

## Host console

Accept RC3 and RC4 in the LoRa mesh diagnostics when the build receipt declares
the depth-four RC7 path contract. Earlier receipts retain their RC2 limit.

## 0.2.72 — Warm relay renewal and RC9 recovery

- Separate the warm RC7 connection budget from the GATT exchange budget.
  Both are capped by the original admission lease while periodic timing
  continues. [Build and operation notes](../../docs/w12/build.md)
- Hold RC9 capability and timing advertising for 90 seconds after usable
  BLE timing is lost. [RC9 recovery](../../docs/w12/rc9.md)

## 0.2.71 — Portrait G1 interface and relay recovery

Retire the old periodic train through the ordinary scope fence and bounded
close. The terminal-withdrawal wire trial is outside this source release.
Spaced corrections and upstream event skipping remain opt-in.

On the installed 0.2.70 image C-1 reported direct-GM lock in all 24 polls
over 120 seconds. In a separate earlier C-1 to N3-2 relay trial, 88 of 94
polls confirmed the route and the endpoint journal counted 67 qualification
losses. [Field observations](../../evidence/ble-relays/2026-12-08/observations.json)

Unpinned relay-only clients can discover normal relays while following RC9 and try another relay after a failed precision-lock trial. The dial shows HOLD after 250 ms, short TC aliases fit the clock face, and the display caches the authenticated timezone within the current context. [Relay-only trial](../../evidence/ble-relays/2026-12-04/README.md)

Rotate the OLED into a portrait clock with a fixed status strip for eight PToB
packet lamps, downstream RC count, CPU temperature and BLE signal. The
Precision page compares the BLE and LoRa models. LoRa RX shows fitting
progress and packet diagnostics. A two-second hold opens the single-button
menu for parent policy, receiver controls and power off.
Clock pairs the RMS value with a padlock and restores the lock-duration timer.
Five idle minutes on a locked source activate a moving analog face with only
the packet lamps in the green strip. Source loss wakes the dashboard.

### Timing and admission

- During an authenticated same-parent RC7 renewal on BLE100, request a 5 ms
  scan window every 41.875 ms and a 25 ms control connection interval. These
  requests leave successive 62.5 ms timing events at different points in
  the control schedule.

- W12 estimated RC7 follow-ups can use a fresher parent model installed after
  queuing and before all four programmed TX projections. The selected bytes,
  signed grant, synchronization incarnation and 500 ms correction age limit
  constrain the update. The TX estimate trace identifies post-queue updates.

- Sample callback age and admission deadlines when the worker dequeues a JOIN,
  relay request or discovery report. Skip RC7 payload encoding while the
  controller still owns a pending update.

- On an active RC2 or deeper W12 train, allow a new parent correction to
  reach the worker before it freezes the next outgoing packet. Queue as soon
  as that map arrives or the upload window opens. Expiry still withdraws
  corrections immediately.

- On W12 fine-clock receivers, save the delivered clock prediction at an
  authenticated RC7 original. Its later correction can update the clock at
  completion even if an intervening correction has advanced the model.
  The receiver still checks the original capture, replay and source deadlines.

- Use the protocol depth limit for the estimated transmit payload banks so RC3
  and RC4 can start publication.

- Let the existing four-frame admission wait cover a brief source permission
  gap on an active relay train. Keep the original connection deadline.

- Place new RC1 trains on a phase that leaves a legal RC2 successor.
  Discard a retained phase 3 when a deeper relay becomes RC1.

- Keep a periodic sync fenced while the matching loss callback is pending
  after a refused termination. Its original drain deadline still applies.
- Keep RC7 capability and downstream admission available while upstream
  renewal is due and waiting for an eligible parent. Yield to an actual
  upstream connection attempt.

## 0.2.61 — Preserve BLE100 timing through admission refresh

- Keep the live, physically corrected direct anchor and its signed source
  deadline through an agreeing same-scope JOIN. Refresh the authentication
  session using the new causal exchange.
- Use the existing BLE100 supervision window for admitted RC7 trains. An
  advancing authenticated report can keep the current receiver listening while
  physical timing is unavailable. Clock and lease expiry still apply.

## 0.2.60 — Reduce RC7 admission churn

- Give a running relay a bounded chance to answer with a current correction
  inside its existing admission window. Pace repeated PENDING requests from the
  same parent boot. Authenticated follow-ups on the current receive owner can
  complete a saved physical original when the carrier stamp is missing.

## 0.2.59 — RC7 depth-four candidate

- Extend the BLE100 relay and receiver to RC3 and RC4 with authenticated
  lineage and phase reuse. Retain the existing TX estimate, freshness limits
  and channel hopping. Hardware continuity and precision remain open.

## 0.2.58 — Bound the full GNSS/LoRa application again

The complete GNSS/LoRa/RC9 application component uses compact Xtensa branch
placement after 0.2.57 exceeded the unchanged 1 MiB slot by 1,552 bytes. Record
and inspect every application compile command while retaining support for the
older host-only policy. Disable guessed branch probabilities in the serialized
G1 host to recover the remaining linked image budget. SDK/controller settings, assertions, diagnostics,
protocol guards and the partition layout remain unchanged. Application capture
helpers share this placement policy; hardware latency and precision remain
unqualified. Other W12 configurations retain their existing placement.

## 0.2.57 — Forward a replacement grant before its first correction

An established relay can advertise a newly observed authenticated grant while
its current corrected model can still timestamp a transmit event. The next
grant does not extend the relay model's authority or change local clock
permission. A downstream receiver still needs its own physical original and
matching correction.

## 0.2.56 — Keep the direct GM receive train through short gaps

Use an authenticated GR3 follow-up from the current receive epoch to correct
its already captured physical original when the follow-up has no timestamp.
Both signed permissions still limit delivery. In BLE100, keep the current
direct GM acquisition through up to three seconds of radio silence, within
the existing corrected-progress and replay bounds. Advancing authenticated
reports can maintain acquisition during timestamp association gaps.

## 0.2.55 — Retain relay reception during bounded timing gaps

An RC7 receiver can keep its current periodic acquisition while fresh
authenticated physical reports continue and the original corrected-progress
budget remains open. Timing output expires at its original deadline. Silence,
replay or lease expiry, and completion of the existing recovery budget still
require a fresh acquisition.

Keep the full GNSS/LoRa/RC9 image within its fixed application slot by using
compact Xtensa instruction placement in the serialized G1 host owner. Preserve
all diagnostics, SDK assertions, capture/IRQ driver settings and features.
Record the exact profile selection in receipts and verify the actual compiler
flags during native inspection. This does not qualify hardware latency or
continuous reliability.

## 0.2.54 — Keep eligible timing through grant rollover

On receipt of an authenticated GR3 report, retire an older pair that has
exhausted its permission and check the next retained physical pair. Each
original and its correction carrier still enforce their signed deadlines.
An RC7 publisher advertises READY only while it can carry a correction
eligible under both grants. Fresh timing can restore READY on the same train.

## 0.2.53 — Carry pending RC7 corrections across source grant rollover

A newly issued grant can carry a pending correction for a previously captured
original in the same train. Retain that correction only while its original
grant is live. The receiver continues to match it to the original event and
enforce the original authenticated deadline.

## 0.2.52 — Recover a held RC7 train on fresh physical timing

Restart the loss hold only after a new qualified parent original. Short gaps
interspersed with genuinely corrected timing can keep the same train across
the hold window. Repeated polling and old samples earn no recovery credit.

## 0.2.51 — Preserve RC7 trains during brief upstream gaps

Keep the periodic train and original child lease through a bounded timing gap
on the same authenticated BLE acquisition. Pause admissions and send standby
packets until fresh parent timing returns. While an RC7 child still has demand
within that hold, a warm LoRa clock can serve local time without changing the
BLE relay profile. Real acquisition loss, context changes, lease expiry and
the original hold deadline still retire the train.

## 0.2.50 — Common BLE and LoRa clock

Drive the front clock from one boot-local actuator with qualified BLE, warm
authenticated LoRa fallback and local HOLD. Derive the LoRa origin from the
same hardware latch as the boot counter and reuse the passive model's exact
projection. Add an optional receiver-local path correction and a single
bounded dual-source GNSS PPS record. Relay service requires current BLE
timing. The common clock uses fixed storage and the existing observer queue.

RC9 TIME v2 carries functional UTC from the authenticated LoRa leader and
uses its existing receiver deadline. Loss or withdrawal closes admission and
revokes time. Clients also expire passive TIME after two seconds without a
fresh publication. Existing TIME v1 packets remain readable.

Preserve the SDK's shortened assertion filenames when using the optional native
compiler cache. Relative cache path rewriting previously bypassed the compiler
map when the SDK lived inside the checkout, increasing both the image and
RAM-resident strings. Cached and uncached filename behavior has an offline
regression. Keep the fixed application slot and existing optimization policy.

## 0.2.49 — Control recovery and memory headroom

Allow post-recreation controller-capacity retries to use the full existing500ms
recovery window, with100ms spacing and one recreation. Enforce that deadline
again after a yielding data call, before success can erase its retry history.
Other errors and persistent capacity remain faults; source grants and exchange
deadlines do not change.

Keep eight ordinary observer records, matching N30, while preserving both
priority CRC response buffers and explicit refused/expired-record counters.
Reserve10KiB for the W12 host stack and retain the recovered RAM as heap
headroom. Suppressed logging no longer reserves a formatting buffer. Extend
native stack evidence to control, CAP, ATT and logger paths with the existing
4096-byte reserve, and observe CAP data HCI commands without recording payloads.
Compact redundant startup prose; factory/source/build identity, fatal binding
refusal, mandatory CRC diagnostics and timing qualifications remain intact.
Host checks and native resource audits do not establish hardware reliability.

## 0.2.47 — ATT controller-boundary observations

Extend the existing read-only HCI trace with bounded ATT header observations at
host/controller submission and receipt, plus completed-packet credits. Retain
only connection, opcode, lengths and relevant attribute handles. No payload,
credential, packet injection, HCI owner, queue or timeout change. The original
SDK function runs exactly once with identical arguments, and no mbuf is read
after ownership transfers. This distinguishes accepted GATT work from actual
controller-boundary submission while investigating unresolved W12 renewal.
Compact redundant boot-only model text to retain the fixed application slot;
mandatory CRC identity, policy and counter fields remain intact.

## 0.2.46 — ATT access and GATT submission diagnostics

Record bounded ATT access observations before the existing receive gate, including
refused writes. The packed result retains length, operation, client mode, matching
handle, closing, dead and terminating state. Record GATT submission results with
the exact pre-call owner/stage, even when a callback completes during submission.
These observations grant no readiness or timing authority and preserve the existing
receive checks, wire format, MTU and deadlines. They support investigation of a
warm-renewal failure that remains after discovery/ACL serialization; an initial
JOIN or successful write submission is not renewal acceptance. Remove stale,
redundant specification text from the boot banner to retain the fixed image slot;
identity and mandatory CRC diagnostics remain available.

## 0.2.45 — Discovery and ACL ownership

Keep W12 discovery scanning stopped throughout outgoing, incoming and quarantined
ACL ownership, including the original drain. Recheck incoming ownership after
yielding scan cancellation before installing an outgoing incarnation. CAP data
recovery rechecks every yielding boundary and defers while quarantine owns an
ACL; retain its original 500 ms budget, one recreation and all other SDK errors.
Upstream periodic reception, source expiry and admission deadlines are unchanged.
Shorten redundant boot prose to retain the fixed application slot; mandatory
CRC diagnostics retain the detailed operating policy.

Native callback tests cover held MTU/service, existing scans, scan-stop errors,
inline incoming CONNECT/disconnect/OFF, and quarantine during CAP stop, configure
and data submission. These are offline owner checks; warm renewal and physical
receive progress still require device observation.

## 0.2.44 — CAP activity reconciliation and readable RESET

Reconcile paused CAP advertising with NimBLE's public activity state before
data replacement or removal. A delayed completion can clear the local flag
while the SDK still owns an active instance; removing it returns EBUSY and
previously entered the fatal path. Stop that exact CAP under its original
budget. Preserve the upstream receiver and periodic relay train; do not treat
EBUSY as successful removal. Native owner tests reproduce the stale local flag.

Keep the input path enabled on radio outputs during initial configuration and
RadioLib direction changes. ESP-IDF otherwise reads zero from an output-only
pad, incorrectly reporting RESET asserted while receiving and allowing that
zero to satisfy the OFF check. The owner now reads the pad; a stuck-high RESET
cannot acknowledge OFF and retains the original 200 ms drain fault. Host tests
model the SDK's input-disabled behavior and a stuck-high pad. BLE capture,
radio levels, protocol, source expiry and controller retry budgets are unchanged.

## 0.2.43 — Worker incarnation and recovery fences

Retain accepted LoRa mode intent until the sole worker consumes it. OFF revokes
its published clock immediately, preserves the original 200 ms drain and is
idempotent while draining. A rapid OFF/ON must retire captures and clock history
before restarting. Carry the capture incarnation through the deferred ISR
callback so an old edge cannot acquire a new session's identity. Serialize RESET
assertion with cancellation; refuse a late drain acknowledgement. Worker health
uses 64-bit monotonic time across the diagnostic millisecond counter's wrap.

Reset CAP retry state only after a new controller owner is configured; reject
expired attempts before another HCI command. Recreate a removed CAP only after
rechecking ownership on the next worker turn. Accept the pinned SDK's explicit
already-removed acknowledgement during teardown. Keep upstream BLE capture,
periodic train, source deadlines and the original retry budget unchanged.

Host regressions inject cancellation at each normal worker lock handoff, delayed
commands, stale ISR delivery, old trained-model revocation, persistent controller
errors, lifecycle restart and millisecond wrap. These are offline checks; native build and hardware acceptance are separate.

## 0.2.42 — Bounded paused relay capability recovery

After three controller capacity refusals, recreate the stopped W12 relay
capability advertising instance once within the original 500 ms retry budget.
Recheck ACL/capability ownership after HCI stop and before recreation. This does
not stop/reconfigure the upstream periodic receiver or the downstream periodic
advertising instance, change source admission, renew a lease, or count failed
data commands as publications. Persistent capacity, stop/remove/configuration
failures and other API errors keep the existing fatal path. N30 retry behavior
is unchanged. The LoRa page explicitly identifies BLE faults that block its
receiver. Hardware failures from 0.2.41 remain retained separately.

## 0.2.41 — LoRa acquisition and independent UI clock

The LoRa screen identifies its authenticated transmitter and distinguishes missing
metadata, source withdrawal, first-pair wait, physical training span, expired pairs,
stale worker status and radio faults. Its UTC digits and second-boundary repaint
use the independent live LoRa model even while BLE supplies the front clock.
Invalid LoRa time clears immediately; BLE/GNSS lamps and the selected BLE header
are not shown on this page. Training progress measures actual fit history, never
elapsed polling. The precision page labels fit RMS and unknown UTC accuracy.
`W12_UI_CLOCK lui=<phase>/<UTC-second>` records the last-rendered LoRa capsule;
existing selected-clock fields retain their meaning. These changes do not qualify
RF/UTC accuracy or alter admission, leases, fitting or source-selection policy.

## 0.2.40 — 2026-11-16

Discover passive LoRa transmitters from authenticated wire3/schedule8 META,
following the T096 and N30 field-emitter policy. Remove the compiled emitter
filter and retain four non-evicting per-emitter replay floors across RX OFF/ON,
including consumed pair cursors and retired transmitter boots. A context change
clears pending captures and trained/display models before fresh physical pairs
can supply time. Self-emission, invalid authentication and a fifth emitter are
refused; a same-context refresh preserves the original model and expiry fences.

The fine-clock/RadioLib profile enables LoRa independently of the legacy
transmitter argument. Preserve LR2021 capture/wiring, BLE calibration, source
expiry and the RC9 passive-envelope gate. Host regressions cover dynamic source
changes and replay isolation; installed-device reception remains separate.

## 0.2.39 — 2026-11-06

Keep the full GNSS/radio image within its existing 1 MiB slot by sharing
main-loop callees. Capture, BLE owner and SDK/controller flags are unchanged;
the inspector checks the exact compiler selection and retained stack evidence.

Share N30's source-absence policy: learned boot information and a fresh healthy
LoRa receiver suppress destructive absence restarts without granting time or
changing driver/worker fault supervision. Unlearned absence uses the full
720-second timer; actual sustained faults retain120 seconds and worker-stall
declarations retain the five-second minimum. OFF and maintenance cancel absence.

CRC diagnostics expose watchdog inputs, separate fault/absence timers, retained
RTC restart evidence, current BLE scope and automatic BLE recovery count.
Return the bounded eight-event parent journal with overwrite/read-loss counts.
The source-selection capsule and BLE refusal remain independent of output
permission. Actual-supervisor offline tests are mandatory in the receiver gate.

Validation: one W12, 560 CRC frames across reception, an injected 120 s watchdog
reset and 120 s post-reset observation. Readback and RTC cause passed; following
was sampled by 4.230 s and qualified BLE by 9.864 s after reboot. The .38 baseline
retained 1,266 frames over 600 s with one BLE-only rebind. Host parser/collector and
initial native-format build failures remain separate. Raw logs/images stay
private; endurance and UTC/output accuracy remain unqualified.

## 0.2.38 — 2026-11-06

Expose current BLE refusal, return-dwell progress, pause/reset counters,
retained first interruption and latest parent change in the existing CRC
`lora diag` frame. Main-loop observations use the same eligibility predicate
as N30. Diagnostics consume no history and grant no source permission.

Include the current image in normal compact-status, holdover and phase contract
validation. The coupled offline gate checks the builder's current version
against normal-status compatibility before hardware preparation.

A valid direct-GR3 physical pair can cross a source-envelope renewal. The
receiver intersects the original and correction-carrier deadlines instead of
discarding the pair when the later envelope expires later. Both MACs, original
physical age, coarse/replay limits and full source/boot/train/capture scope stay
mandatory. New uncorrected headers cannot renew old model permission.

Retry transient controller-capacity0x207 at the paused capability-data owner
at100ms intervals, bounded to three attempts and the original500ms budget.
Failed commands do not publish. Persistent capacity, other errors and all
original source/owner/drain fences retain the fatal path. The actual owner is
tested for W12, N30 and unchanged shared-target behavior.

Recurring permission-only gaps below1.5s pause the30s return qualification,
earning no credit and granting no output. Exact current source/quality scope
must return; hard fences restart the dwell. Retain a fresh authenticated direct
train through the bounded15s physical-progress recovery interval while original
source output still expires immediately and fresh admission remains due at1.5s.
The offline coupled gate exercises production holdover with recovery enabled.

Supervise BLE acquisition independently of a working LoRa clock. Recent eligible
discovery or authenticated current-parent PA, with15s of no physically corrected
pair progress, requests the existing BLE-only bounded rebind. Retire advisory
retry history after actual owner closure; preserve operator pins, rate gates,
terminal authenticated fences, original2s drain and fault evidence. OFF, absence,
ongoing physical progress and independently admitted RC9 retain their policies.

Start the GM fitting trial after usable admission and share unusable-admission
cooldown with the chooser. Admit delayed authenticated coarse JOIN below200ms
uncertainty, keeping the250ms TTL, full uncertainty, full causal source guard and
all replay and precision requirements. The legacy API remains100ms. Expired
LoRa no longer leaves a latch that suppresses recovered qualified BLE. Fresh
qualified LoRa retains its30s continuous same-scope return dwell. W12 timing,
holdover/thermal policy, calibration, LR2021 model and RC9 wire are unchanged.

## 0.2.37 — 2026-11-03

Preserve LR2021 HeaderValid IRQ through FIFO completion as required by the
pinned RadioLib payload reader. Poll RxDone while that sticky IRQ is high,
retaining only the first physical capture. CRC/header rejection drops the packet
and rearms reception; other transport/radio errors remain faults. The actual
RadioLib header-valid precondition and real-HMAC owner regression cover this
repair. Host discovery validation now recognizes the explicit new image
contract without skipping holdover or calibration checks. No PHY, timing model,
source-selection or RC9 wire change.

## 0.2.36 — 2026-11-03

Prepare the LR2021 receiver for passive wire3/schedule8: fixed922.4MHz,
SF11/BW500/CR4/8, hardware HeaderValid retained through RxDone, fresh authenticated
META and an independent sparse clock model. AUTO/KEEP ON keep reception warm;
KEEP OFF retains the existing owner/capture/DMA drain. BLE/fine calibration,
GNSS routes, RC9 client and existing valid legacy source envelopes are unchanged.
Available snapshots retain the actual observed clock timestamp across a bounded
publication delay; polling cannot renew the original leases. Selected LoRa
returns to normal BLE after30s of continuous fresh qualified same-scope lock,
observed at main-loop cadence independently of painting. This display-only
dwell does not grant relay authority. The new passive source cannot feed the legacy RC9 wire1 server without its
original signed created/expires envelope. That bridge is gated; no source grant,
origin or12s lease is invented. Internal fit and engineering endpoint prior
remain unqualified. Native images and host tests are offline preparation only.

## 0.2.35 — focused offline iteration and profile stack evidence

- Reduce the repeated G1 lifecycle matrix from 251 executions to 54, retaining
  distinct BLE50 cancellation/quiet timing and BLE100 lifecycle behavior. Retire
  20 inactive R2 test snapshots and 11 unused imported tests; Git and original
  import manifests preserve provenance. Shared timezone consumers remain.
- Add changed-area, core and full offline selections with timings, fresh logs
  and optional bounded local compiler caching. Select Ninja when available;
  native output retention and candidate validation remain mandatory.
- Separate runtime-source and full audit manifests. Test/documentation edits
  no longer change the enrollment source fingerprint; exact Git provenance and
  source/build/boot identity remain bound and verified.
- Require configuration-selected GNSS, fine-clock and LoRa stack evidence for
  the current contract, retaining historical receipt semantics. Keep selected
  GCC frame boundaries explicit so optimization cannot hide required evidence.
- Preserve production HOLD, temperature-shadow policy, calibration, source
  permission and the original application drain and flash bounds.
- Local offline observations on 30 October: focused holdover plus actual native
  handoff checks 9.32/9.55 s; complete suite 106.71 s. Accepted same-configuration
  development builds compiled in 34.43 s with uncached Make and 16.60 s with
  cached Ninja, with about 10–12 s automatic retention. Full-tree read-only
  retention planning was 53.10 s; scoped catalog planning was 6.63 s. These are
  individual local timings, not statistical benchmarks or hardware qualification;
  the reference build shared the machine with host tests. A sub-five-second
  focused run remains an optimization target.
- C-1 app-only installation from source `adaca83` passed actual 1,003,792-byte
  application readback, protected 64 KiB prefix and 3,824-byte final-sector tail
  comparisons, and a fresh boot. A bounded 60-second internal smoke observed
  BLE following with fault zero; 627 duration runs and one copied status replayed
  with zero difference. Observed minimum host-stack space was 640 bytes, above
  the existing 512-byte runtime gate. AUTO/page 0/capture OFF and USB release
  were confirmed. Recovery was reused; no full-flash or installed-app backup
  was made. This does not qualify independent UTC, failover or endurance.
- The clean install candidate compiled in 44.12 s and retained output in 13.17 s;
  a new directory depth/source identity can miss the compiler cache. The earlier
  16.60 s cached compile is an observed warm case, not a guarantee for every new
  candidate. Preserve the existing LLVM preference for standalone sanitizer
  checks while allowing explicit compiler overrides.

## Documentation — current holdover guide

- Consolidate production HOLD, temperature shadow, sampled P99 seconds and
  capture/replay in `docs/w12/holdover.md`. Replace repeated version narratives
  with current target behavior and links; retain historical formats here and
  in Git. Firmware, watchdogs and device state are unchanged.

## Host tools — v34 console compatibility

- Accept the v34 image in the existing compact LoRa, sampled-duration,
  rate-only HOLD and temperature-shadow console contracts. Retain exact
  source/build/boot, CRC, phase and enrollment checks; firmware bytes are unchanged.

## 0.2.34 — exact fine receive history storage

- Save 2816 bytes by separating retained callback fields and reconstructing
  validated duplicate raw32, incarnation and validity values.
- Preserve all 256 entries, full-width timestamps, edge metadata, association
  and overwrite/fence rules. Check exact metadata and existing receive owners
  with sanitizers; hardware capacity and timing acceptance remain separate.

## 0.2.33 — minimum five-second application watchdogs

- Wait five seconds before declaring main or NimBLE host progress stalled.
- Raise the SDK interrupt watchdog to five seconds; task/boot remain five/nine.
- Enforce a five-second minimum on every application watchdog timer; preserve
  the existing 120-second fault and 300-second no-time restart intervals.
- Verify exact stall boundaries and reject shorter watchdog instantiations.
  Preserve holdover, temperature shadow, sampling and transaction deadlines.

## 0.2.32 — compact exact estimator storage

- Preserve the full closed 32-second history using its maximum 129 accepted
  pairs and separate channel bytes, avoiding unused capacity and point padding.
- Sort byte indices into the unchanged full-width signed-error rings. Retain
  exact P95/P99/MAX, outliers, sample populations and every holdover feature.
- Reduce fixed estimator storage by 2792 bytes; retain the GNSS host stack,
  peripherals and all sampler budgets. Hardware admission remains to be checked.

## 0.2.31 — checked GNSS host task allocation

- Reserve the full configured NimBLE host stack statically on GNSS W12 builds
  and check creation instead of silently accepting a missing dynamic task.
- Preserve host core/priority/stack budget, SDK options, GNSS, temperature shadow
  and production HOLD; bind allocation policy in native build inspection.

## 0.2.30 — conservative actual-witness coverage

- Score each age through the first later actual BLE witness, retaining its full
  sampled prefix, overshoot and gaps. Keep unsupported expiry unknown; remove
  the arbitrary endpoint cutoff that suppressed P99 during ordinary BLE gaps.
- Preserve parallel short/long probes and production HOLD. Replay copied status
  snapshots at their recorded sample time rather than later log-stream state.
- Keep application `-Os` and use integer-only command scanning to fit GNSS,
  LoRa and RC9 features inside the original partition with SDK assertions intact.

## 0.2.29 — faster parallel P99 ramp

- Run 48 offset shadow clocks with frequent two-second lanes alongside the
  retained adaptive long probes. Preserve 100-run P99, prefix failures, coverage
  rules, production HOLD and temperature shadow isolation.
- Replay mixed-duration age populations independently. Retain GNSS features
  inside the original application partition using application-only `-Oz`;
  preserve SDK debug options and assertions.

## 0.2.28 — sampled P99 hold seconds

- Correct the P99 footer from an error percentile to seconds at the fixed1us
  criterion. Continuously evaluate frozen production-equivalent BLE-only clocks;
  keep temperature shadow statistics separate and preserve the active servo.
- Require100 runs per age, retain sampled prefix maxima/early failures and unknown
  coverage, show lower bounds at qualified limits and hide insufficient/stale data.
- Add independent frozen-clock/duration replay, bounded adaptive probes, OLED
  pixel checks, and matching UI status units without growing normal frames.

## 0.2.27 — bounded BLE HOLD rate consensus

- Separate causal channel-aware 16/32-second HOLD estimation from the fast
  active servo, with agreement/guard gates, ±5 ppb cap and conservative fallback.
- Preserve phase, calibration, continuous return, P99 display and temperature
  shadow-only policy. Capture exact accepted pairs and fit entry state.
- Independently replay both frozen clocks and causal rate selection; report
  short age-band P95/P99/MAX alongside full tails and coverage.

## 0.2.26 — isolate temperature fitting in shadow

- Remove temperature steering from production HOLD. Freeze the trusted BLE
  frequency and phase; keep trained-HOLD selection through coarse acquisition,
  continuous BLE return, calibration, source expiry and the other optimizations.
- Keep temperature learning, frozen shadow comparisons, sampled P99/P95/MAX,
  crossings and missing-coverage records. A rate-only clock remains available
  without temperature readings. Capture explicitly records shadow-only policy
  and zero production temperature coefficient; replay verifies both.
- Preserve the P99 footer and distinguish BLE HOLD on the Hold page. Add
  regression checks for changing, absent and invalid temperature, with separate
  nonzero thermal shadow and production output. Flash telemetry remains planned.

## 0.2.25 — production thermal holdover

- Replace the local retained constant-rate projection with the shadow model's
  frozen BLE frequency and temperature-change integral. Continue sensor updates
  during source absence; stale or invalid sensor history refuses delivery.
- Preserve trained local HOLD through coarse successor acquisition. Seed the
  returning trained BLE servo from delivered time and slew the residual;
  reacquire quality from fresh samples. Source and relay permission still expire.
- Add exact-device, ticketed production-HOLD tests capped at 120 seconds. BLE
  stays a witness; capture actual output, frozen inputs, selection and return
  step. Independently replay output and P95/P99/MAX without removing tails.
- Keep the P99 footer and distinguish production HOLD on the Hold page. Add
  sanitized selection, thermal equivalence, sensor/source isolation and handoff
  checks. Hardware activation, failover and independent accuracy are separate.

## 0.2.24 — anchor shadow frequency to the last BLE fit

- Remove the historical absolute-rate blend at shadow entry. Keep the last
  trusted measured BLE frequency and apply the frozen slope only to subsequent
  temperature changes. Learning still affects future runs only.
- Count brief missing BLE coverage without restarting or correcting the held
  clock; disclose gap counts on Hold and in records. Source loss still aborts.
- Add an isothermal regression with a deliberately biased historical fit.
  Preserve extended sampled P99/duration measurement and the production servo.

## 0.2.23 — extended sub-microsecond shadow measurements

- Replace the one-second endpoint ceiling with frozen runs capped at 120s.
  Score every matched physical BLE event and retain first sampled 1us crossing,
  preceding safe age and full-run maxima, including tails after crossing.
- Keep the production servo and P99 error footer. Hold shows elapsed duration
  and threshold status; P99 uses 100–128 observations within the current run.
- Integrate causal temperature cumulatively beyond the eight-reading history;
  train future coefficients continuously without changing held coefficients.
  Abort missing coverage explicitly. Duration and errors remain BLE-relative
  sampled observations, with no automatic production promotion.

## 0.2.22 — measured shadow holdover P99

- Replace the Clock page H forecast with empirical P99 from one-second BLE
  shadow holdoff endpoints, requiring 100 of the latest 128 samples.
- Keep the current production servo; learn a bounded temperature proxy only
  outside holdoff and compare both methods on the same actual BLE observations.
- Preserve signed tails, missing/aborted counts, population resets and causal
  temperature history. Sampled error does not qualify UTC or radio-off holdover.

## 0.2.21 — four-second shutdown away from Clock

- Hold GPIO0 for four seconds on Precision, LoRa or another non-clock page to
  blank the display, complete the original bounded application drain and enter
  deep sleep after a stable release. A fresh button press wakes by rebooting.
- Preserve the Clock-page 1.5-second relay toggle. LoRa cycles at 1.5 seconds
  and a continued four-second hold shuts down. Consume the shutdown release;
  reject boot-held, bouncing, changed-page and discontinuous-clock gestures.
- Hold the reviewed OLED/I2C, optional GNSS and LoRa off levels through sleep;
  restore those pads before normal initialization. Failures refuse sleep.
- Exercise actual button, drain/release gate and power API paths under host
  sanitizers across GNSS/LoRa selections. Native preparation remains separate
  from physical sleep current, wake and runtime acceptance.

## 0.2.20 — fit the complete GNSS/TZ application

- Compile the W12 application component with effective `-Os`, preserving SDK
  controller flags, assertions and the original 1 MiB application ceiling.
- Preserve explicit console call boundaries for retained GCC stack accounting.
  Retain GNSS, TZ, fine capture, LoRa, RC9 and per-device calibration. Build
  receipts disclose the policy; native inspection checks every main-component
  compile command and the SDK assertion/optimization configuration.
- Preserve the failed GNSS-enabled 0.2.19 size check; native size and inspection
  results are offline preparation, not hardware acceptance.

## 0.2.19 — ordered dynamic TZ updates

- Keep the independent RC9 control service at212 bytes in both client and
  server callbacks while TZ-enabled RC7 uses216 bytes; test both live owners.

- Follow the T096 0.15.206 amendment on the unchanged coarse wire. Accept
  changed pairs and explicit unknown from the fresh authenticated current
  parent; fence metadata on parent/path replacement.
- Order direct ANN by GM sequence and relay capability by its existing
  admission challenge. Refuse older or same-token conflicting snapshots and
  prevent a delayed JOIN from replacing a later ANN.
- Consume current-parent capability metadata during protected following.
  Increment the publisher's existing challenge when its advertised pair changes.
- Preserve the three-period lease, UTC timing, physical fitting, controller
  drains and calibration. Add actual decoder/owner update and withdrawal tests.

## 0.2.18 — coarse TZ and local clock display

- Consume GM7 v4, direct JOIN v5 and RC capability/control v8 using the selected
  T096 TZ codecs. Historical codecs remain explicit offline entry points.
- Learn the authenticated selected parent's fixed mesh pair; renew its 750 ms
  direct / 300 ms relay presence lease independently of precision fitting.
- Forward the current pair in RC coarse advertisements/admission. Keep timing
  payloads, clock fitting, source permission and per-device calibration unchanged.
- Show local digital/analog time and the current zone label; expire to UTC.
  Preserve UTC on LoRa/RC9 and diagnostics. N30's pixel cache respects TZ expiry.
- Add production-codec/vector, native owner and actual-renderer regressions.
  Offline checks do not establish hardware or UTC/output qualification.

## 0.2.17 — announced GM successor recovery

- Share N30's authenticated GM7 revision-3 successor consumer and bounded
  recovery preference, preserving exact root/boot/epoch/train and nominee boot.
- Withdraw old timing on matching WITHDRAW, the immutable YIELD boundary or a
  valid next-term successor announcement. Sustained source loss retains the
  existing expiry policy and tries the announced successor first.
- Preserve fresh admission, physical timing acquisition, actual PA/ACL drain,
  explicit pins, relay-only policy, GNSS profiles and per-device offsets.
- Add bounded passive control reception between actual timing events. Native
  regressions and builds remain separate from physical failover qualification.

## 0.2.16 — exact PA terminate acknowledgement

- Retire only the exact active PA owner after the pinned SDK returns successful
  HCI termination or confirms the handle is absent. Its queued EDONE remains
  a notification; a stale callback cannot close a replacement capture epoch.
- Preserve actual pending-create cancellation, original drain and BLE50 quiet
  deadlines. SDK errors and late returns remain faults.
- Distinguish terminate SDK error, late return and unclosed owner expiry in the
  existing compact fault-site byte; retain bounded call-start/return traces.
- Native regressions cover delayed/inline notifications, reused handles, SDK
  pool pressure, actual RC9-to-direct recovery and subsequent PA admission.
  No hardware acceptance is implied.

## 0.2.15 — replacement RC7 lineage cache fence

- Retire old advisory trials, locators and retry scheduling when an authenticated
  RC7 response replaces the root, boot, source epoch or full publisher path.
- Preserve that current response/request, exact ACL and original PA drain so
  the replacement binds without reusing an old model. Unchanged-path renewal
  retains its current policy; explicit operator pins and calibration survive.
- Bind the freshly authenticated relay role explicitly after locator retirement,
  keeping its new lock trial and failure deferral in the relay category.
- Freeze each pending PA owner's address through cancellation. A late old
  establishment drains against that original identity; fenced reports cannot
  re-enter the receiver while cleanup is queued.
- Actual native regressions reproduce stale GM deferral and admission backoff
  before the fix, then cover replacement lineage, train changes, pins, unchanged
  renewal and normal RC7 return from an active RC9 client.

## 0.2.14 — bounded RC9 server return to normal BLE

- Qualified normal BLE takes the local display immediately, independently of
  still-live downstream RC9 child leases.
- Stop new RC9 capability admissions and refuse queued requests/renewals once
  normal BLE qualifies. Existing child TIME and LoRa reception retain their
  original lease and physical-source deadlines; the publisher returns to RC7
  after those leases expire and its actual owners drain.
- Resume fallback admission if normal BLE loses qualification. Native tests
  retain the queued-renewal race, late connection quarantine, original drain,
  expiry boundary and actual local UI selection with an active child lease.

## 0.2.13 — fallback transition cache fencing

- Clear old normal-source selection/trial history on authenticated RC9 takeover.
- Fence the prior advisory caches even if a newly authenticated direct root
  arrives after the earlier scope was already withdrawn.
- Reset stale fallback retry scheduling; preserve explicit pins, source/lease
  expiry and real controller drain deadlines. Actual native regressions cover
  stale-history takeover and direct admission from an empty scope.

## 0.2.12 — leader recovery

- Fence expired or changed source state and discard old leader selection caches,
  pending fine associations and queued packets before fresh admission.
- Preserve explicit pins, enrollment, continuous counter and per-device offsets.
- Bound recovery admission credits to one per five seconds; keep authenticated
  deadlines and actual controller drain ownership unchanged.
- Handle exact duplicate incoming ACL notifications idempotently and quarantine
  valid capacity overlaps without granting service or faulting normal reception.
- Offline regressions cover loss boundaries, new-leader admission, pins, repeated
  reset throttling and duplicate/overlapping connections. These do not qualify RF
  failover latency, UTC accuracy or precision.

## 0.2.11 — normal BLE recovery from RC9 fallback

- AUTO reuses bounded 1.5 s / 30 s passive discovery and existing admission
  budgets instead of treating a six-minute fallback lease as exclusive selection.
- Retain fallback through NO_SOURCE and indirect root hints; successful fresh
  normal admission fences RC9 and drains its old periodic owner. Fallback never
  trains the normal clock. Explicit pins and original deadlines remain intact.
- Add native regressions for valid/expired fallback, scans, hints and pins;
  preserve GNSS isolation, fine capture and provisional timing adjustments.

## 0.2.10 — four-observation programmed-clock estimate

- W12 relay estimates average all four validated projections of the same
  programmed packet. Missing observations or spread exceeding2µs refuse the
  estimate; no residual is trimmed and no measured RF bound is asserted.
  Keep the existing callback/age/channel/source/expected-bank checks.
- Retain all four inputs in version4 sampled TX path records and label the
  programmed-clock mean separately from earlier single-bracket estimates.
  Preserve the previous behavior and allocation outside W12.
- Revise the provisional relay residual to +4,026 ns from separate narrow-map
  observations. The receive term remains +7,671 ns. Applying these terms to
  the changed estimator and other units/profiles remains an unmeasured transfer
  until a fresh hardware population is collected. No GNSS feedback trains BLE.
- Exercise complete/missing/inconsistent reads, integer rounding, unsigned
  overflow boundaries and version4 diagnostic capacity under ASan/UBSan.

## 0.2.9 — narrow fine-counter Bluetooth clock aperture

- Enclose the unchanged pinned ROM Bluetooth-clock read with two raw,
  driver-owned CURRENT latches. Validate owners before sampling and perform
  counter extension and coordinate conversion after the aperture. Keep the
  aperture and its fixed reader in instruction RAM.
- Preserve the production counter origin, missing/stopped-latch refusals,
  capture ownership, packet association, PHY checks and timing authority.
  No new RF timestamp or uncertainty bound is asserted. Existing phase terms
  remain disclosed and need a new hardware comparison after this change.
- Exercise wrap crossings, unavailable readers, invalid Bluetooth coordinates,
  missing completion, stale IRQ flags and stopped owners under ASan/UBSan.


## 0.2.8 — provisional relative-PPS phase offsets

- Apply +7,671 ns once to delivered W12 G1 clock copies, including retained
  estimates and relay input. Keep raw captures, frequency/phase fitting,
  causal quality, source envelopes and permission deadlines unchanged.
- Add +3,030 ns to the nominal RC7 ADDRESS projection. An existing explicit
  aggregate total supersedes this default residual. This is a relative-PPS
  combined-path adjustment measured with a T096 receiver's existing correction,
  not an independently identified TX or RX calibration. Transfer to other W12
  units and profiles is provisional and has not been measured there.
- Bind offsets into build receipts and disclose delivered receive adjustment
  in CRC status, PPS logs and version3 TX path companions. Preserve raw-relative
  PPS phase, corrected phase, jitter and unknown RF/UTC bounds separately.
- Check both clock backends for single application, unchanged raw fit/finalize,
  delivery/relay consistency, explicit-total precedence and arithmetic refusal.


## 0.2.7 — causal shadow clock drift prediction

- GNSS-enabled BLE50 and BLE100 builds fit bounded curvature after 32 consecutive captured PPS points;
  warm-up retains linear prediction. Non-GNSS profiles never enable shadow PPS. Use a centered integer
  fit and invert only the short relative counter interval, keeping UTC epochs
  integer. Limit acceleration to 20 ppb/s and retain prior-model availability,
  three-second expiry, missing-PPS resets and explicit invalid predictions.
- Label raw and mapped predictor methods in capture diagnostics. Held-out
  prediction errors remain separate from fitted residuals, BLE-relative phase,
  output UTC phase and physical accuracy. GNSS never trains the BLE clock.
- Add analytic positive/negative oscillator-drift checks for both counter rates,
  legacy controls, availability/expiry and excessive-acceleration refusal.
  Synthetic checks and saved-data replay are not hardware qualification.

## 0.2.6 — fine-counter shadow PPS mapping

- Enclose the existing GNSS group0 software capture with group1 CURRENT
  latches in the production fine-counter domain. Move counter extension,
  association checks and coordinate conversion outside the sampled aperture.
  Keep the bounded capture pair in instruction RAM and validate owners before
  the first latch, avoiding repeated owner checks between physical samples.
- Validate the GNSS channel, group, timer frequency and enabled state. Missing
  latches fail the map without substituting GPTimer time or widening its gates.
  Keep prior-anchor availability, expiry, mapping rejection and physical PPS
  coverage explicit. Label this population `FINE_COUNTER_BRACKET`.
- Exercise exact helper ordering, invalid channels, stopped latches and repeated
  hardware wraps with synthetic ASan/UBSan checks. These do not certify physical
  timing. Retain GNSS input-only wiring, no receiver aid, unchanged BLE fitting,
  source permissions, LoRa ownership and app-only maintenance behavior.

## 0.2.3 — source-aware RMS and AUTO recovery

- Show current LoRa link RMS on the Clock and Precision pages when LoRa supplies
  time. Label it LINK RMS and show fit warm-up or WAIT RX explicitly. The LoRa
  page labels its own current link RMS; stale fits cannot appear as live values.
- Keep BLE steering/lock diagnostics specific to BLE. LoRa's link residual is
  neither BLE synchronization RMS nor an independently measured UTC bound.
- Separate current coarse UTC permission from the original precision-model
  forecast horizon in AUTO's BLE-lock input. Short coarse renewals no longer
  reset continuous recovery; expired coarse permission, model/replay deadlines,
  quality gates and the180s recovery requirement remain enforced.
- Add actual native UI-source selection and short-permission boundary checks.

## 0.2.2 — independent LoRa timestamp reads

- Follow N30's independent LoRa-reader fix: remove BLE association/fence work
  from the LR2021 receive timestamp path. W12 retains MCPWM1 CH1 and its verified
  IRQ route, with a separate counter epoch/extension and constant-work reader.
  GNSS continues to own group0; no N30 GPIO or calibration is imported.
- Poll the independent counter while RX is active, including packet silence and
  hardware wraps. Unavailable counters fail closed without substituting BLE time.
- Expose the actual AUTO lock input and remaining transition time in the bounded
  status response. Keep the 180 s loss/recovery policy, 300 s no-time watchdog,
  source expiry, RX-only guard and original maintenance deadlines.
- Exercise independent origins, six-minute wraps/silence, BLE-reader separation,
  counter failure and peripheral drain with synthetic ASan/UBSan checks. These
  checks do not establish physical timing accuracy or hardware acceptance.

## 0.2.1 — W12 radio wiring correction

- Use LR2021 DIO8 / ESP32 GPIO14 for RX_DONE capture. DIO11 controls the
  GC1109 shutdown input and cannot also serve as the interrupt output.
- Enable the sub-GHz LNA with DIO11 high and DIO9/DIO10 low during RX, while
  keeping DIO5/DIO6 and the2.4GHz power rail low. Check each DIO command and
  allow100ms bounded front-end rail settling before configuration.
- Test authenticated wrong-emitter refusal separately from packet reception;
  transmitter enrollment remains an explicit exact-factory build input.
- Preserve fine BLE clock, GNSS group0/input wiring, RX-only TX guard, existing
  source deadlines, watchdog and maintenance drain.

## 0.2.0 — dual timing and sync-loss recovery

- Add the 300 s continuous no-synchronized-time restart watchdog; current valid
  BLE or RC8 UTC clears it, with original expiry and OFF/maintenance fences.
- Port N30's 180 s AUTO/KEEP ON/KEEP OFF policy and authenticated RC8 receiver to
  W12 LR2021. Share fine counter CH1 without taking GNSS group 0 resources.
- Add Precision and LoRa OLED pages, one-shot LoRa RX hold control and bounded
  ticket-bound commands; preserve Clock-page relay control and GNSS indicators.
- Pin public RadioLib 7.8.1, retain its source/license with build artifacts, and
  bind exact transmitter/enrollment to runtime identity. Receiver TX is blocked.
- Keep RF/UTC calibration unqualified; distinguish PDU191 current GR3/RC7 fine
  capture from legacy PDU159 descriptor phase and internal SYNC RMS.

## 0.1.23 — 23 October 2026

- Add an opt-in BLE100 fine-clock test profile using a continuous 80 MHz MCPWM1
  origin and a W12-specific RX-only GPIO16 route. Preserve group 0 GNSS capture,
  use one coordinate for all clock consumers and fail closed on counter faults.
- Port N30's dense, capture-frozen fitting and 1 ppm phase slew strictly below
  2 µs. Retain lock, causal-quality, source-expiry and downstream gates. Supported
  relay packets use the experimental RW falling phase convention; direct GR3
  remains descriptor-only. No RF/UTC calibration or N30 measured result transfers.
- Bind the fine selection, factory header, ABI and source closure into build
  receipts/runtime identity. Add bounded capture counters and actual-owner,
  counter, slew, shutdown and selected stack checks. Retain legacy defaults,
  LoRa OFF and separate hardware installation authority.

Copyright (c) 2026 Jonathan Yantis. MIT.

## 0.1.22 — 19 October 2026

Add the optional `--gnss-fast-map-diagnostic` build treatment for the verified
W12 GNSS profile. It brackets the supported MCPWM software capture with the
existing validated GPTimer latch. Physical PPS capture, midpoint conversion,
the full read enclosure and prior-anchor availability remain unchanged.
Records identify this treatment separately; a narrower bracket must be measured
on the installed image and does not establish its midpoint bias or UTC accuracy.

The option defaults off. Native identity, compiler flags, task/core settings,
private driver ABI and selected stack evidence bind the chosen treatment.
BLE reception, clock discipline, source permission and relay output retain
their existing behavior. This is a measurement change, with no offset correction
or BLE dropout repair claimed.

## 0.1.21 — 18 October 2026

Add a read-only production G1 PPS diagnostic on the explicit GNSS profile.
Capture records keep the physical raw/mapped PPS edge, prior actuator model,
root/boot/source/train scope, original permission and model availability,
empirical GNSS reference, and raw versus output-corrected modulo phase.
The existing strict R2 PPS metric remains separate. Later models, uncertain
activation, expired permission and unmapped edges remain unavailable.

Keep the existing source, replay, lock, controller and output gates, GNSS input
configuration and disabled GNSS aiding. Selected native stack evidence includes
the new snapshot and PPS callback paths with the original reserve. These records
support component measurements; they do not identify an RF timing bias, repair
BLE continuity or qualify independent UTC accuracy.

## 0.1.20 — 18 October 2026

Normalize every BLE100 estimated W12 publisher from its programmed packet-start
reference to the nominal BLE1M ADDRESS endpoint (800 local 20 MHz ticks, nominal
40 microseconds). Project both endpoints through the frozen clock model;
unsupported PHYs, future/overflowing endpoints and original source/age expiry
still refuse publication. This repairs a packet-reference mismatch, with actual
schedule-to-RF delay and absolute precision still unknown. BLE50 has no publisher.

Keep schema-1 aggregate profiles as totals relative to the original programmed
start. Decompose the nominal ADDRESS component and residual without adding the
reference change twice. Version-2 TX-path records expose raw, nominal ADDRESS
and emitted times plus their components. Existing profile provenance and scope,
GNSS inputs, receive fitting and timing/permission gates are preserved. See
[the reference explanation](../../docs/w12/tx-reference.md).

Production publisher-to-receiver/PPS regressions cover multiple identities,
RC2 forwarding, default and signed legacy profiles, slope/slew, PHY/source/age
refusals and counter rollover. The old source fails the same numerical case.
Host and native permission tests are synthetic; per-device hardware and
remaining relative offset/jitter need separate observations.

## 0.1.19 — 18 October 2026

- Hold an established downstream train and management discovery for 30 seconds
  through loss of parent lock or usable timing. Previously one quality dip
  immediately stopped PA, discarded child demand and changed the train.
- Withdraw corrections, frozen timing snapshots and READY immediately. Continue
  canonical count0 packets; only fresh accepted same-scope corrections can
  restore timing. Retain original child lease deadlines and require two seconds
  of observed recovery to reset the loss episode, so flicker cannot extend it.
- Keep startup lock, scope changes, explicit stop, faults, child expiry and
  actual controller/ACL drains separate. Add production native regressions for
  short loss, recovery, hold expiry, flapping, pending management, child expiry,
  scope/stop and unchanged two-second ACL drain deadlines. Hardware field
  behavior remains a separate check; estimated TX and UTC bounds stay unknown.

## 0.1.18 — 18 October 2026

- Separate direct BLE100 authentication from replay-clock maintenance. Renew
  after 225–240 seconds with a fixed six-minute session, reducing repeated
  uncertainty-triggered JOINs while matched GR3 timing continues.
- Maintain the coarse anchor only from a newly matched physical correction
  within the previous causal interval and the exact admitted scope. Retain
  initial JOIN uncertainty, capture enclosure, signed source/model expiry,
  the 250 ms uncertainty limit and unchanged owner/drain/retry bounds.
  Duplicate tuples, polling and held predictions cannot extend authentication.
- Add actual matcher and native receive-path regressions through renewal and
  hard expiry, legacy-cadence comparisons and stale/scope/source refusal cases.
  BLE50 and RC7 lease policies remain unchanged; hardware outcomes are separate.

## 0.1.17 — 18 October 2026

- Correct the generated profile macro consumed by the production config.
  Version 0.1.16 declared an enabled profile in its build inputs while the
  mismatched macro selected zero in the compiled config. Its strict console
  manifest guard refused that discrepancy; no applied correction is inferred.
- Execute builder-generated headers through the production config and emitted
  RC7/receiver timestamp path for default zero and signed enabled profiles.
  Compile-time assertions also bind every enabled generated field to the
  production config, and the old macro fails the regression. The offset scope,
  raw records, source/precision gates and unknown bounds remain unchanged.

## 0.1.16 — 18 October 2026

- Add an explicit per-device, build-time provisional aggregate-path offset to
  emitted RC7 estimated timestamps. It defaults to zero; enablement requires
  BLE100 estimated relay, the exact publisher and direct-root identity, boot
  and training source epoch, plus the existing valid BLE1M receive reference.
  An explicit opt-in permits unmeasured transfer across fresh epochs of that
  same root boot without transferring authority or a jitter guarantee. The
  multicast correction affects every receiver using that publisher.
- Freeze the offset with its publication and apply it once after the raw clock
  projection. Both raw and adjusted timestamps must remain inside the original
  signed source envelope. Raw captures, clock fitting, proof/hold/precision,
  source expiry, slots, parent selection and ownership deadlines are unchanged.
- Bind the profile, training receiver/source/correction and evidence hashes
  into the generated device header and build identity. Status discloses its
  configured identity prefix; capture-only companion records retain the exact
  raw/emitted tuple, effective profile, offset and capture identity without
  enlarging the fixed report payload. RF and UTC bounds remain unknown.
- Production sign/zero/scope/frozen-publication/expiry tests preserve unknown
  precision. Old unadjusted and double-application branches fail the sign
  regression. Residual jitter remains a separate observed statistic; applying
  an offset does not reduce jitter or identify RX versus TX latency.

## 0.1.15 — 18 October 2026

- Treat HCI Connection Parameters rejection (571) as a failed admission only
  for the exact normalized production request while it still owns an unadopted
  pending procedure. Retain the refusal, peer failure and existing retry/rate
  limits. Accepted ACLs, other errors, malformed parameters and other API sites
  retain their fault handling. Source/map expiry and drain deadlines do not grow.
- Add capture-only successful selected-TX observations, sampled every sixteenth
  event with a maximum of 60 per bounded capture. Records retain the frozen
  publication, source and map, estimated programmed tick, controller clock
  bracket and emitted correction. They explicitly report actual=0 and an unknown
  RF bound; no RF timing, calibration or protocol rule changes.
- Production regressions cover refusal containment, accepted-owner and other
  error controls, late callback drain at its original deadline, frozen TX tuples
  and capture budgets. Old production branches fail the corresponding negative
  controls. The underlying controller refusal and prior incoming-owner fault
  remain unresolved hardware causes; these changes do not qualify precision.

## 0.1.14 — 18 October 2026

- Install outgoing adopted-ACL termination ownership and its original deadline
  before the yielding public SDK call. A delayed CONNECT during that call may
  acknowledge the same exact terminating owner; it cannot restart GATT or extend
  the drain. Wrong handles remain faults and stale callbacks remain refused.
- Add fixed incoming relay-owner observation records for descriptor lookup,
  roles, handles, admission decisions, state/gate masks and original drain
  deadlines. They use the existing bounded diagnostic queue and main renderer;
  the ordinary status frame and source/quality/slot/ownership rules are unchanged.
- Reproduce the outgoing SDK-yield race in the production native adapter and
  retain missing-disconnect, wrong-handle and stale-callback controls. This race
  is separate from the observed incoming-owner site-2 fault; no incoming cause
  or hardware stability repair is claimed by these source changes.

## 0.1.13 — 17 October 2026

- Bound automatic GM precision trials to a full minute before seeking relays,
  including when authenticated packet delivery and FOLLOW remain healthy.
  Same-parent renewals and source changes cannot restart the trial; two observed
  seconds of the existing relative-lock/hold gate establish sustained success.
- Release discovery suppression after a failed trial without discarding a valid
  timing map. Prefer a fresh relay even when the GM has stronger RSSI. Defer a
  failed parent for five minutes so it cannot immediately reclaim a new trial;
  keep seeking if no fresh alternative exists. Explicit pins remain effective.
- Use the fresh lock-report time for subsequent advisory history checks; an
  older worker timestamp must not bypass failed-GM deferral during a relay lock.
- Preserve fast acquisition, fine hold, all authority/quality/expiry gates and
  controller/drain bounds. Add policy and production scheduling regressions for
  healthy delivery without lock, exact dwell, flicker, renewals, relay selection,
  discovery and retained lock. Synthetic tests do not qualify physical failover.

## 0.1.12 — 17 October 2026

- Clear acquisition phase continuously with a proportional slew capped at
  50 ppm. Within 1 microsecond, retain the existing 1 ppm fine slew. The
  previous fixed 1 ppm actuator could accumulate tens of microseconds while
  the frequency fit warmed up, then spend tens more seconds
  removing that backlog. No timestamp step or oscillator adjustment is added.
- Use the same phase law in delivered maps, completion rebasing, stale-fit
  continuation and relative forecasts. Start channel-aware fits after two seconds and at least eight repeated-channel
  differences. Acquire points at 62.5 ms until the first fit, then use the
  original 250 ms spacing, growing the same 64-point history toward its normal sixteen-second
  span. Retain the rate/scatter guards, all sixteen seconds of causal error history, source/replay/model deadlines,
  and lock/hold thresholds. Acquisition tails still delay lock until they age
  out; a faster actuator does not establish calibrated precision.
- Add both-sign acquisition/settled-hold regressions and exact fine-slew checks.

## 0.1.11 — 17 October 2026

- Separate direct BLE100 control from precision processing deadlines. Allow
  control replies up to one second in the queue, four seconds for initiation,
  500 ms connection supervision and GATT discovery through the original
  five-second authenticated exchange. Reject processing after that original
  exchange expires, even if the callback arrived earlier. Nonce, MAC, sequence,
  source permission and coarse-bootstrap uncertainty checks remain unchanged;
  a delayed membership reply supplies no precision measurement.
- Allow six warm direct BLE100 starts per rolling minute, with
  five-second spacing and 5–10-second failure backoff. Retain two starts for
  BLE50/RC7 and preserve history
  across parent changes. Deadline-aware direct retry jitter now reserves five
  seconds for the longer attempt and scheduling slack. This remains best effort
  within a finite replay lifetime.
- Preserve narrow warm initiation, precision-first queue drains, 50 ms precision
  worker age, 250 ms physical association, original signed/model expiry and
  relative-lock quality gates. Cancellation, stop, fault and update drain keep
  their original bounds and require actual completion.
- Add production-boundary regressions for delayed control versus stale precision,
  expired exchanges, longer control discovery, legacy/RC7 bounds and stop expiry.

## 0.1.10 — 17 October 2026

- Start direct BLE100 replay refresh at 100 ms uncertainty and urgency at
  125 ms. A failed transport followed by an authenticated unusable time reply
  can consume the prior 50-second reserve through backoff and the rolling
  start limit. Earlier refresh leaves about 75 seconds at 2000 ppm. Retain
  two warm starts per 60 seconds and every hard replay/source/model deadline.
  Repeated failures can still exhaust
  that finite context; JOIN acceptance alone does not renew timing authority.
- Bound warm failure jitter by the remaining replay time only for a reserved,
  still-live current direct precision stream. Keep the 20-second floor and
  40-second maximum, reserving three seconds for a two-second attempt and
  worker/closure slack where possible. Rolling start eligibility remains a
  separate gate; missing authority, RC7 and cold retry behavior stay unchanged.
- Exercise the combined retry policies with transport failure, unusable time
  and a third attempt. The former 150 ms policy fails the same bounded
  scenario. Keep BLE50's existing 100/125 ms thresholds and RC7 renewal intact.

## 0.1.9 — 17 October 2026

- Reserve a current BLE100 precision receiver during relative-quality dips,
  using its authenticated parent/path, live source/model/replay, working clock
  and physical delivery within 250 ms. Renew that same parent without broad
  discovery. Source/model expiry, missing reception, rebind and faults still
  release the reservation. Relative lock and downstream advertising retain
  their existing quality gates; scheduling never grants timing authority.
- Request 5 ms/20 ms initiation windows while that precision receiver is
  reserved. Cold acquisition keeps 20 ms/20 ms. Preserve the original attempt,
  exchange, supervision and actual cancellation/drain deadlines. These public
  controller requests do not establish physical RF priority or delivery.
- Refresh the receive clock reference before control work, and drain queued
  precision reports between relay, GATT and JOIN operations. All drains share
  one eight-report budget per worker iteration, replacing separate per-drain
  limits. Check report age and subsequent control decisions against fresh time after yielding SDK calls; keep the
  original 50 ms worker-age and 250 ms physical association limits.
- Add production-boundary regressions for quality dips, warm/cold initiation,
  expiry/fault withdrawal, SDK yields and total report budget. The previous
  implementation fails the corresponding ordering/reservation regressions.

## 0.1.8 — 17 October 2026

- Start continuous BLE100 direct-G1 replay refresh at 150 ms uncertainty,
  with urgency at 175 ms. The prior 200/225 ms thresholds left about 25 seconds
  before the hard replay deadline at the declared 2000 ppm drift allowance,
  less than the existing 20–40 second warm failure backoff. The new threshold
  reserves about 50 seconds for one failed two-second exchange, maximum
  backoff and a second two-second exchange. Two failed attempts or a longer
  source/RF outage can still lose lock.
- Keep the rolling limit of two warm connection starts per 60 seconds, the
  250 ms hard replay limit, signed source/model expiry, BLE50 thresholds and
  RC7 five-minute renewal/six-minute lease. Earlier control attempts grant no
  timing authority. A combined-policy regression covers accepted bootstrap
  uncertainty and rejects the old threshold with the same retry schedule.

## 0.1.7 — 16 October 2026

- Isolate GNSS-aid and command ownership status snapshots in separate non-inlined
  functions. Their full `R2Status` copies no longer remain in the main loop or
  parser frames while rendering another complete status response. The first
  attached-unit 0.1.6 candidate overflowed task main on its startup status request;
  build and native host checks had passed. The failed candidate was withdrawn.
- Keep the configured 12,288-byte main task stack. Build and standalone inspection
  now require retained GCC static frame measurements for selected main-task
  paths, with a 4,096-byte reserve for uncounted callees. Reject missing, ambiguous
  or dynamic frame evidence. A regression rejects the observed 11,216-byte
  nested status path. This check is not a complete call-graph proof or a runtime
  reliability claim; exact-unit watermark observation remains required. The
  historical `main_stack_free_words` field is byte-valued on the pinned SDK.

## 0.1.6 — 16 October 2026

- Keep an acquired direct parent and its periodic receiver through authenticated
  NO_SOURCE, unusable time, and foreign-root locator replies. Record zero-root
  NO_SOURCE separately; only a positive foreign root receives the 60-second
  follower deferral. Every old source, replay and corrected-model deadline stays
  unchanged. New scope still requires a fresh authenticated binding.
- After the first actual corrected receive, use 20–40 second jittered failed
  control retries and at most two connection starts in a rolling 60 seconds.
  The start history survives parent changes. Waiting for that budget cannot
  pause downstream capability advertising or its precision publisher. Actual
  ACL arbitration and the existing parent-lock/source gate still apply.
- Preserve the last physically corrected local model for OLED HOLD after source
  or replay expiry, with unknown error bound. This presentation estimate cannot
  authorize admission, extend a lease, train the fitter, advertise precision,
  or supply downstream timing. Explicit stop, faults and detected clock steps
  withdraw it. Current authority and relative quality expire independently.
- Add a passive 160-byte, eight-entry receive history frozen when the corrected
  model actually expires. The first frozen capsule survives recovery for the
  boot; later losses/reacquisitions are counted with detailed history unavailable.
  Bounded capture diagnostics retain authenticated,
  associated, mapped, stale and refused worker observations. Missing controller
  RF opportunities, DONE and CRC measurements remain unknown. Timer/controller
  ownership and the existing ordinary console frame size are unchanged.
- Retain the legacy five-minute RC7 renewal, six-minute lease, BLE50 client-only
  restriction, optional unqualified BLE100 estimated relay, and explicit GNSS
  indicator profile. W12 provides no USB timing stream or USB timing relay.

## 0.1.5 — 16 October 2026

- Replace the inherited C-3-only OLED factory guard with the generated exact
  device binding. Board 12 requires the explicit GNSS capability; unsupported
  board routes and mismatched factories remain refused before GPIO activity.
  The old guard made a correctly bound C-4 GNSS image stop before normal service.

## 0.1.4 — 16 October 2026

- Bind the GNSS lamp mode once in the shared indicator model, so full-screen
  and fast corner refreshes use the same physical-input policy. The 0.1.3
  full-screen refresh could briefly fall back to BLE activity during GNSS loss.

## 0.1.3 — 16 October 2026

- Add an explicit local Meshnology W12 L76K RX39/PPS41 indicator profile.
  Preserve GNSS-disabled defaults; neither the alias nor factory ID selects
  wiring. Bind the selected capability into the generated factory header and
  inspect its agreement with the actual compiler flags.
- Restore physical PPS / checksum-valid GNSS packet / fresh RMC fix corner
  indicators on that profile. Missing GNSS keeps these lamps dark instead of
  falling back to BLE activity. Actual GNSS presence still requires fresh data.
- Reuse the existing board-12 power/input route, with GPIO48 LOW and UART
  TX/WAKE/RESET high impedance. Send no GNSS commands or time aid. Keep GNSS
  outside the BLE estimator and source authority. RC discovery intervals,
  parent-lock admission gate, replay limits and precision train are unchanged.

## 0.1.2 — 16 October 2026

- Reduce continuous BLE100 direct-G1 JOIN traffic by moving proactive replay
  refresh from 100 to 200 ms of accumulated uncertainty, with urgency at 225 ms.
  Keep the original 250 ms hard replay limit, signed source expiry, source-loss
  recovery and BLE50's 100/125 ms acquisition thresholds unchanged. The remaining
  50 ms replay budget gives about 25 seconds at the unchanged 2000 ppm allowance
  for the existing bounded admission attempts; it grants no extra source life.
- This addresses direct G1 replay refresh observed on C-4; RC7's separate
  five-minute renewal and six-minute lease retain their existing constants.
  Relative clock lock, RF timing, UTC accuracy and long-term reliability remain
  distinct outcomes.

## 0.1.1 — 16 October 2026

- Both RC discovery advertisers (SID 12 SyncInfo discovery and SID 13
  capability/admission) request 100 ms: 160 GAP units of 625 µs. This matches
  the T096 RC setting. The previous W12 requests were 31.25 ms each; their
  combined nominal event rate changes from 64 to 20 per second, before
  controller scheduling and advertising delay.
- Hold both discovery advertisers and downstream periodic publication until
  the current authenticated parent has the existing raw clock lock: a usable
  corrected model, the current source/path and permission, sub-1 µs relative
  quality, and at least one second of projected hold. This is a development
  quality estimate, not independent UTC or output qualification.
- On lock or source loss, stop downstream advertising/publication, expire
  child demand and drain incoming admission using the original deadline.
  Preserve upstream reception and its clock estimator. Reacquisition requires
  fresh child admission and a new downstream train.
- Preserve the separate 62.5 ms (16 Hz) precision train and its existing
  parent-relative phase request. A locked relay can advertise capability before
  child demand, so admission can start the periodic train without a cycle.
- Keep RC7's five-minute normal renewal and six-minute admission lease. Poor
  delivery statistics alone no longer trigger repeated early admission while
  the current parent clock remains locked. Missing clock progress and expired
  admission still recover through the existing bounded paths. Direct G1 JOIN
  replay refresh and failed acquisition are separate from RC7 normal renewal;
  neither is relabeled as a five-minute operation. Signed source/model expiry
  and original replay bounds remain unchanged.
- Extend the reproducible permission runner with the existing native server
  owner fixture, using synthetic factory and parent-lock inputs. Check both
  discovery intervals at the NimBLE boundary and keep the independent periodic
  interval assertion. Physical admission, RF timing and reliability remain
  separate hardware outcomes.
  Server status `rs7` flag bit 8 reports current advertisement lock eligibility;
  it does not qualify actual RF transmission or absolute timing.

## 0.1.0 — 16 October 2026

Initial public-source successor to the selected W12 native G1/RC7 application.
See [cutover and validation scope](../../docs/w12/cutover.md).
