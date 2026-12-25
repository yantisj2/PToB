# T096 changelog

## 0.15.472 · PToB v1

- Refresh the build identity for the T096 common-image upgrade trial from
  0.15.471. The radio, clock algorithms, diagnostics and P1 storage layout
  are unchanged. Two T096 receivers completed the Chrome update
  from 0.15.471, protected flash readback, saved-plan setup and timing lock.
  One also completed an unchanged-application restart from DFU. These were
  functional checks without independent PPS measurement or a long soak.

## Unreleased

- T096 and HT1 common image 0.15.524 replaces the LR selection with
  experimental schedule 12. META stays on BW500. SF8 BW62.5 CR 4/5
  timing hops twice per 30 s slot. The first receiver build exposes raw
  phase to the PPS witness only. [Trial details](../../docs/t096/lora-profiles.md#lr62-trial).

- Adjust T096 SR receiver tracking for the five-second pair interval.
  Reduce sensitivity to individual capture errors while allowing the
  oscillator drift rate to change. The HT1 model, HF timing and radio
  schedules are unchanged. Replay checks do not establish field accuracy.

- Add common GM/RC images, USB provisioning, compressed time zones and fractional phase carry. Keep relay continuity bounded by authenticated source and map expiry.

- Disable both HT1 side-button wake inputs in System OFF. On HT1-1 with
  battery power, the operator verified that tapping either side button left
  the unit off and the dedicated power/reset button restarted normally.
  The application and display saver retain both controls. T096 keeps its
  original wake button.
- Restore host coverage for the RC advertising precision gate, USB reply
  clock fixture and native GM7 time-zone owner.

- Update HT1 motion and compass handling, GNSS setup, instrument and minimap
  views, and shared screen service tests. Include host coverage for sensor
  power transitions and orientation.
- Keep HV4-specific nomination grace separate from nRF52840 election policy.
  T096 and HT1 retain their GM7 priority and original confirmation rules.

- Give cold relay connections four seconds to connect and warm relay renewal
  up to twelve seconds on both T096 and HT1. The prior lease caps renewal,
  and an established relay can wait up to 625 ms for fresh source permission
  before replying. Preserve signed expiry and all timing qualification gates.
- Reserve one additional cold relay attempt per minute, with at least ten
  seconds since the last start. This gives an unbound relay a fresh admission
  opportunity when the ordinary two-start budget would delay setup.
- Compress long HT1 Fixed500 USB reply formats losslessly to fit BLE Proximity
  and the LoRa minimap in the same application partition.

- Preserve an automatic relay's acquisition and outage-recovery windows when a
  GM advertises. Handoff from usable relay timing requires eight seconds of
  repeated authenticated observations and a GM locator at least as strong as
  the relay's, with a minimum of −70 dBm. Keep recent failure cooldowns.
- Timestamp GM/relay selection history and locator deferrals with uptime so
  an admission or capture-clock restart cannot reset retry history.

- Require live PLL lock and a settled stream before RC discovery, corrections,
  USB publication and unicast service. Reject pathless relay offers during
  discovery and authenticated admission. Keep display estimates separate.
- Share mobile parent selection, timing history and power-saving controls
  across T096 and HT1. Include HT1 battery and hardware PPS indications.

## 0.15.469 — GM recovery and relay admission

- Survey radio energy during cold acquisition. Skip survey work during HOT
  takeover. Require 60 healthy seconds for initial GM admission and 15 for
  same-owner requalification after physical admission.
- Let a due RC7 rejoin run between attempts to synchronize a stalled periodic
  train. Keep the first synchronization attempt for a newly admitted train.
- Allow up to 300 ms accumulated correction age on HT1 through one admitted
  relay. The limit is exclusive. T096 retains its 250 ms precision ceiling.
  Label deeper local clock estimates separately from precision output.
- Keep the T096 moving clock visible indefinitely while timing is usable.
  HT1 retains display sleep and its external PPS indicator.

- Give cold relay connections four seconds to connect and warm relay renewal
  up to twelve seconds on both T096 and HT1. The prior lease caps renewal,
  and an established relay can wait up to 625 ms for fresh source permission
  before replying. Preserve signed expiry and all timing qualification gates.
- Reserve one additional cold relay attempt per minute, with at least ten
  seconds since the last start. This gives an unbound relay a fresh admission
  opportunity when the ordinary two-start budget would delay setup.
- Compress long HT1 Fixed500 USB reply formats losslessly to fit BLE Proximity
  and the LoRa minimap in the same application partition.

- Preserve an automatic relay's acquisition and outage-recovery windows when a
  GM advertises. Handoff from usable relay timing requires eight seconds of
  repeated authenticated observations and a GM locator at least as strong as
  the relay's, with a minimum of −70 dBm. Keep recent failure cooldowns.
- Timestamp GM/relay selection history and locator deferrals with uptime so
  an admission or capture-clock restart cannot reset retry history.

- Require live PLL lock and a settled stream before RC discovery, corrections,
  USB publication and unicast service. Reject pathless relay offers during
  discovery and authenticated admission. Keep display estimates separate.
- Share mobile parent selection, timing history and power-saving controls
  across T096 and HT1. Include HT1 battery and hardware PPS indications.

### Offline checks on 2026-12-15

The [host checks](../../docs/t096/build.md) exercised GM7 startup, source
time, failover, RC selection, delivery, publication, renewal and admission.
HT1 also passed its build-input checks and board-specific relay admission,
renewal and connection cleanup fixtures. These checks do not measure
radio availability or physical failover time.

## 0.15.426 — BLE proximity and receiver controls

- HT1 shows its current relay depth, selected timing route, RSSI and estimated
  packet loss. The passive scan can show four timing peers independently of
  admission eligibility. Peer positions remain stable, with smoothed signal
  strength and a short cache for scan gaps.
- Preserve the HT1 proximity view through 90 seconds without usable BLE time.
  BLE RX off opens the LoRa map immediately. Fixed500 uses compact USB format
  storage and bounded scan timestamps within the existing application limits.
- Add the BLE RX submenu and selectable upstream hop floor. Auto RC can try a
  consistently observed direct GM from a live relay, with fresh admission.
- Bound cold acquisition and renewal, and keep timing authority tied to the
  current authenticated source and path.

## 0.15.415 — Fixed500 receive timing and HT1 Shadow PPS

- T096 and HT1 Fixed500 RC share the guarded short-window holdover fit.
  Capture an optional SX1262 RxDone edge as a second witness. HeaderValid
  continues to supply the receive clock sample.
- HT1 accepts a receiver-specific Fixed500 event delay. The signed delay
  and uncorrected PPS phase remain available in diagnostics.
- In HT1 RC, keep the current BLE Shadow PPS window through brief timing
  gaps. Count stale projections and temporary LoRa samples as skipped.
  Loss of qualified PPS, a stream or epoch change, or a longer gap ends
  the window.
- [December 11 Fixed500 observations](../../evidence/lora/2026-12-11-fixed500/README.md)
  identify the installed builds and distinguish local PPS captures from
  compiled-servo replay. The T096 adaptive fit and second edge still await
  on-device testing.

## 0.15.410 — HT1 and mobile receiver updates

- Add Heltec Mesh Node T1 board support, a 160 × 80 landscape display, UC6580
  navigation setup, a local PPS LED, and an optional build-time minimap. The
  clock face prefers BLE reception bars and falls back to fresh LoRa RSSI.
- Apply the mobile RC search policy to both targets. Prefer freshly observed
  eligible parents after sustained timing loss and retain the current trial
  when no alternative qualifies.
- HT1 splits same-parent renewal into connection and authenticated exchange
  windows. Both remain bounded by the existing lease.

## 0.15.392 — Relay recovery and bounded ownership

- Keep the AUX buffer release fix and omit the bench-only ownership edge
  counters. The abort fixture still verifies exact node return and reuse.
- On the installed 0.15.391 image, TC-02's follower clock was valid in all
  24 polls over 120 seconds. The accepted-correction count advanced by 716
  and the holdover-expiry count stayed at zero. A retained transport-fault
  tuple was present and unchanged throughout the read-only check.
  [Field observations](../../evidence/ble-relays/2026-12-08/observations.json)

- Record the RC3/RC4 crossing and acquisition results, including both attempts that ended before measurement. [Four-board trial](../../evidence/ble-relays/2026-12-04/README.md)

- Require a successful payload upload for the current train before starting
  periodic advertising. Stopping an idle advertiser clears its prepared state
  so a slot change cannot reuse a packet signed for the previous train.

- Use a 750 ms local correction hold on authenticated RC3 and RC4 routes.
  Direct, RC1 and RC2 timing retain the 500 ms hold.

- Preserve the active local phase and outstanding slot survey when a fresh
  admission renews the same parent path. Reapplying an older retained slot
  could restart the periodic train during renewal.

- Pack the delivery snapshot fields more compactly within the existing image partition.

- Give a running relay up to four frames to answer an admission request on
  the same path when source permission briefly lapses. Keep the original
  connection and signed source deadlines.

- Return the two BLE AUX initiation nodes when the active exchange aborts.
  The queued abort and periodic timing paths keep their existing ownership.

- Place new RC1 trains on a phase that leaves a legal RC2 successor.
  Prefer a phase without a detected contender, then the weaker contender.

- Let automatic RC receivers roam from a relay to a consistently heard,
  authenticated serving GM. Keep RC1 preference within the relay candidates
  and require fresh direct admission after a handoff.

- Recover BLE periodic synchronization when cancellation or termination
  races the matching host event. Keep the original drain deadline and
  require the exact sync owner to retire before rediscovery.

- Wait for a queued relay admission reply when the same authenticated offer
  remains readable. Keep the original request age and connection deadline.

- Clear the retained relay transport loss timer on fresh, committed physical
  timing. Repeated evaluations of one original keep its drain deadline.

- Show the incoming RC3 or RC4 depth consistently on the main clock and saver.

- Add RC7 receive and relay support through depth four. Deep relays can wrap
  around to an existing phase. The cadence, RC1 and RC2 messages, and hardware
  timestamp association are preserved. RC3 and RC4 lab validation is pending.

- Bind the passive native inspector's application archive, two fault-owner audit
  objects and original report into retained bundles. Normal cleanup can then
  release other compiler output without breaking repeated NV ownership checks.
  Existing receipts and previously cleaned bundles remain unchanged.

- Align controller-fault and register-capture regressions with boot-local operational diagnostics:
  reboot clears every capsule word; durable crash evidence is tested separately.
  Refresh the initialization-order assertion and formatter fixture for shared
  diagnostic scratch, input servicing and the LoRa menu boolean.
  The UI closure fixture now distinguishes pending buffer release from the
  retained draw timeout. Deliver simulated shadow-page commands once when due,
  even when a display operation advances past their scheduled time, and allow
  the post-wake test to consume its third delayed PPS sample before stopping.
  Keep the production shadow assertions and require both page commands to run.
  These fixture corrections do not establish hardware acceptance.

## 0.15.375 — Commit recovered relay time before diagnostics

- Bind the signed source envelope and proof to the successfully disciplined
  clock map. A received correction alone cannot update the previous map's
  source permission. Publish a recovered map before emitting its recovery
  journal records, under the existing correction and source deadlines.
- Check map validity at the captured downstream train start, including when
  the owner reaches its slot late.
- Report per-channel periodic RX counters through read-only diagnostics. This
  retains channel denominators even when the timing journal wraps during loss.
- Native inspection accounts for the exact linked RX buffers, phase retry
  state and channel counters independently of the existing TZ and LoRa budgets.
  The minimum unallocated RAM stays at 1 KiB.
- Link the shared console formatter in the separate DC and PC images.
  Keep the BLE RX parking check in the GM7/RC backend that owns that control.

## 0.15.374 — Relay recovery under packet loss

- Reserve twelve controller RX buffers to reduce connection setup failures
  when matching advertisements arrive with fewer than four RX nodes free.
- Keep RC1 preference until sustained low packet delivery also costs usable
  time. Automatic RC can then try an authenticated serving-GM announcement.
- Cap the owner’s busy wait for a downstream periodic train start at 2 ms
  and defer missed starts by whole frames. Back off repeated out-of-slot TX
  starts so the owner can service upstream captures and admission.

## 0.15.373 — Prefer locally discovered RC1 timing

- Add an RC build option that ranks authenticated RC1 locators ahead of direct
  GM and RC2 locators. A serving-GM announcement cannot preempt the relay trial
  or a healthy RC1. If the relay is unavailable, normal bounded selection can
  still select another source. Admission, source expiry and replay checks apply
  to every choice.
- Start relay renewal at 180 seconds and use 20 ms ACL intervals for warm
  exchanges. This gives retries more room before the original 360-second
  context expires and more control events within each two-second attempt.

## 0.15.372 — Keep LoRa RX through RC BLE owner changes

- Keep the independent LoRa receiver and its existing timing fit active during
  RC BLE RX off/on and same-profile recovery. Changing the device role or
  entering maintenance still drains LoRa, and re-enabling BLE requires fresh
  authenticated timing.

## 0.15.371 — RC recovery from LoRa fallback

- Keep an admitted direct GM's periodic sync through brief correction gaps
  while RC can still search for another BLE parent. A selection scan records a
  failure only when the owner retires or replaces the parent.
- Retry a previously admitted direct GM after 10, 20 or 40 seconds, including
  when it supplied intermittent corrections before reaching sustained lock.
  Rediscovery still requires fresh admission. BLE timing expires on its existing
  deadline and usable BLE takes precedence over LoRa as soon as it returns.

## 0.15.370 — RF activity and receiver clock comparison

- Remove the GM Peer and Clock Quality screens. Page 2 shows recent BLE and
  LoRa protocol activity at a nominal 60 ms refresh interval.
- Compare the independent clocks on receive-only RCs. Evaluate the paired
  capture at render time and expire both fields at the earlier source deadline.

## 0.15.369 — Retain RC display through empty BLE carriers

- Track the last replay-checked physical BLE packet on the admitted path for
  short display continuity. A carrier without a correction can confirm that
  the stream is still present. It cannot advance the five-second display limit
  from the last usable correction or renew live timing.

## 0.15.368 — RC continuity during brief correction gaps

- Keep the existing BLE HOLD display selected for brief gaps when the same
  admitted BLE periodic stream is still delivering correction-bearing packets.
  End the preference on source change, admission or RX expiry, or five seconds
  without a usable correction. HOLD is display-only; live clock, precision,
  downstream relay and USB validity retain their original deadlines.

## 0.15.367 — RC BLE takeover and recovery

- Select fresh, authenticated BLE time immediately in RC. The fixed500
  return dwell applies to GM only. LoRa RX stays on and retains its fit for
  fallback. A pending LoRa display or PPS witness cannot override live BLE.
- Start periodic synchronization from the admitted parent address and SID.
  Drop timing-only reports from the management queue and retry transient
  controller refusal with a short backoff while admission is live.
- Fence late ATT results at connection teardown and the original admission
  deadline so they cannot reopen the exchange or admit stale timing.

## 0.15.366 — US and EU time zone display

- Display the pinned seasonal zone abbreviation on the clock face and analog
  screensaver, including the critical clock update path. The label follows the
  effective zone ID and displayed offset.
- Embed calendars for the major US and EU zones and extend automatic selection
  to EU member states and selected US territories. European cells use half-degree
  resolution. Ambiguous locations can use the manual-zone override.
- Store IANA names in the build-time manifest and pack the firmware's offset
  transitions and label references for the passive LoRa app partition.
- Save 656 bytes of writable PPS session state with exact packed histogram
  counts, retaining every bin, the full sample range and the current RAM gates.

## 0.15.364 — Earlier GM grant renewal

- Renew the GM's signed GR3 timing grant when 750 ms or less remain and the
  underlying source deadline has advanced past the old grant. Allow up to
  250 ms of serving margin within the existing 1.65 s wire limit. The renewal
  threshold accommodates the reported 623 ms tail to a first usable two-hop
  correction plus two 62.5 ms advertising intervals; it is not an accuracy
  bound. PPS freshness, physical pairing and authenticated restriction checks
  retain their existing limits.

## 0.15.363 — Client-initiated MTU for GM7 admission

- Let the joining client negotiate ATT MTU on an incoming GM7 connection.
  The GM still requires a sufficient negotiated MTU before discovery and keeps
  the original admission and authentication deadlines. This avoids starting a
  local MTU callback on the transient GM7 admission slot.

## 0.15.362 — USB workaround and explicit GM TX boot default

- Retain the optional PHY-awake USB workaround tested with LoRa TX. It preserves
  real bus suspend and USB source expiry, with higher suspended USB power.
- Add `--lora-boot-tx` for an explicit ordinary passive-slow GM boot default.
  It selects the same local role as the menu without changing configured mesh
  transmitter/priority, enrollment, source admission, caps or RC TX refusal.
- Restore normal System information and screensaver eligibility. Remove the raw
  USB register screen; read-only USB diagnostics and retained crash evidence
  remain available through their existing interfaces.

## 0.15.361 — USB PHY awake diagnostic control

- Add default-off `--usb-awake-control` for normal GM/RC images. It avoids PHY
  low-power entry while retaining actual bus suspend callbacks, USB source
  withdrawal/expiry, DMA ownership and fresh-host-frame resume. It does not drive
  remote wake. Suspended USB uses more power in this diagnostic mode.
- Bind the mode into the private build identity, receipt, native compile
  inspection, runtime status and separate artifact retention group.
- Test the actual generated suspend/IRQ bodies with repeated idle/resume cycles
  and causal negative controls. This isolates low-power entry as a candidate
  failure path; it is not a root-cause finding or hardware acceptance result.

## 0.15.360 — Host-frame USB resume candidate

- Observe fresh host SOF activity while suspended, including resume without a
  RESUME event. Request local PHY wake without driving remote wake, then fence
  endpoint processing and new DMA until USBWUALLOWED or host RESUME confirms
  readiness. Preserve latched endpoint events and restore the interrupt mask
  and caller's normal SOF policy after wake.
- Clear stale pre-suspend frames before arming the temporary SOF interrupt.
  Idle alone still permits low power. Close waits for an in-flight host wake;
  an unfinished wake remains visible to the existing USB health watchdog.
- Production-body host tests cover host frames, delayed/missing readiness,
  endpoint ownership, interrupt masks, legitimate idle and causal negative
  controls. The captured field suspend state motivates this candidate; it does
  not establish its physical trigger or sustained hardware acceptance.

## 0.15.359

- Deliver an already queued USB overflow-reinitialization event even when the
  driver is not ready. Previously the worker dropped its own recovery request.
  Production-body positive and old-behavior negative controls reproduce this
  defect; it is not established as the cause of the field TX-associated outage.
- Retain a distinct USB lifecycle observation in the existing 136 B capsule and
  append it through the startup-only journal after a surviving reset. Genuine
  fault evidence takes priority. No runtime flash write, automatic erase or
  new reset trigger is introduced; power loss before startup commit can lose it.
- Include NVIC pending separately from interrupt enable/mask in raw USB state.
  Keep System visible in the actual GM7 partial worker as well as the alternate
  worker, and test both predicates. Restrict display compilation layout to fit
  the unchanged application partition; radio/IRQ compilation is unchanged.
- Skip optional LoRa note snapshots and formatting while cached console DTR is
  closed. Retain latest-state reporting on reopen and queue-side close-race
  checks. Manual TX, RX boot defaults, menu controls and dial indications remain.

## 0.15.358

- Add a read-only raw USB state view to System for physical-button inspection
  when the console/control endpoint is unavailable. Uptime/reset remain visible;
  the GM7 production worker can still enter its normal screensaver, so button
  wake and System selection may be needed before a photograph. Normal
  TX/dial/menu pages add no sampling. No USB recovery policy, remote wake,
  runtime flash write or persistent automatic capture is added. This observation
  change does not establish a fix for the reproduced TX-associated USB outage.

## 0.15.357 — Explicit RX boot default

- Add `--lora-boot-rx` for passive slow GM/RC images. The designated
  transmitter can boot as a receiver while retaining manual menu TX.
- Bind the override into the build receipt, native inspection and watchdog
  identity. Preserve transmitter identity, airtime accounting and radio gates.

## 0.15.356 — Bound USB lifecycle and endpoint teardown

- Bound USB lifecycle waits and report failure through the existing retained
  watchdog path. Preserve real DMA ownership and endpoint buffers when a
  transfer cannot retire; a timeout does not authorize memory reuse.
- Fence readiness and control-transfer generations during detach/restart so
  an attached bus cannot inherit stale readiness and skip signaling startup.
- Exit suspended PHY state only for an actual close request, with bounded
  wake and parity-DMA completion checks. Explicit remote-wake provenance
  prevents a delayed local-close event from driving a host wake signal.
- Validate close/restart ordering with production-body tests, including
  suspended close, incomplete DMA and missing hardware readiness. These are
  fixes for reproduced software defects; attribution of the LoRa-associated
  physical USB outage and hardware acceptance remain open.
- Extend the offline resource audit to verify both string-formatting callback
  bindings and report direct USB worker/control roots and its stack budget.
- Limit compiler branch duplication in the UI service and console owner to
  fit the unchanged application partition without removing controls or guards.

## 0.15.355 — Detect USB freezes without queued work

- Observe hardware frame progress while USB is fully enabled and awake, even
  when no transfers are queued. A 30-second freeze uses the existing captured
  watchdog failure path. Suspend, unplug and ambiguous polling gaps disarm
  this check; normal idle suspend does not require periodic wake or reset.
- Distinguish hardware low power from the software bus-suspend state in USB
  health evidence and expose silicon errata applicability for diagnosis.
- These changes close observable recovery gaps. The LoRa TX-associated USB
  outage remains under investigation; this is not a confirmed root-cause fix
  or hardware acceptance result.

## 0.15.354 — Preserve admitted LoRa copy at conservative expiry

- Recognize expiry of the frozen LoRa capture cap even when the normal BLE
  permission remains live for a few more milliseconds. Retain only the prior
  admitted copy, within its original bounds, instead of restarting TX.
- Separate permission to construct expiry constraints from fresh publication.
  An expired candidate has no validity or authentication authority. Its raw
  capture and UTC bounds still restrict the retained copy, including after
  normal BLE expiry; tighter limits, context changes and stop fences remain.
- Reproduce the boundary failure with the production managed BLE producer;
  exercise fresh-quality refusals, changed domains, malformed permissions,
  overflow, tighter restrictions and non-renewal in producer/owner tests.

- Share identical follower quality/cap helpers and limit compiler branch
  duplication in the radio service to preserve the application partition.

## 0.15.353 — USB resume workaround candidate

- Enable the pinned Nordic driver’s silicon-gated anomaly 211 workaround.
  It preserves the supported workaround across the enabled USB lifetime for
  affected chips, covering host frame activity that resumes without a RESUME
  condition. Unaffected chips retain the existing enable/disable behavior.
- Share the existing JSON array encoder and boolean literals to fit the
  unchanged application partition, preserving diagnostic fields and bounds.
- Keep legitimate idle suspend, DMA/worker watchdogs, LoRa roles and source
  permissions unchanged. No periodic USB reset or forced wake is introduced.
- This is a candidate for the recurring USB outage, not a confirmed hardware
  root-cause finding or acceptance result. Offline formatter/role stress did
  not reproduce memory corruption; physical suspend/resume validation remains.

## 0.15.352 — Fence tighter expired candidates

- Preserve the previous admitted LoRa map only when the expired candidate
  would not shorten either its capture interval or UTC permission. A tighter
  authenticated restriction still stops transmission, even when discovered
  after the candidate expires.

## 0.15.351 — Preserve admitted LoRa source across candidate expiry

- When a selected-BLE candidate expires between producer validation and LoRa
  admission, discard it without withdrawing an unchanged, still-valid admitted
  copy. The existing copy retains its original bounds; it is never renewed by
  the expired candidate. Context changes, invalid captures, revoked authority
  and expired retained copies still fence transmission.
- Retire the temporary withdrawal-gate field after capturing the live path;
  existing caller/counter diagnostics remain.
- Exercise the production owner against the failing expiry race and hard-fence
  negatives, alongside the existing scheduling, airtime and role regressions.

## 0.15.350 — Retained LoRa interruption cause

- Retain the source gate at the last actual TX source withdrawal alongside its
  caller address. Later READY snapshots and repeated absent-source polls cannot
  overwrite the cause. This is diagnostic evidence; source permissions and radio
  scheduling are unchanged.

## 0.15.349 — USB suspend continuity

- Do not infer a disconnected pull-up from USBPULLUP while the controller is
  in low-power suspend: that register is inaccessible in this state. This
  prevents an idle host suspend from falsely triggering the USB watchdog.
- Preserve detection of pending work, DMA stalls, missing readiness, disabled
  hardware/IRQ and a missing pull-up while awake. Manual LoRa role and RX boot
  default semantics remain unchanged.

## 0.15.348 — LoRa transmitter status screen

- Give TX a dedicated LoRa page: source, completed local timing pairs, last-pair
  age, restart countdown and charged airtime in the rolling hour. Replace
  receiver clock/META placeholders and the RF page's misleading TX NO CLOCK.
- Distinguish source wait, restart wait, airtime limit, disabled, fault and stale
  snapshots. Keep RX presentation, dial mast, radio policy and RX boot defaults.
- TX counters describe local sends, not receiver delivery or UTC accuracy.

## 0.15.347 — Manual LoRa roles

- Add a LoRa submenu with RX, GM-only TX and Back. Preserve designated-TX and
  listener-RX boot defaults, existing timing/source guards and the TX dial mast.
- Close the physical radio before role changes; retain TX accounting/cooldowns
  and per-emitter replay floors. Separate RX and TX storage prevents role changes
  from overwriting these records. Ordinary slow RX accepts authenticated field
  emitters (four retained identities per boot); older pinned RX images need updates.
- Keep the application partition and stack reserves unchanged. Share compiled
  display helper bodies and compact identical diagnostic boolean strings to
  accommodate the controls.
- Validate with production menu pixels, button transitions, actual-owner role,
  replay, timing and TX-indicator regressions plus native resource inspection.
  These checks do not establish field range or independent UTC accuracy.


## 0.15.346

- Observe held USB DMA independently of worker events. Suspend no longer masks
  pending control work, latched SETUP/RESET or stalled DMA; ordinary idle suspend
  and unplug remain exempt. Capture DMA endpoint, progress, regulator, peripheral,
  pullup and IRQ state in the existing USB fault capsule. Also recover inconsistent
  powered PHY state. Read-only UHW1 request0x58 exposes the same health fields
  and errata199 applicability for live comparison. The observer neither retires DMA nor reuses its buffers.
- Compact unsolicited LoRa notes to state, source, pair age, completion and error
  fields. Detailed counters remain in `lora`/`lora-diag`; note cadence is unchanged.

## 0.15.344

- Count only USB worker dispatch as health progress. Freeing queued events
  during interrupt-side overflow recovery cannot hide a blocked worker.

## 0.15.343

- Observe queued USB work and latched hardware SETUP/RESET independently of the USB worker. After 30 seconds
  without a completed event while attached, powered and not suspended, retain
  `USB_FAULT` with USB state, completed-event count, EP0 generation and frame
  counter, then let the existing hardware watchdog reset the MCU. No driver
  lock, peripheral reset or DMA-buffer reuse occurs in the observer. Idle,
  unread CDC output, unplug and suspend do not arm this recovery. This covers
  stalled queued work; it does not establish a fix for every USB failure.
- Preserve the first terminal watchdog decision after a LoRa observer fault.
  Capture original owner errors before stopping instead of replacing them with
  generic EIO during the later main-loop poll. The recorded hardware stage is
  the last observed stage, not proof that this operation caused an owner error.
- Retire temporary `lab_source_hold` console instrumentation after the source
  shortening diagnosis; source bounds and admission behavior are unchanged.

## 0.15.342

- Remove the temporary last-shortening diagnostic after capturing its cause;
  retain the original startup/stop counters and memory budgets.

- Clear the LoRa receiver's listening flag when the driver retires RX, before
  validating its physical timestamp. A rejected stale packet now rearms
  continuous reception instead of leaving the radio idle with a stale flag.
  Invalid packets still supply no timing or admission authority.
- A production-owner regression reproduces the previous stalled receiver and
  verifies rearming after rejection. Hardware acceptance remains separate.

## 0.15.341

- Give direct-BLE LoRa formulas a fixed conservative original-expiry cap from
  their first publication. Tiny authenticated expiry restrictions no longer
  introduce the clock-conversion guard as a sudden capture-deadline reduction.
  Current tighter data bounds still clip and fence transmission. No lease,
  holdover window, hardware cancellation guard or mesh policy is extended.
- Actual authenticated producer tests reproduce the previous restart trigger
  and cover both tiny and material restrictions. Hardware/USB reliability
  qualification remains separate.

## 0.15.340

- Add bounded, read-only last duplicate-source shortening deltas (low32 capture
  ticks and UTC nanoseconds) to the slow LoRa diagnostic. Timing authority,
  radio admission and expiry behavior are unchanged; hardware diagnosis pending.

## 0.15.339 — refresh direct-GM source permission independently

Convert progressing authenticated direct-GM source expiry through the last
accepted physical pair, with the existing conservative clock-conversion guard.
A new header can renew source permission without changing the servo or renewing
the 1.5-second accepted-pair lifetime. Tighter grants retire older permission;
late corrections cannot undo that retirement. A changed UTC offset requires a
new context. Immutable source origins retain their original absolute expiry.

Fence in-flight PT publication across CONTROL context changes and stop/resume,
and clear old association/permission state before the next job. Ordinary
same-context CONTROL refresh preserves the model. Host tests cover the actual
authenticated receive path, stale/tighter grants and CONTROL interleavings.
Hardware reliability and independent timing accuracy remain unqualified.

## 0.15.338 — keep delayed fixed500 SYNC inside the slot

Give the staged fixed500 SYNC up to 2.7 seconds of launch slack within
the existing 15-second frame. Continuous fixed-channel receivers
authenticate the actual captured pair. The source lease, FOLLOW interval
and airtime accounting still gate RF.

The .338 native build and focused host checks passed. The aggregate host
suite still has fixture failures reproduced on the previous public revision
in controller diagnostics, health register capture, watchdog profile, the
LoRa UI worker and native reply.

A separate 47-minute local run on .337 recorded 90 received pairs, eight
META announcements, four missed slots and nine brief BLE expiries bridged
by LoRa holdover.
Both devices stayed on their original boots during that run. Six USB
reopens and 160 control requests succeeded. The operator ended the run
early. Hardware behavior on .338 and absolute holdover error remain open.

## 0.15.337 — wait for the USB crystal before connecting

On USB attach, wait for both VBUS readiness and the asynchronous crystal
request before enabling the pull-up. Keep that wait bounded on the USB worker.
A detach arriving after a canceled attach leaves the controller disabled.

## 0.15.336 — consume late fixed500 transmit completions

Recognize a captured TxDone after a delayed worker poll. Validate the
hardware airtime and the original launch epoch before reconstructing the
completion time. FOLLOW still uses its original RF and source deadlines.

## 0.15.335 — recover transient GNSS UART line errors

On native GM7 images, invalidate the local GNSS source when the UART reports
a line error and rearm RX after the driver acknowledges disable and releases
both DMA buffers. Preserve the capture domain for independently admitted BLE
and LoRa timing. Missing drain acknowledgments, exhausted recovery and
driver failures still use the existing terminal recovery path.

## 0.15.334 — recover a missed GM7 clock bracket

Skip a GM7 worker cycle when the local clock bracket is temporarily
unavailable. Retry with a fresh bracket on the next cycle and keep all
original timing deadlines. A capture fault or a changed counter generation
still stops the owner. An explicit stop still drains without a bracket.

Start USB on an already-ready VBUS after a warm reset, including when the
original power-ready interrupt has already been consumed.

## 0.15.333 — fixed500 bounded boundary-clock continuity

When upstream BLE timing naturally expires, keep the last qualified LoRa
clock fit through its existing bounded holdover on the same authenticated
source, train and capture. A fresh qualified correction replaces the fit.
Control withdrawal, context changes and expired holdover still fence RF.
The original BLE timing deadlines stay in effect.

Stage fixed500 SYNC as soon as its reservation and radio state permit.
Program the fixed RF parameters once per hardware start. The original
physical launch and completion deadlines still apply.

## 0.15.332 — recover the next fixed500 precision slot

Allow a staged SYNC to use the remaining part of its original physical
launch pad. When that pad is exhausted before SetTx, retire the unlaunched
pair and retain the next slot without restarting the radio. Preserve the
reservation debit and the existing restart rules for source loss or an
ambiguous hardware launch.

## 0.15.331 — bounded fixed500 SetTx submission

Keep the four-byte scheduled SetTx submission together across thread
rescheduling. Interrupts remain enabled, completion waits remain preemptible,
and the physical source and finish deadlines still gate the NSS commit.

## 0.15.330 — fixed500 META retry and USB recovery

Use a 360-second META interval in fixed500. A skipped or unsuccessful META
stays due on the next eligible 30-second slot. Successful completion sets the
next due slot. The precision grid, receive lease, and rolling airtime cap
remain in effect.

Use the original finish and source deadlines to decide whether a completed
scheduled SetTx transfer can still launch. An unscheduled command retains its
local precommit deadline.

Retire the old EP0 generation at the USB RESET interrupt so a following SETUP
survives deferred reset processing. Bound orphan bulk OUT draining to one
packet and release the transfer slot when an OUT rearm fails.

## 0.15.329 — LoRa SetTx precommit timing

Start the local SetTx precommit budget at SPI submission. A worker delayed
before submission can still use its original slot if the source and finish
checks admit the complete packet. Preserve the bounded abort and radio drain
for expired submissions.

## 0.15.328 — screensaver wake on LoRa TX interruption

Wake when the active LoRa timing train drops out, including when BLE or local
GNSS still supplies valid time to the clock face. Use the same completed-train
and cadence checks as the LoRa TX icon.

## 0.15.327 — screensaver wake on clock events

Exit the screensaver before scheduling urgent display updates when clock
eligibility is lost or the timing source changes. Return to the front clock
and restart the five-minute idle interval. Explicit page selections wake
directly to the requested page.

## 0.15.326 — urgent display arbitration

Allow already-urgent bounded time/PPS work to reach arbitration without an
optional base-priority handoff. Keep recovery, shutdown and optional formatting
at their original safe priority. Bounded normal-GM and Saver windows retained
all eligible PPS on/off commits; qualified follower-load digital observations
include over100ms tails. Earlier startup misses and source/page transitions
remain separate. These windows do not establish endurance, optical scan timing,
independent UTC accuracy or fleet acceptance. Serving GM remains excluded from
independent shadow self-comparison.

## 0.15.325 — bounded raster work and attempt evidence

Use pixel-equivalent palette spans and shared clipping while retaining the
80-attempted-pixel checkpoint bound, ordinary abort cleanup and original SPI
ownership/deadlines. Add a bounded on-demand last-attempt stage/result scalar.
The first image restored digital progress but still had excessive retirement
lateness; that failed observation is retained rather than treated as acceptance.

## 0.15.324 — critical regions and always-available PPS lab

Separate front digital seconds, actual local PPS and urgent clock-loss work from
opportunistic background strips, using one UI thread and the existing buffers.
Mandatory clock/input logic, BLE analog-loss grace, separate LoRa HOLD and
boot-local TZ behavior remain independent of frame throughput. Per-region
completion never fabricates a whole-page or analog ACK. Initial hardware
performance failure is retained.

Keep the independent PPS lab in ordinary images. Flatten all eight pending IRQ
records losslessly, retain completed raw witness records and populations, share
integer moments/serialization work, and preserve the original1043-bin percentile
semantics and tails. No runtime PPS flash write or clock-discipline feedback is
introduced. Nonempty independent hardware comparison still requires an eligible
nonself source; absent input and late-association ambiguity remain explicit.

## 0.15.323 — read only the diagnostic data needed

- Read the existing UI error, maximum frame duration and missed-frame counters
  under the same mutex for fault diagnostics. Preserve their capture cadence
  and record bytes while avoiding unrelated logical-status projection.
- Read main-owned logic-due fields directly in main. Keep the exact context,
  source-hint, cadence, expiry and held-clock decisions; the optional worker
  continues to write only descriptive model names.
- Retain all .322 reductions and .320 display correctness fixes. Offline
  verification remains distinct from display throughput and hardware acceptance.

## 0.15.322 — skip unchanged diagnostic and publication work

- Bound passive-LoRa console snapshot/projection polling to once per second
  independently of its existing state-change/minute note and retry intervals.
  Essential event capture, watchdog observation and timing owners are unchanged.
- Avoid the UI publication mutex for an unchanged main-owned context tuple;
  actual context changes retain the same serialized flags/revision publication.
- Skip the LoRa worker priority setter when its effective priority already
  matches the required normal/drain priority. Real transitions and external
  stop promotion retain the existing priorities and two-millisecond sleep.
- Return the unsuccessful .321 global timeslice experiment to .320 configuration.
  Preserve .320 descriptive-cache, fresh frame-commit and truthful close fixes.
  Offline preparation does not establish CPU savings or display acceptance.

## 0.15.320 — stable descriptions and truthful render/close state

- Keep descriptive root/upstream/coordinator names by actual factory identity
  in the existing model. Routine timing refresh, temporary metadata absence,
  permission expiry, owner backlog and dropped frames do not erase learned
  names. Actual source replacement switches to its alias or fresh trusted name;
  independently selected LoRa names remain keyed to their emitter. Descriptions
  grant no clock permission, and current logical time retains original expiry.
- Evaluate the current owned model at a fresh time inside the frame commit
  mutex. A higher-priority same-source publication after physical frame end no
  longer falsely clears drawn time or suppresses completed analog acknowledgment.
- Separate last optional draw error from actual display close result. A returned
  synchronous draw failure closes successfully only after CS recovery and PWM
  off succeed; init/GPIO/CS/PWM failures still block closure. Add on-demand
  `ui_close_result` without new state or stream. Keep the SPI250ms deadline.
- Offline preparation and native proofs remain distinct from field acceptance.

## 0.15.319 — logical clock maintenance independent of frames

- Maintain presentation source/time, original owner deadlines and logical hold
  histories from the main timing loop, independent of optional render demand,
  owner backlog, LCD initialization and frame errors. Names, peer detail,
  RF comparisons, calendar and SPI remain optional worker work at priority9.
- Same-context clock renewals do not alone cancel frames. Completed analog
  pixels can seed the existing500ms visual-loss history only against a current
  owned projection with unchanged source/control/policy generation.
- Add compact on-demand `ui_logic:[age_ms,flags]`. This describes the current
  logical snapshot; existing `ui_input[0]` remains the last completed frame's
  model timestamp. Neither field establishes UTC/output accuracy.
- Offline preparation only; hardware acceptance remains separate. Original
  SPI250ms deadline, timing policies, input rules and fault retention remain.


## 0.15.318 — independent input sampling

Sample the unchanged button/debounce/menu rules on a bounded20ms main tick.
Heavy visual projection and rendering remain opportunistic. Preserve GPIO
sampling through LCD initialization/render errors, original virtual-control
readiness, wallclock help/menu/grace policies and SPI ownership/deadline.
The317 qualified-load menu-tap failure is retained; this candidate requires
its own runtime canary.



## 0.15.317 — balanced UI opportunities

Use the existing priority9 GM workqueue yield boundaries for UI progress.
Main, precision, supervision and urgent LoRa drain retain precedence; explicit
UI phase yields occur outside SPI ownership. Admit coalesced visual models
while owner work is queued, and defer during execution/backlog/transitions.
The earlier all-idle admission and priority12 choice failed the316 hardware
canary. Preserve that failure and all existing source, grace, DMA and deadline
guards. Fresh same-revision RC owner-projected display HOLD keeps only its own
original deadline and existing analog policy. This candidate remains unqualified
until its own runtime canary.


## 0.15.316

- Coalesce optional GM/RC visual models at display cadence and defer them while
  radio/control work or a profile transition is pending. Preserve the main
  thread's existing profile ownership and input wallclock deadlines.
- Run the display worker below timing and LoRa owners. Calculate visual
  histories and drawn predicates outside its mutex, discard obsolete renders,
  and retain the original SPI deadline and owned-buffer retirement.
- Fence cached source permissions independently of optional model work; hints
  only withdraw availability. Preserve BLE visual loss grace, independent RC
  LoRa HOLD, and boot-local timezone preference. Read poweroff/closure through
  small atomic views.
- Offline synthetic/native checks establish code and resource bounds; physical
  stability, timing accuracy and endurance remain unqualified.

## 0.15.315 — identify the first failed RC check

A failure-only four-byte scalar records the check site after the original EIO
decision. Accepted watchdog context carries that typed site in existing detail
bits; the build retains a source-bound compiler map for offline decoding.
Missing metadata stays unknown. Fault, reset, admission and expiry decisions are
unchanged. No new fault slot, runtime flash write or periodic stream is added.
The scalar advances owner provenance only after the existing join/reset admission
gates. A delayed old winner cannot relabel a new owner, and the copied status carries
the same diagnostic generation so a cross-owner read remains unknown. A rare
configure mutex protects only the original final status/name publication. Provenance exhaustion
keeps annotation unknown until reboot; it never blocks a fault or reset.


## 0.15.314 — thread-only UI synchronization

Replace the UI state spinlock with a priority-inheriting thread mutex so model,
hold and calendar calculations leave radio interrupts enabled. Display I/O,
sleeping and timing/source permission remain outside this synchronization change.
This candidate derives from 0.15.310 and preserves its durable CPU/watchdog fault
capture. It does not include the pending LoRa, USB or fault-detail candidates.
Hardware stability and the cause of the observed backend/controller faults remain
unqualified; offline checks are recorded with the local candidate artifacts.

## 0.15.310 — GM BLE failure retires the LoRa watch

After a GM-profile BLE source loss or authenticated replacement, discard the
old LoRa timing/display maps while retaining receive activity, authenticated
META/TZ and replay floors. Remain in BLE acquisition/election until a fresh
normal BLE clock, qualified local GM takeover or an explicit RC switch. RC
fallback and HOLD remain unchanged. The GM precision page always shows native
BLE/GM timing; the separate RF page still observes both radios. This adds no
LoRa election authority or clock/lease extension.

## 0.15.309 — boot-only durable fault records

Append pending CPU and distinct watchdog/reset context before radio startup.
Sixteen512B diagnostic slots preserve occupied/torn/foreign data with no erase
or runtime writer. Verified commit/readback acknowledges RAM; full-record
deduplication avoids repeated saves. Full storage keeps RAM pending and reports
failure. Bare observations preserve raw reset flags with unknown prior context,
without fabricating a CPU frame. Add bounded read-only0200–027f journal chunks
and CPU/watchdog result/slot fields. Operational timing/profiles stay volatile;
cross-image SRAM survival and a hard500ms driver-call timeout are not guaranteed.

## 0.15.308 — fault-only reset evidence

Retain the existing bounded watchdog and CPU crash records in reset-surviving
RAM. CRC, schema, exact source/private build and factory checks gate diagnostic
readout; prior boot identity stays explicit. The first valid pending CPU record
is preserved across resets. RAM survival is conditional; no flash writer,
operational clock/profile restoration or watchdog policy change is included.
The separate 256B fault capsule remains current-boot only.

## 0.15.307 — restore historical BLE analog eligibility

Restore the pre-LoRa BLE dial rules by removing the later local-hold analog
exception. The original 500ms anti-flicker interval and all map, scope,
qualification and render-time expiry rules remain unchanged. LoRa display and
HOLD rules are unchanged. Cached BLE UTC can no longer keep the dial visible
for the 120s observation window after native timing is lost.

## 0.15.306

Restore BLE acquisition presentation when the independent LoRa watch is only
estimated or held. Qualified LoRa still observes the existing BLE return dwell.
The RF page again shows BLE-minus-LoRa DELTA ns and delivered-rate PPB from a
single hardware capture, including provisional values marked EST. Unknown rates
and expired clocks remain explicit. These read-only projections run only while
the RF page is visible and add no timing or source authority.

## 0.15.305

Keep authenticated CONTROL scope separate from independently published precision
timing scope. Ordinary precision refreshes no longer overwrite CONTROL identity
and trigger repeated merge withdrawals. Real source/context replacements and
withdrawals retain their fences. Distinguish atomic snapshot refreshes from
sustained reception outages in the bounded causal history.

## 0.15.303

Allow the new causal-history read-only pages through the actual bounded command parser. Capture-enabled GM7 accepts pages0–13; ordinary GM7 remains0–9 and legacy GM remains0–4. Boot/source/factory binding and reply limits are unchanged.


## 0.15.302

Add bounded producer-side loss, cause/context change and recovery evidence for the GM7 direct BLE timing channel. A first-loss-since-boot summary and per-episode onset survive recovery and timing-journal overwrite. Read-only pages and sparse idle-only console notes expose original HF/kernel/source bounds and authenticated origin context. Timing models, permission/quality gates, radio/PHY and maintenance policy remain unchanged; this is diagnostic visibility, not a stability or UTC qualification.


## 0.15.300 — coherent follower refusal diagnostics

`gm 09` describes the current control scope, PT input grant, published clock
scope and progressing authenticated header at one query capture. Readable
causes distinguish capture continuity, physical map life, matched signed data
permission, control binding and published estimator state. Kernel microseconds
and HF ticks/epochs remain explicitly separate; unavailable signed-origin
expiry and the separately sampled LoRa return owner are marked as such.

One descriptive 8-byte deadline accompanies the existing PT publication. It
never enters clock reads, source exports, leases, selection or model updates.
Query formatting runs after the existing service/PT locks are released. Radio,
capture ISR, authentication, physical life, permission and quality policies
remain unchanged. These diagnostics establish no independent UTC accuracy.

## 0.15.298 — separate BLE observation from LoRa transmission exports

The fixed500 direct GM7 receive owner observes its existing authenticated,
qualified BLE clock and original permission deadline directly. It no longer constructs a hypothetical
LoRa transmission export on every BLE worker pass. Actual transmitter exports,
source leases, delivered maps and physical map life retain their existing gates.

Unknown and nonbroadcast parent paths cannot enter this direct observer.
The local return observer binds the immediate parent and root identities/boots,
source epoch, transport train and both capture generations. RX OFF or disabled
service fences observation and avoids receiver-only work; late observations cannot
readmit it. This local scope is not a wire context or timing authority.

Actual-owner tests retain return hysteresis and real withdrawal. A900-packet
authenticated producer replay compares the complete BLE model, UTC and permission
trajectory with observation enabled and disabled. Physical reception and source
availability still require their separate hardware checks.

## 0.15.297 — BLE return ownership and reception diagnostics

Apply the fixed500 receiver's30s qualified BLE return dwell only while LoRa
owns the watch. Once the common owner has selected a valid BLE clock, a
separate LoRa-export quality refusal no longer sends that clock back through
the return dwell. Actual common-clock loss or expiry still selects fallback
immediately and requires a fresh qualified return. The actual owner regression
retains both cases, including refusal, export withdrawal and real clock loss.

The read-only precision reply exposes cumulative capture outcomes and last
event tuples to distinguish controller reception, CRC and capture failures from
clock-permission expiry. This adds no timing authority or freshness extension.
Host checks establish the selection behavior; physical BLE stability remains a
separate measured requirement.

## 0.15.296 — early receiver time and durable field display

Fixed500 RX displays its first authenticated physical pair immediately and
measures causal prediction error from pair two. PRED RMS uses the latest eight
known pre-update errors; diagnostic totals retain the complete context
population. Acquisition and held state stay in the analog area, with the
original digital clock and measured-error footer intact. Pair/error ages expose
missing receptions instead of hiding time behind the qualified-fit requirement.

Separate the boot-local authenticated META/TZ cache and human observer from
live timing grants. Same-context authenticated pairs remain observable after
META expiry; cached metadata cannot renew precision, shadow PPS or export
authority. Same-context META refresh preserves observer history. Genuine context
replacement, OFF, capture discontinuity, withdrawal and faults fence timing and
require fresh admission. Long RF gaps retain an advancing estimated digital
watch, source description and aged errors. The original qualified receiver,
transmitter behavior, airtime, stack and mutable-memory ceilings remain bounded
by their existing contracts. Host tests and previews do not qualify hardware
accuracy or field performance.

## 0.15.295 — causal LoRa clock-error visibility

Label the overlapping LoRa sample statistic FIT RMS. It is not the error of
the delivered clock at a future packet. Console `pair_prediction` reports a
separate signed error of the previously delivered map at the next accepted
physical SYNC event, measured before the new FOLLOW updates the fit or map.
The original context, capture and physical/META deadlines still apply. Unknown
predictions and clipped signed values are explicit. This instrumentation changes
no clock discipline, timing selection, train schedule or source authority.

The RX measurement reuses role-exclusive diagnostic storage, preserving the
existing static RAM budgets and the meaning of TX-only source-window fields.

## 0.15.294 — independent receiver displays and reconnectable USB maintenance

Keep the qualified LoRa diagnostic clock visible alongside BLE on the RF page
in both GM and RC, without changing the selected primary source or feeding the
LoRa witness into BLE. Acquisition shows WAIT META, WAIT PAIR, actual fit span
and pair count, or PAIR GAP. Learned source identities use the full registry
binding before the hexadecimal fallback. RF-page help opens at1.5s, with the
ordinary menu still at2s. Waking the screensaver consumes that button gesture.

Receive lamps use actual CRC-valid decoded payload events, with separate timing
and unknown indicators. Idle publications, header/carrier events and invalid
captures cannot keep a lamp blinking; activity ages from the original event.

Read-only STATUS now accepts a lower request ID and reports the accepted cursor
without advancing it. Exact bindings and deadlines still apply, and all other
commands retain strictly increasing IDs. New console owners resume from that
cursor. This removes silent replay rejection caused by lower host-session seeds
and allows normal software maintenance after reconnecting.

## 0.15.293 — fixed500 source availability independent of strict BLE lock

Keep fixed500 LoRa running on a fresh authenticated delivered BLE map when the
strict200ns PLL badge reacquires. The source must still pass its existing1us
acquisition quality, delivered RMS strictly below1us, remaining phase at most1us,
current control/capture binding and original expiry, with no servo fault.
The strict BLE lock indication and ordinary passive profiles retain their gates.
These are engineering source gates, not measured absolute UTC bounds.

The TX mast requires a recent completed FOLLOW, a matching current context,
current send permission and an already reserved pair or enough pair budget.
Restart events turn it orange immediately. Console and compact diagnostics name
the source gate (`BLE_QUALITY`, unavailable BLE map, unready GNSS, capture or
scope loss), retaining the30s hold and source-event diagnostics without new RAM.
Host regressions reproduce an unchanged source with150..260ns quality changes,
retain its export, and reject1us quality, excessive phase, fault and expiry.
Restoring only the strict BLE badge gate fails that same counterexample.

## 0.15.292 — fixed500 restart hold-down and source-valid TX indication

After source withdrawal, source/capture replacement or an active-source stop,
fixed500 TX drains and waits30s after the last event before restarting.
Further events restart that wait; no RF is admitted during it. The same
authenticated source resumes its existing train/grid, while a changed wire
context starts a fresh authenticated META/train. Original source expiry,
physical closure, replay floors and airtime accounting still apply.

The TX mast follows the source's original capture-valid interval instead of a
100ms worker-poll heuristic. Ordinary worker preemption cannot turn an otherwise
valid active train orange. Actual source expiry and missing completed pairs
still do. Console notes add `RESTART_HOLD` and its remaining milliseconds;
compact diagnostics include the hold, source-event counts and last withdrawal
call site for exact-image diagnosis. Host checks cover repeated events, zero RF
during the hold, same-train continuity, original expiry and delayed worker polls.
These offline checks do not establish the cause or resolution of field outages.

## 0.15.291 — LoRa source isolation, context recovery and train visibility

Use the current precision-owner grant when fencing an own-GNSS LoRa source.
An older published GM result must not let local GNSS loss withdraw an already
selected BLE follower. Local GNSS loss, reacquisition and source generations on
a follower do not change its upstream LoRa context. Ordinary fresh maps, brief
same-scope source returns and transmitter capture rebinding preserve its train.

Fixed500 source identity/boot/parent/kind or authenticated source-epoch changes
start a fresh train and META after actual quiescent closure, instead of waiting
for the retired train's300s META grid. Failed unannounced META attempts remain
eligible for bounded recovery. Source authentication, original RF/capture and
finish gates, replay floors, airtime debt and the90s/h cap remain mandatory.
The new train's ordinary META cadence remains300s; no historical catch-up burst.

Passive images emit nonblocking `#R2_LORA` console state changes at most once per
second and steady status once per minute while a console is connected. Reports
include completed-pair age, source stream/epoch, META wait, no source, cap,
stalled train and faults. `lora-diag` adds `train_active`, `last_pair_us` and
`pair_age_ms`; an unknown pair age is4294967295. The clock and screensaver TX
mast stays orange while requested but waiting, unsynced, stalled or faulted.
It becomes blue only after a real FOLLOW completion in the current context,
within normal cadence. Source-ready and radio-enabled alone cannot make it blue.

Host regression coverage includes context recovery, a missed recovery META,
same-source continuity, local GNSS isolation, cap refusal, console behavior and
both rendered faces. These are offline checks; the reported intermittent field
outage still needs a bounded sender/receiver capture after an authorized update.

## 0.15.290 — boosted LoRa reception

Enable SX1262 boosted receive gain (`0x08ac = 0x96`) after every radio reset,
with matching readback required before RF enable. Select the T096 KCT8103L
external LNA during reception (`CSD=1, CTX=0`); the prior `CTX=1` path bypassed
that LNA. Transmission retains `CTX=1`, automatic DIO2/CPS switching and18dBm
chip drive targeting nominal28dBm board output. Existing hardware cutoffs,
capture/source fences and stop/drain behavior remain. Production-driver host
checks cover RX/rearm, RX→TX→RX, gain-write failure and mismatched readback.
These are offline fixes; physical reception, gain, power and range remain
unmeasured for this revision. RSSI is the radio's reading after the front end,
without a calibrated antenna-input correction.

## 0.15.289 — fixed500 META processing after HeaderValid

Fixed500 META allows its787,456us full packet airtime in addition to the
original1s processing budget. A valid packet processed1.025444s after its
HeaderValid capture could previously fail before context admission, leaving
receivers on an expired context through a source change. Other variants keep
their existing processing limits. The original capture, backdated420s META
observation lease, authentication, replay floors and precision timing stay
unchanged. This changes receiver admission only; it adds no RF or source lease.

## 0.15.288 — stable LoRa fallback and bounded source recovery

The fixed500 configuration preserves its trained LoRa watch through brief BLE
returns. BLE needs30 continuous seconds of fresh qualified precision on the
same authenticated scope before taking over an available LoRa/HOLD watch;
expiry, refusal and scope changes restart the dwell. Clock choice, display and
PPS shadow publication use that policy. LoRa gains no normal export authority.

A brief source withdrawal still fences RF and closes its original maps. A fresh
return of the exact same root/parent/boot/kind/epoch can resume future precision
slots using its existing authenticated META context. Hard context changes wait
for scheduled META. Explicit source OFF/ON starts a fresh META grid/stream while
retaining seed, cursor/serial floors, cooldowns and all airtime debt. Startup
skips unused hop derivation, prepares4s early and allows a3s META launch window;
SYNC/FOLLOW deadlines, source grants and90s/h accounting remain unchanged.

Declared faults and genuinely eligible TX no-progress request existing watchdog
recovery after300s. Missing RX packets, absent upstream time and budget refusal
are excluded. Urgent unsafe/DMA/stalled-owner handling and maintenance priority
remain intact; the existing physical parent watchdog completes the reset.

Generated hash-pinned USB units fix active endpoint lookup, allocation races and
rejected-start ownership; CDC readiness retries run on the USB queue and never
cancel/reset an active endpoint. SDK sources, buffer sizes and reply expiries
remain unchanged. Source/native tests do not establish hardware causality or
UTC/range qualification.

## 0.15.287 — frozen fixed500 receiver event calibration

The fixed500 experiment accepts a build-receipted signed event correction,
default zero, applied before the authenticated receiver model fit. Its delivered
clock and shadow map share that corrected model; live independent PPS remains
observation only. The source PHY, schedule, leases and accounting are unchanged.

## 0.15.286 — matched fixed500 laboratory candidate

An explicit slow-image experiment selects authenticated schedule8, one
922.4MHz/SF11/BW500/CR4/8 PHY for112B META and24B/32B precision pairs,
preamble12, explicit header and CRC. Precision remains30s and META300s;
there is no DISC, off-grid META recovery or manual cap override. Exact
reservations include10ms per packet under a90s rolling-hour engineering cap.
The fixed mode uses continuous RX and authenticates packet kind before
dispatch; all classes retain HeaderValid capture pending CRC/RxDone.
META observation expiry is conservatively backdated by its full RF duration.
Lost pairs can reacquire within a live context without a new hint. Ordinary
schedule3 and bandwidth-screen5/7 configurations retain their own policies.

The selected-BLE LoRa experimental copy retains the separately authorized
fixed5s source margin; upstream BLE maps, source leases and scheduler are
unchanged. This raw candidate applies zero endpoint-delay correction. Its
clock remains uncalibrated until a separately frozen prior calibration and
held-out independent PPS validation; no UTC,30s holdover, RF or range
qualification is implied by source/native checks.

## 0.15.278 — finite laboratory bandwidth characterization

An explicit passive-fast build option adds one default-OFF, nonrenewable240s
SF7 bandwidth experiment. Authenticated schedule5 isolates its packets from
ordinary fast/slow listeners. Precision follows BW41.67/BW500/BW500/BW41.67
by cursor, with the same arm for SYNC and FOLLOW. DTS remains SF12/BW500.
Power, CR4/6, preamble12, physical capture, source admission, original packet
windows,64-hop order and20s channel cooldowns remain unchanged. Both arms
use the corrected per-packet modulation workaround. Reservations conservatively
charge narrow airtime for both arms; no production cap or PHY default changes.
The common experimental grid uses400ms source phase to probe prior BLE grant
room, while ordinary images retain200ms and all late/source/finish gates stay
unchanged. Lab audits retain original packet RSSI/SNR and validity for each kind.

This option characterizes raw endpoint phase against independent PPS, which
never trains the estimator. Different hop channels across arms remain a
confound. A short run, fit residual or centered noise comparison cannot qualify
30s holdover, calibrated UTC, field range or a future design change.

## 0.15.277 — approved narrow PHY and owner-stage diagnostics

Keep precision SF7/BW41.67 and DTS SF12/BW500, P30/D120/M300 and the108s
rolling-hour cap. The undeployed optional PHY experiment is isolated in Git;
no device received it. Activate seven existing GM owner wall-time bins with
no new diagnostic storage. They separate source, results, receive, BLE polling,
admission, timing/control and publication, and include preemption and waits.
They do not establish CPU occupancy.

The ordinary sparse LoRa estimator and physical endpoint are retained. Three-state
recursive work is offline and unqualified; PPS never trains the delivered
clock. Native/build/readback and independent held-out validation remain
separate gates.

Close accepted recovery pairs that are thinned from fit history now reexpress
the retained historical phase at their new raw anchor. An actual-core regression
keeps seven perfect historical pairs fixed while accepting both signs of9us
raw noise inside20s; the delivered phase stays fixed after its normal slew.
Ordinary30s cadence characterization did not exercise this path, so the fix
does not explain its measured timing variation.

Select SX1262 TxModulation0x0889 bit2 before every passive packet: clear for
BW500 DTS and set for BW41.67 precision, preserving other bits. This follows
Semtech's per-packet workaround within the approved PHY. It does not establish
a measured timing improvement.

## 0.15.275 — bounded delivery work and independent PPS collection

Refund a staged control reservation at its original missed launch deadline only
when the same single-use proof establishes no SetTx/RF. Possible RF and partial
pairs retain full charge. Cache a valid BLE fit while its thinned point history
is unchanged; causal scoring, freshness and phase commits still process every
observation. Differential tests compare complete servo state over20000 physical
observations and duplicates, reducing fit calls from20000 to3060 without changing
the result. Native CPU/availability improvement needs separate measurement.

Make console `witness` collection independent of UI page ownership. The existing
request atomic and status padding expose `request_mask` (1UI,2manual); a serving
GM still excludes collection. Main drains only normal PPS maps when BLE is
parked. A serialized bounded consumer preserves FIFO order during caller
handover, including explicit NO_MAP records. These fixes address live PPS being
unobservable under BLEOFF despite healthy physical captures.

The delivered LoRa model remains the sparse consensus/median model. A40-byte
causal recursive candidate and declared-noise/mismatch tests are offline
development, pending separate dense characterization and held-out validation.
No sub1us, independent UTC or stability qualification is implied.

## 0.15.274 — preserve staged LoRa work while awaiting source room

Check the current original grant against the complete physical packet budget
before consuming the prepared FIFO token. META, SYNC and FOLLOW may wait for a
fresh authenticated grant inside their existing launch windows. A healthy wait
retains its reservation, slot, context and full charge; it does not restart the
two-second preparation or count as a driver launch. The driver's single-use
token, final source/callback fences and all absolute deadlines remain intact.
This addresses repeated META preparation missing the short BLE grant window;
it does not extend source permission or qualify delivery or timing accuracy.

Production-owner tests cover fresh grants, source withdrawal, changed source
epochs and grants arriving after the deadline for all three packet kinds. The
previous consume-before-admission path is a causal negative control. Wire3,
P30/D120/M300, packet contents, PHY, cap and receiver discipline are unchanged.

## 0.15.273 — wire3 P30/D120/M300 and sparse clock discipline

Passive schedule3 sends precision every30s and DISC every120s, keeping META
at300s. Separate control phases permit precision-only slots and preserve the
existing PHY, lengths, source guards and receive-only clients. Raise the shared
per-boot rolling-hour engineering cap to108s (3%); nominal reservations are
87.434808s/h. Older schedule2 receivers require matched updates.

Reuse the bounded HOLD rate consensus on existing sparse180/300s LoRa history.
A causal median phase fit replaces raw-packet anchoring, committing at an actual
current capture with a continuous one-second slew. Add exact committed-model
telemetry and causal frozen-clock RMS analysis; PPS witnesses the delivered
phase/rate without entering its fit. The target is below1us RMS between30s
updates, pending physical measurement. Fit residual is a different metric.

Offline checks include48h scheduling/airtime phases, an independent pair-slope
oracle, authenticated owner/PHY/loss boundaries, display expiry and frozen-clock
analysis controls. Native resources, installation and field results require
their own exact candidate records; no hardware or accuracy pass is implied here.

## 0.15.272 — full bounded slow-consensus correction

Keep the20/10ppb short/long guards and require agreement within10ppb. An
accepted slow median can replace the noisy fast rate throughout its existing
three-guard admission band (15..250ppb), with a150ppb adjustment ceiling.
The earlier one-fast-guard correction cap could leave material fast-rate error
in an otherwise agreeing slow model. Phase continuity, memory and authority
gates are unchanged. The policy identifier is `BLE_RATE_ONLY_T096_V3`.

Host replay supports an explicitly declared one-second entry-admission window:
take the first fresh settled model after each scheduled start, or count the
missed deadline as unknown. Original immediate-entry populations retain their
own rule and results. Tuning replays do not qualify this image; use a fresh
source/boot cohort and preserve all failures.

## 0.15.271 — bounded witness capture and usable short-rate guard

An explicit at-most15min capture lease records every accepted BLE witness in
the existing eight-entry audit ring. Batched reads retain raw sequence, causal
availability, fit-input selection and context; overflow remains visible.
Ordinary audit selection and capacity remain intact. Smaller ring indices fund
the lease within the original1108-byte storage; HOLD stays at1280 bytes.
Host replay orders actual witness availability and checks independent fits
against only inputs available at each fit time.

Allow a20ppb short-fit guard while retaining the10ppb long guard,5ppb rate
agreement and fast-uncertainty adjustment cap. This responds to observed short
guards of11..19ppb blocking slow consensus; it adds no uncertainty qualification.
Fresh hardware populations must validate the changed policy independently.

## 0.15.270 — cadence-safe frequency selection and complete shadow models

Select the first actual accepted pair in each500ms bucket instead of a minimum
spacing that aliases a slightly slow native stream. Short/long windows require
24/32 points with the same span, repeated-channel and rate-agreement guards.
The HOLD-only correction follows slow consensus within the fast-rate error
guard, capped at100ppb. The live BLE clock and source permissions are separate.

Compact each frozen shadow model to its actual phase/rate coordinates. Reuse
the recovered storage for exact entry models, committed rate inputs and a
monotonic all-witness cursor. The complete feature still fits1280 bytes.
Completed endpoints remain visible for500ms; compact read-only `holdover data`
supports host replay without copying diagnostic populations onto the MCU.
An optional bounded shadow horizon staggers the two paired lanes. Prior
formats, gaps, unknowns and failed windows remain distinguishable.

## 0.15.269 — bounded BLE rate holdover and paired shadow verification

RC7 retains a continuous, BLE-only local estimate with guarded16/32s
channel-aware rate consensus. A65-point fixed history, two paired frozen
shadow lanes and bounded published diagnostics share a1280-byte mutable-state
ceiling. No temperature steering or learned-state persistence is added.
Finite local-output tests keep BLE as witness; physical PPS observes the same
local map without training it. Local HOLD has unknown bounds and grants no
relay, USB observation, source or authentication permission. PC is excluded.
The portable clock adapter also covers LoRa's opposite rate convention;
LoRa's delivered model and source leases remain independent.

See [holdover policy and checks](../../docs/t096/holdover.md). Sanitizer and
native results are software/resource checks; measured sub-microsecond duration
requires the exact-device captures and their complete populations.

## 0.15.268 — nominal 28 dBm T096 LoRa output default

Raise SX1262 drive from 9 to 18 dBm through the existing external PA, targeting
nominal 28 dBm board output using the T096-specific Meshtastic gain curve
(18 dBm drive plus10 dB modeled gain). Actual output/EIRP remain unmeasured.
Wire3, PHY, 60/300 s cadence, airtime accounting, source guards, GNSS/BLE
priorities, RX gain and the .267 client display limits are unchanged.
Production-driver checks verify the SetTxParams command. This power setting
adds no range, continuous-reception or independent UTC qualification.
TC-03 application/protected/tail/journal readback passed. Its first startup
hit an ESTALE TX-completion validation fault and restarted automatically;
the bounded follow-up saw no repeat terminal fault, and TC-01 accepted two
precision pairs. Actual RF output and sustained timing remain unqualified.

## 0.15.267 — bound LoRa analog display after precision loss

The slow LoRa watch leaves and blocks the analog screensaver after more than
120 seconds without an accepted precision pair. After more than 300 seconds,
the main dial becomes ACQ/SYNCING while cached UTC/TZ remain in RAM. DISC/META
and an older frozen fit reference cannot renew either presentation deadline.
A fresh accepted pair restores eligibility; fresh service still requires the
original fit/source gates. BLE/GNSS display rules, protocol, timers, power and
radio priorities are unchanged. Boundary checks cover exact120/300-second
edges, worker-to-render aging, unknown age and renewed reception. The older
shadow-worker fixture now checks the unchanged120 s physical lease instead of
its obsolete62 s expectation; no production lease changed.

The exact RC candidate built from `c6234ce` passed application/protected-prefix/
tail readback and restored the operator's BLE-OFF/LoRa-RX-ON choice. Subsequent
reception restored UTC and TZ in acquisition mode. Exact120/300 s loss behavior
is verified with production renderer boundaries; no new physical five-minute
outage or continuous reception qualification is claimed. Two separate post-update
manual UTC jobs expired awaiting a slot/cooldown; both failures remain retained.

## 0.15.266 — nominal 22 dBm T096 LoRa output default

Raise SX1262 chip drive from 0 to 9 dBm through the existing external PA,
following MeshCore’s T096 nominal 22 dBm output default. Chip drive and board
output are distinct; no calibrated power, EIRP, range or compliance result is
claimed. Preserve wire3, SF/BW, 60/300 s cadence, airtime cap, source admission,
GNSS/BLE priorities, RX gain and RAM-only state. Existing production-driver host
checks verify the transmitted SetTxParams bytes; hardware acceptance remains
separate.

A 710.28 s ordinary-cadence capture of the readback-verified .266 TX
(`21fcff1`) and .263 RX (`e8c5bf0`) recorded TX completions of 6 DISC, 4 META,
10 SYNC and 10 FOLLOW; the receiver added 6/3/9/9 packets and nine accepted
pairs. Five advancing trained-fit observations ranged from 1072 to 2607 ns RMS.
These are overlapping relative residuals, not independent UTC/output accuracy.
The receiver lost trained status for 13.337 s after a missed pair; one RF CRC
error was retained. TX reported one late attempt, 40 refusals and 41 retries;
its stream reached 17 during startup. Neither device reported a terminal fault;
TX hardware-error counters stayed zero. The initial continuous gate timed out;
the collector automatically closed both segments as STOPPED and returned
INCOMPLETE_OR_FAILED. Zero host timeouts or refused frames were recorded.
This is a reception/power-setting check, not completed stability certification
or measured RF power. Raw captures and installation proofs remain private.

## Passive LoRa wire3 integration — 2 November 2026

Consolidate the current LoRa goals, packet layouts, source admission, slow
scheduling, RAM/replay/display lifetime and RF limitations in the
[wire3 design](../../docs/t096/lora-protocol.md). It replaces the obsolete passive
v2/v3 design pages; their editions remain in Git. RC8 retains its frozen
contracts/vectors as a separate historical configuration. Current slow images
need matched receivers for the 7 s delay hint; fast and older slow windows are
not interchangeable. Target/build/soak guides are shortened and linked to the
current contract. Range remains a future slow-profile field test; no distance,
RF power, emissions or FCC compliance result is asserted.

The .263 slow run used the readback-verified firmware built from `f2b78f9`,
source `103e112db18e05517f5ad792536647b61406e19c38d3d10c634ea2a84f938585`.
One designated own-GNSS transmitter and one receiver were captured for
1627.51/1627.53 s (about 27.13 min). It reached the initial 600 s/three-ordinary-META
reception gate and observed 27 new precision pairs and six advancing ordinary
META boundaries. Maximum native relative fit RMS was 5307 ns across 28 overlapping
fit observations; these are neither independent UTC errors nor output-accuracy
measurements. The receiver's display was visible/fresh 739/739 sampled times and
advanced 738/738 sampled intervals, with no HOLD, unavailable sample or backward
step. Both devices retained known drawn TZ in 56/56 status samples. This sampled
coverage does not establish every rendered frame or continuous display uptime.

The operator stopped the requested 24 h capture at 2026-11-03 00:38:24 UTC for default
role restoration. Immediately before the stop it remained qualified with zero
post-gate violations. The frozen collector then retained two post-gate
`capture_error` records, both `InterruptedError('capture stop requested')` after
the authorized termination. Its final result is **STOPPED**, not a completed
24 h PASS. The earlier pre-gate missing-TX-observation failure and initial
receiver bad-packet count remain retained. The earlier .262 roughly 74 min run
**failed with 271 post-gate violations**; recovery in .263 does not remove that
population. Raw captures/receipts remain private, so these selected aggregates
cannot be independently recomputed from the public repository.

Host-only follow-up `f482c4f` restarts qualification continuity on TX errors;
it does not retroactively change the frozen .263 capture. Independent UTC/output
accuracy, extended stability, field range and regulatory RF measurements remain
open. No manual UTC job or simulated aging contributes qualification credit.

## 0.15.264 — stabilize BLE-fed LoRa source permission

Freeze broadcast BLE export caps in the physical capture domain, conservatively
inside the original guarded source/data bounds. Repeated paired-clock rounding
cannot shorten the same map and continually cancel LoRa startup. Genuine source
expiry, withdrawal and changed context still fence RF. LoRa/BLE priorities,
slow cadence, PHY and RAM-only state are unchanged. Startup attempts and duplicate
bound fences are exposed in the current-boot `lora` diagnostics.

The actual PT publication regression reproduces shrinking permission before the
fix and checks stable repeated exports, shortened upstream expiry and source loss.
Hardware validation remains separate from these host checks.

## 0.15.263 — retain learned display zones and allow bounded slow scheduling

The display learns authenticated selected TZ metadata before UTC acquisition
and retains the zone in boot-local RAM through packet loss, timing loss, UTC
corrections, logical stops and profile changes. A fresh valid zone replaces it;
physical reboot clears it. Known zones follow the pinned calendar at displayed
UTC. Calendar failure hides local conversion while preserving the identity.
Passive META now supplies its original observational TZ lease to the display;
the cache never grants or extends timing, relay or USB authority. Status reports
the zone used for the drawn clock, its conversion flags and live network TZ
separately from local GNSS selection diagnostics.

Slow60/300 scheduling uses coherent preparation, processing, receive and recovery
allowances:1s control/SYNC call lateness,1.25s finish pad,7s SYNC offset,
2.5–4.5s FOLLOW interval,7s pending and15s complete frame. Physical/UI hold is120s
and META lease420s. Prediction-only receive windows cover independently delayed
control and SYNC packets with4s retune lead,3s predicted header radius and4s
predicted retention; fresh authenticated hints keep their tighter bounds.
These are engineering budgets, not measured delay maxima.
Original per-packet source grants, physical RF cutoffs, watchdogs and GNSS/BLE
priority remain mandatory. A late SYNC after advertised control now enters
proven closure before retry, including the peer's original hint/retune horizon.
Diagnostics record last/max call lateness per packet kind. The autonomous gate
uses the advertised62.51s cadence bound independently of the120s hold and retains
strict missed/late/error checks. Firmware installation and measured certification
remain separate from offline regression checks.

The bounded UTC diagnostic keeps one immutable deadline, at most31s from
admission including its requested delay and one preparation retry. Slow7s
advertised delays require matching .263 receivers; fast limits remain unchanged.
Slow lateness counters reuse the unused fast-arm/NV-timing scratch slots within
the existing512-byte RAM reserve. Fault fields, controller observer capacity,
the1,536-byte LoRa state ceiling and all stack allocations remain unchanged.

## 0.15.262 — classify stopped prepared work as cancellation

Prepared TX carries its stop serial through token consumption, source preflight
and launch. An ordinary OFF/source stop or replaced incarnation returns ECANCELED
instead of converting its cleared token or inhibited phase into ESTALE/EBUSY.
Actual hardware faults take precedence, healthy invalid tokens remain ESTALE,
and healthy DMA/phase conflicts remain EBUSY. Recoverable scheduling EINTR keeps
its original meaning and bounded drain. Stop-winning rejection invalidates any
no-RF proof; no fault clear, reset command or persistent state is added.

The terminal capture-stale decision is linearized with stop/fault checks inside
a short failure-only interrupt fence. Healthy packet paths gain no wider mask;
no SPI or waiting occurs in that fence. Source/capture/finish bounds, one-shot
preparation, airtime accounting, RF budgets, priority and slow timers remain.
Actual-driver tests inject stop before/after token consumption, during preflight,
at capture failure, after capture arm and during finish rejection, alongside
real-fault precedence and healthy token/DMA/epoch/source-expiry negatives.
Preserved prior driver bodies reproduce the old false-error paths. Native and
installed stability acceptance remain separate from these offline tests.

## 0.15.261 — retain captured SYNC through publication contention

A completed physical SYNC pins its original event/map and retries raced
projection on later worker polls. The existing event fields are reused; hardware
DONE is consumed once, accounting occurs once, and the original FOLLOW deadline
bounds all retries. Original capture/UTC expiry, source presence, context,
version and withdrawal fences remain mandatory. Diagnostics expose `sync_map`
as mapped completions, deferred polls, failed original-map/fence checks and
expired FOLLOW deadlines; contention alone no longer increments missing_map.

After proven closure of a possible partial FH pair, recovery META waits for the
receiver's original2.5s pending window plus500ms retune allowance, and the
prior control's future SYNC-hint/retune horizon if canceled before SYNC. Preparation
fits inside that RF floor; neither receiver deadlines nor source grants renew.
Ordinary scheduling retirement keeps the authenticated MAC context and fit;
a genuine source revision/context change still creates a new stream and requires
fresh META/retraining. Charge, retired hops and cooldowns survive both paths.

Slow META/hint queue processing allows500ms and control prediction retirement
uses2.5s, coherently covering400ms start delay plus META airtime and handling.
Fast timings remain unchanged. PHY-aware production-owner tests include missed
FOLLOW, actual radio/channel visibility, source turnover,200ms retune,500ms
processing and subsequent training. Removing the recovery RF floor reproduces
the missed META while the receiver still awaits the prior FOLLOW. Separate tests
cover more than three projection races followed by successful reuse of the
original captured event, and real expiry/withdrawal/epoch/context/deadline fences.
These offline checks do not establish installed stability or timing accuracy.

## 0.15.260 — coherent slow preparation, receive windows and recovery

Regular admission retries now retain the full1s control preparation lead after
200–302ms backoff; the first slow grid opportunity also starts at least1s ahead.
No-RF staging requires a currently valid source snapshot, without requiring
that map to cover a packet now or at a future target. Every RF launch still refreshes and
checks the original source interval, UTC expiry and final command-commit bound.
This avoids a phase blind spot between preparation and fresh short BLE maps
without extending upstream permission; insufficient real launch headroom still defers.

Slow control/SYNC call lateness stays150ms, with400ms finish pad. FOLLOW targets
600ms after physical SYNC completion and must launch by1000ms; the complete
reservation stays5s. Receivers use a500ms physical header radius,2s hint retention,
one original2.5s FOLLOW pending deadline,500ms retune lead,400ms tune late gate and
2s control prediction retirement. These permit500ms SYNC processing plus200ms
retune before the earliest FOLLOW. Captured-event UTC estimation, authentication,
source expiry,60s/300s cadence, priority ordering and all fast/classic values stay.
Full LoRa diagnostics expose the selected packet windows in `rf_window_us`.

Known healthy scheduling aborts and fenced source withdrawal retain pending
CONTROL/SYNC/FOLLOW evidence until the original bounded physical closure ACK.
Proven on-time closure retains full charge, retires possible FH hops/cooldowns,
keeps owed precision and permits internal retry. Unknown errors, missing or late
closure remain inhibited; no fault clear or persistent state is added.

Synthetic production-body tests combine400ms encoding/SPI,150ms due jitter,
200ms final launch delay,500ms receive processing and200ms retune through native
training; repeated refusal recovery, fresh finite BLE grants, expiry at final
launch, partial scheduling abort recovery and failed-closure negatives are
separate checks. Physical stability/precision acceptance requires installed data.

## 0.15.259 — distinguish source snapshot contention from withdrawal

Passive source reads copy the current immutable map before capturing NOW, then
project outside interrupt masks and validate the original version/presence
fence. Three fresh snapshots bound each read. Publication contention returns a
transient result and preserves prepared work and its reservation for the next
worker poll; actual missing, expired or withdrawn source still cancels/drains.
This prevents ordinary repeated/PT/PPS publications from masquerading as source
loss and consuming charged reservations before RF. The original three-second
grant, actual withdrawal fences, packet deadlines and GNSS/BLE precedence remain.

Compact/full LoRa diagnostics expose `source_read` as ready, transient, absent
and rejected-version counts. Synthetic tests inject duplicate/PPS publications
during projection and prepared waits, capture/publication ordering races and
real expiry/withdrawal. Physical TX stability remains separately measured.

## 0.15.258 — stage slow LoRa packets before their RF windows

Slow packet encoding, radio configuration and FIFO writes run before the RF
deadline: controls prepare up to1s early, SYNC up to500ms early, and FOLLOW
immediately after the confirmed physical SYNC. Launch alone installs the capture
and SetTx command after fresh source/finish checks. A prepared packet cannot
survive stop, source/context replacement or radio reconfiguration. GNSS/BLE/GM
retain precedence; no priority boost or persistent state is added. META UTC is
context/replay time frozen at preparation; captured SYNC/FOLLOW supplies the
physical timing observation.

Control/SYNC admission allows150ms lateness with a200ms finish pad. The actual
control capture anchors its advertised SYNC delay; the recurring60/300s grid is
unchanged. FOLLOW starts400ms after SYNC completion and must launch by450ms;
the5s reservation bounds the whole transaction. Slow receivers tune500ms early
and retain a hint for1s while awaiting CRC/RxDone; physical HeaderValid admission
remains within250ms and FOLLOW pending remains1s. Earlier receivers can miss a
late SYNC because their250ms hint retirement precedes its valid completion.
Wire3 fields, authentication, original source expiry and fast timings remain.

Sanitizer tests include75–200ms encoding plus150–200ms SPI preparation, real
slow cadence through180s training and three META boundaries, due-time jitter,
current receiver replay and a negative old-hint-expiry reproduction. These are
synthetic boundaries; installed TX/RX stability still requires measured evidence.

## 0.15.257 — own-PPS LoRa grant and bounded slow drain

Passive LoRa projects a qualified own-GNSS source for three seconds from its
original physical PPS. Its grant no longer inherits the shorter BLE/GM control
lease. Admission still requires a live, UTC-bound original source map; repeated
snapshots cannot renew the PPS deadline, and withdrawal still fences RF. BLE
followers and classic RC8 retain their original upstream bounds. GNSS/BLE
freshness, scheduler priorities, slow cadence and RAM-only state are unchanged.

The slow owner allows two seconds to observe physical quiescence after immediate
RF inhibition, replacing the inherited200ms guard that could expire while
priority10 yielded to GNSS/BLE/GM work. The original absolute deadline never
extends. Missing ACKs still fault, late complete ACKs still fail closure, and
fast/classic drains remain200ms. Host checks include delayed ACK, exact expiry,
all missing quiescence conditions, repeated-stop no renewal, and a successful
ordinary start/stop clearing the latest late result while retaining its count.
Host checks cover exact frozen-map projection, expiry, no renewal, stale-source
refusal and both passive publication paths. Physical reception, stability and
relative timing acceptance require separate installed-device measurements.

## 0.15.256 — keep passive LoRa below GNSS and BLE

Passive packet preparation, reservation, TX/RX and retirement remain at
priority11; drain uses10, below GNSS main7, BLE precision8 and GM owner9.
The transition5 boost is removed. Classic RC8 also drains at10. Contention
retains the original late/deferred obligations and RF bounds.

Passive publication freezes the physical edge's original formula using raw
capture bounds. Its existing second map stays pinned through later publications.
Timestamp projection runs outside interrupt masks, with mutation/version,
source, capture and operation checks at commit. A new packet installs a capture
floor so a previous packet's BUSY edge cannot be reused. Shortened grants fence
an in-flight launch; raced completion drains conservatively and retries owed
precision without converting a publication race into a hardware fault.
Read-only diagnostics expose actual, normal and drain thread priorities.

Sanitizer fixtures check both cadences, diagnostics, stale physical completion,
repeated turnover, expiry shortening and withdrawal at completion boundaries.
Thread ordering and host checks do not prove interrupt latency or GNSS recovery.
Short capture/hardware fences still need measured timing acceptance; classic
RC8's masked projection paths remain outside this passive-service correction.

## 0.15.255 — explicit cold acquisition UTC estimate

A cold passive slow receiver can seed a separate frozen display map from its
first authenticated physical pair. The amber ACQ/UTC ESTIMATE watch uses nominal
rate0 and the original reference age; later untrained pairs or same-emitter-boot
source contexts cannot move or renew it. A trained fit alone upgrades that map.
An existing trained HOLD map is never replaced by acquisition data.

ACQ keeps time_valid and quality_known false, choice NONE, and all source,
precision, RF, BLE and USB authority absent. Nominal local rate can drift; ACQ
is not sub-10µs evidence and its freshness/total uncertainty remain unknown.
All prior identity, capture, OFF, selection, withdrawal and fault invalidations
remain. Separate diagnostics and sampled acquisition counters preserve that
provenance. Focused sanitizer and production UI tests include first-pair
advancement, source turnover, missing META, frozen reference age, trained upgrade
and return to HOLD. No physical timing acceptance follows from these tests.

## 0.15.254 — retain the trained display map through source retraining

The passive slow receiver keeps a separate RAM-only watch anchor, rate and
reference time. Authenticated source root/epoch/stream turnover within the same
emitter factory and physical boot resets fresh timing authority and the fit,
while the watch continues the prior map as HOLD. Untrained new pairs cannot
move its anchor, rate or REF AGE. A newly trained fit replaces that map.

Emitter/physical-boot replacement, TIME_INVALID, LoRa OFF, source/profile
selection, capture discontinuity, backward time and terminal faults still clear
the cache. Read-only diagnostics export usable display UTC/sample time, HOLD
and frozen-reference age; capture preserves them in CSV and separate sampled
durability summaries. No transmitter qualification or timing grant changes. Focused
sanitizer checks cover turnover, complete180s retraining, reference age, missing
META, invalidation guards and advancing production UI time. These checks do not
establish physical clock availability, holdover uncertainty or UTC accuracy.

## 0.15.253 — one-request passive UTC lab diagnostic

The slow RAM profile accepts a boot/source-bound `lora-utc` job for one META
and physical SYNC/FOLLOW pair. A safe extra event preserves the periodic grid;
a genuinely due event can coalesce into the request. Explicit per-job lab
override may exceed the ordinary airtime cap while keeping conservative charge,
source/capture/physical guards and channel cooldowns. Jobs expire, never persist
or turn into a periodic lab mode. Receiver training still requires180s.

Compact status explains request state, source and training progress. The
separate finite operator submits once; the capture remains read-only and excludes
manual influence from ordinary slow-profile qualification. Focused fake-boundary
checks cover owner/core/reception scheduling and failure paths. Native builds and
these checks are preparation, not physical acceptance or UTC accuracy evidence.

## 0.15.252 — finite BLE grant admission and no-RF retry accounting

RAM reservation runs near launch and checks the complete original source
window before charging. Slow admission retries vary within200–302ms. A healthy
pre-SetTx rejection can refund its exact single-use reservation and unused META
serial; possible RF, ordinary cancellation, late callbacks and faults keep
conservative charge. Original source/capture, finish and FEM bounds are unchanged.
Retained diagnostics separate source-room and finish-window refusals and record
maximum observed valid source headroom and its UTC phase.

Finite-grant exporter/owner/guard simulations cover normal BLE transmission,
short-grant and slow-SPI recovery, phase aliasing and contiguous META retries.
These checks do not establish physical BLE bridge stability or UTC accuracy.

## 0.15.251 — RAM-only runtime and designated BLE/GM LoRa bridge

Operational state is RAM-only: boot starts clean accounting/session state and
clients reacquire authenticated wire3 META/precision. Native LoRa and diagnostic
paths no longer enter the flash ledger/journal. Historical bytes remain untouched;
current-boot fault evidence is available over USB. A minimal one-shot updater
request is the only retained-memory control.

The single designated emitter can use own GM or fresh authenticated locked BLE
time with original source endpoints and root/parent provenance. BLE GM election
does not select extra LoRa transmitters. Proven-quiescent scheduling/source
cancellations retire hops conservatively and retry owed precision; unknown
hardware faults remain inhibited. Native wire2 clients are a separate cohort.
Offline checks/builds do not establish hardware stability or absolute UTC accuracy.


## 0.15.250 — serialize flash THREAD ticker enqueues

The native GM flash backend now shares the existing GM/HCI mutex while it
enqueues THREAD ticker start and timeout-stop operations. The ticker queue has
one producer per user; concurrent callers could overwrite an unpublished flash
operation while both callers reported BUSY. The mutex is released before the
flash completion wait. ACL submission also joins the same guard because its
peripheral latency cancellation uses that THREAD queue; host event delivery
remains outside the guard. ULL callbacks, timeout handling, stack-backed context
lifetime, commit-last ledger writes and timing bounds stay unchanged.

The backend is generated from the pinned public source and verified during
native inspection. Other images and targets retain their existing backend.
An offline interleaving test reproduces lost operations in the prior producer
path and checks the guarded path. Physical timeout recovery and TX acceptance
remain separate hardware evidence; no debt or pending-state recovery is added.

## 0.15.249 — separate passive launch and reservation stack use

Construct control/context and SYNC/FOLLOW packets in dedicated launch helpers
after durable reservation returns. This keeps those locals out of the nested
commit-last save path without changing packet contents, source checks, launch
windows, charging or fault handling. Worker and diagnostic memory budgets stay
unchanged. Event faults unwind to the same service step before their durable
save, preserving first-fault charging and inhibition with packet locals gone.
Native call-chain inspection and physical stack margin remain
separate evidence from host boundary checks.

## 0.15.248 — batch the passive ledger precommit body

Write and verify the existing572B precommit body in one flash admission, followed
by the separate4B commit word and readback. The record layout, CRC, page bounds,
charging and interrupted-record safety are unchanged. Reservation diagnostics
retain body-write, verification and commit wall times, including their original
record sequence, through a later cancellation or flush. The trace stays inside
the existing512B scratch allocation. No source, launch or FOLLOW limit changes.

Host cut/failure tests establish software recovery behavior. Physical latency,
worker stack margin and timing acceptance require separate measurements.

## 0.15.247 — finite non-timing LoRa TX diagnostic

Add an explicit own-device GM diagnostic build for source-independent PHY and
scheduler isolation. Its default-off, once-per-boot36s arm uses local monotonic
phase and physical capture, with the original packet lengths, hopping, precharge,
cutoffs and fault protections. A72s total ledger cap and less than12s new-charge
limit apply. Admission leaves room for the original complete pair before expiry.

Diagnostic packets carry an invalid `DX` timing header and no UTC, context or
authentication tag. The LoRa view remains time-invalid with no selected source.
Production timing source/admission requirements remain unchanged. This is a test
facility, not source or client timing acceptance.

## 0.15.246 — passive launch attribution and idle flash preparation

Prepare slow-mode ledger pages during idle reception and cache preparation for
the current store sequence. Both cadences promote the bounded precharge/staged
transition after flash returns. Original charging, source expiry, launch windows,
FOLLOW limits and permanent fault protection remain in force.

Per-attempt diagnostics separate prepare/commit cost, postcommit lead, first due
check and fresh source values, using the existing diagnostic scratch allocation.
Compact diagnostics expose TX inhibition separately from RX activity. IRQ fault
records distinguish a completed status response, chip-status rejection and a
transport failure. The soak collector saves one bounded warning snapshot and a
separate first terminal snapshot through its existing console owner.

Host boundary tests are software evidence; source and receiver hardware timing
acceptance is separate. No absolute UTC or range qualification is implied.

## 0.15.245 — slow passive timing and autonomous reception diagnostics

Add explicit schedule2 with60s precision,300s META,62s physical expiry and362s
context expiry. Normal GM/RC slow images request RX at boot; configured own-GNSS
primary/backup TX is fenced by serving GM7 state and explicit handoff/readmission.
Deferred precision/META obligations retry through fresh rendezvous and fully
charged admission, without discovery retries or catch-up bursts. Historical
debt, persistent faults and original source/FOLLOW deadlines remain binding.

Add bounded `lora-diag`, trained-RMS/60s UI behavior, and an independent read-only
soak collector with a two-META-cycle gate, retained failures and finite disk/run
limits. These are implementation changes, not hardware acceptance. See the
historical wire2 contract (`git show
f482c4f:protocol/lora_passive_v2/README.md`) and the
[soak guide](../../docs/t096/lora-soak.md).

## 0.15.244 — retire proven pre-FHSS cancellations after closure

After verified hardware closure, the live owner may cancel a precharged pair
when it proves no SYNC or FOLLOW SetTx was submitted. DTS traffic stays fully
charged, with seed/cursor unchanged; fresh source/context admission is still
required. Possible FHSS transmission, reset ambiguity and existing disables
remain fault-latched. No installed fault is automatically cleared.

Publish transmitter status at50Hz while retaining2ms hardware polling and
event capture, reducing diagnostic work in the bounded priority5 interval.
Receiver publication and the original source/RF limits remain unchanged.

## 0.15.243 — combine completed-pair persistence with the next precharge

Capture validated FOLLOW completion in RAM, retaining the original durable
pending pair until the next precharge includes its final cursor/cooldowns.
Clean stop flushes that completion only after hardware closure. Reset before
either commit still disables FHSS; failed flush still fails closed. Expose
checkpoint_dirty separately from logical pending state. This removes one flash
write per beat after a120s run completed25 pairs but missed three launch slots.
Use the quiescent interval immediately after FOLLOW to prepare the next page.

## 0.15.242 — prepare the complete durable pair before admission

Ensure the spare-page preparation succeeds before every new reservation, even
when FOLLOW confirmation leaves little idle time. Preparation stays outside
active RF and at background priority. If it misses a target, retry admission
on the next admissible fixed-grid slot without backdating or charging it.
Storage-latency diagnostics now include preparation as well as record writes.

## 0.15.241 — retain raw TX completion status and use chip one-shot mode

Use Semtech's zero-timeout single-packet SetTx mode for the passive variant.
The existing finite MCU compare/PPI FEM cutoff, reset, original source endpoint
and2ms command-commit bound remain unchanged. This removes a shorter independent
RTC timeout as a possible competing deadline; it does not establish the cause
of the observed GetIrqStatus EIO. Genuine IRQ/status errors remain terminal.

Retain raw chip status alongside IRQ flags even when that status rejects the
read, and expose the existing full16-word fault record with its original boot
in LoRa diagnostics. This preserves evidence when the ordinary journal is full.

## 0.15.240 — protect passive TX transitions from background scheduling delay

Keep priority11 except within350ms of a TX launch or completion, where the
owner uses priority5 above the priority6 UI renderer. Actual native traces
showed an89ms late wake despite1.18s precharge lead and555ms maximum storage.
Flash writes explicitly return to priority11; drain remains priority9, and
controller/interrupt priorities, RF windows and source checks remain unchanged.

## 0.15.239 — expose passive launch admission timing

Report reservation lead, launch lateness, frozen-source remaining time and
source phase using storage otherwise reserved for receiver counts. Keep actual
receiver counts zero on TX. Begin storage preparation up to1.2s before the
unchanged slot after observing native commits as long as655ms. Source and RF
deadline checks remain unchanged.
Keep a fresh context unpublished until META actually completes; a refused
META must retry on a later META slot before DISC or a timing pair is allowed.

## 0.15.238 — precharge the next admissible META after context loss

Select the future META slot before applying the storage lead when a new
context skips intervening DISC slots. Previously that path waited until META's
RF deadline to begin the durable write, causing a late cancellation. Preserve
the fixed grid, skipped distribution indices and full airtime reservations.
Exercise reboot at a non-META index with a500ms storage delay.

## 0.15.237 — remove flash latency from passive TX deadlines

Precharge up to750ms before the fixed slot and refresh the physical source
snapshot after storage. Keep the whole pair durably pending while capturing
SYNC in RAM; commit cursor/cooldown after FOLLOW, outside its250–300ms launch
gap. Reset during the pair still disables FHSS. Report maximum storage latency.

On a used native checkpoint, conservatively carry every recorded bucket into
the new boot's current bucket for a full new hour, preserving seed, cursor,
distribution and faults. Require a4s control guard and20s channel cooldown
from the default-off boot. Initial migration still requires proven silence.
This replaces the used-ledger hour wait without crediting any prior elapsed
time or refunding reserved airtime. Wire cadence and source limits are unchanged.

## 0.15.236 — retain the original physical source endpoint through SetTx

Carry the selected export's capture epoch and original endpoint into passive
submission. Before SPI and at actual command commit, require the entire frame
budget and launch margin to fit that frozen capture-clock horizon. Later source
updates cannot renew a staged transaction. A deferred staged command resets
before NSS release and drains normally; genuine transport faults stay terminal.
Use fresh time, roster and error checks for the same-own-source refresh case.

At boot admission after the existing proven silence guard, initialize the fixed
monotonic slot phase200ms after the own source's four-second boundary, leaving
room for META inside its1.5s physical PPS horizon. The label remains unqualified
UTC; it only selects phase. Preserve that phase through service/context restarts;
keep4/12s cadence,2s SYNC offset,250–300ms FOLLOW gap and all ledgers unchanged.

## 0.15.235 — distinguish own-source refresh from bridge clipping

For the passive own-GNSS wire, a routine HF/kernel projection of the same live
GM deadline retains the physical source export. The PT deadline still takes
the earlier value. Source loss, expired/stopped grants, root incarnation and
source epoch changes still fence immediately. Ordinary wire5 behavior remains
unchanged. Exercise the actual bridge and publisher together with quantized
kernel samples, plus source/context/expiry negatives.

## 0.15.234 — drain source cancellation during passive startup

A source withdrawal can inhibit reset/TCXO/SPI startup before any transmission.
Treat that fenced cancellation as a bounded drain, allowing a later qualified
source to start normally. Preserve permanent handling for unfenced errors and
hardware faults. Regression cases withdraw during both startup and initial
retune, require closure without a fault, then verify fresh source recovery.

## 0.15.233 — preserve the actual GM source incarnation

Carry the qualified GM runtime root boot separately from the transmitter's
physical boot. Context rotation fences the radio and requires fresh META;
a new root incarnation may restart its own epoch only with an increasing local
stream. Preserve physical seed/cursor/debt across those changes. The causal PPS
observer and diagnostics retain both identities. Host owner cases now exercise
a physical boot distinct from its own-GM root incarnation.

## 0.15.232 — keep durable writes outside radio deadlines

Precharge the upcoming slot up to300ms before its unchanged RF target. Freeze
SYNC's original source mapping before durable confirmation can wait for flash.
On withdrawal, acknowledge peripheral closure before writing the fail-closed
checkpoint; a latched cancellation prevents another launch even if the source
recovers while the worker is yielding. Host cases include150ms durable commits
and500ms fault writes.

Support an installer-only qualification of an otherwise untouched initial
ledger after a proven actual RF-silent hour. The second record must retain the
original factory/seed and byte-identical zero-debt checkpoint. Firmware consumes
this one-use initial proof before admission and never creates it. Ordinary
reboots and any used ledger retain the conservative hour guard. No seed, cursor,
airtime debt or pending fault can be reset through this path.

## 0.15.231 — bound passive status publication and source withdrawal

Compute the rolling ledger and capture projection outside the IRQ-masked
publication lock. Split reporting from packet/crypto stack frames. The source
owner immediately inhibits the radio on source withdrawal; the worker then
performs the original bounded drain without treating legitimate withdrawal as
a peripheral fault. Keep background priority, RAM and stack reserves unchanged.
Host regression checks require ledger calculation with interrupts enabled.
Hardware acceptance remains pending.

## 0.15.230 — explicit passive LoRa fast laboratory variant

Add a default-off native `LAB_FAST_4_12` service with passive DISC/META/SYNC/FOLLOW,
4/12s cadence, original-event6/18s expiry, bounded fitting and no client TX/RTT.
A verified append/commit ledger in app-owned flash preserves airtime, hop cursor
and incomplete-pair faults. Actual one-hour boot quarantine conservatively ages
prior debt without reseeding. The source accepts only its qualified own-GNSS map;
BLE forwarding remains unsupported. Driver hooks capture DTS RxDone, FHSS
HeaderValid, original TX BUSY start and independent TxDone/cutoff timing.

Host checks cover wire/HMAC, rolling occupancy, owner sequences, withdrawal,
expiry, storage interruption and page crossing. Native variant inspection keeps
the existing static RAM, stack and BLE reserves. Physical installation, relative
precision, RF behavior and slow acceptance require their separate measured gates.
Reproduce this historical wire2 experimental contract with
`git show f482c4f:protocol/lora_passive_v2/README.md`.

## 0.15.229 — learn a per-receiver RTT baseline and noise floor

Use the first two successful RTT exchanges in each authenticated source context
to freeze a receiver-specific half-RTT baseline (their mean). The second startup
exchange is due at the next admitted opportunity, without the long client
cooldown. The floor is the larger of1us and the two measurements' absolute
difference. Later refreshes retain the baseline and ordinary15–30min cadence.

The watch correction holds at the baseline inside the floor or for negative
residuals; it adds the full positive excess only when it exceeds the floor.
The LoRa page shows BASE0/2 or1/2 during learning, then a below-floor indication
or positive ToF/excess RTT. Raw RF RTT values/events remain unchanged in
diagnostics, with a separate rtt_base tuple. Reboot, context, capture change,
OFF or fault clears the baseline; a same-context source outage does not renew
or erase the finite calibration cache. No receiver PPS requirement, new wire
format, source opportunity, authority, stack or buffer allowance.

## 0.15.228 — display relative ToF and excess RTT estimates

The LoRa receiver page shows signed ToF and RTT under **LoRa RTT EST**.
ToF subtracts a fixed provisional51,363,400ns nearby-device baseline from the
accepted half-RTT endpoint delay; displayed excess RTT is twice that residual.
Negative values remain visible. The baseline is specific to the current wire5
PHY/endpoints and is not an absolute range or accuracy calibration.

Reuse padding in the existing88B view for the measurement and a conservative
8s-granularity remaining lease. No added mutable RAM, radio traffic or precision
work. Stale, disabled, faulted, expired, BLE-selected and source-only displays
cannot show a current receiver estimate. Link-fit sample count and packet age
share a row; source metadata and transmitter layout remain available.

## 0.15.227 — rearm calibration for a fresh authenticated context

A LoRa-only receiver can qualify its first RTT request in a new authenticated
context without inheriting the previous context's15–30min refresh cooldown.
Rearm once on a different nonzero authenticated cached context, including C5
before the matching full D5 companion. Fresh metadata, four-point rate fit and
20s without usable BLE still gate transmission. Repeated same-context metadata
or time withdrawal preserves failed-attempt backoff; serial/boot nonce uniqueness
and the source's60s opportunity floor are unchanged. No added mutable state.

## 0.15.226 — keep coarse RTT turnaround after packet completion

Start OFFER request guards and source listening from validated completion
observed by the worker, separately from the hardware TX_START/RX_HEADER clock
endpoints. Clamp the source window to its original reservation before ordinary
timing. Keep the original physical10s transaction deadline for requests,
responses and follow-ups; completion observations never renew a precision map.

A due full-slot opportunity or admitted reply precedes advisory TZ/name/quality
traffic; ordinary timing still wins. An on-time provisional request header may
finish within the existing finite driver bound, requiring the same generation,
epoch, RxDone and CRC. Late/foreign headers cannot extend the listen window.
All stacks, cutoffs, physical holds and authority restrictions remain unchanged.

## 0.15.225 — retain late safe closure without resetting BLE

The original200ms LoRa drain still fails if its acknowledgment arrives late.
When DMA, reset, FEM and capture ownership all independently prove closed, count
and expose the missed deadline and allow optional internal recovery from those
closed resources. A late app/flash drain returns ETIMEDOUT; repeated polling or
metadata cannot turn it into success. Any missing safety acknowledgment or
peripheral fault retains terminal handling. Drain promotion precedes deadline
creation; BLE priorities, the deadline and all physical fences are unchanged.

Diagnostics expose the original deadline, promotion, first poll and actual
closure time in the existing512B scan reserve. No timely closure is inferred
from a late observation. RF event semantics and rate-expiry behavior are unchanged.

## 0.15.224 — continuous coarse watch at rate-fit expiry

At the original24s LoRa rate-fit deadline, retain only the phase accumulated
up to that deadline and continue coarse watch extrapolation at nominal rate.
This prevents an artificial clock step when rate confidence expires, including
a late worker publication and negative oscillator correction. A fresh physical
pair resets the coarse phase carry. Original12s physical and20s display holds,
metadata, calibration expiry and source/context fences are unchanged.

The independent LoRa shadow map now expires at that same original fit deadline;
nominal-rate coarse fallback cannot masquerade as a newly qualified precision
map. Expired/missing PPS records remain explicit and PPS never trains LoRa.
The wire5 RF endpoints and driver behavior are unchanged.

## 0.15.223 — capture TX preamble start and RX explicit header

Move LoRa timestamps to hardware BUSY falling at TX preamble start and first
HeaderValid rising on RX, preserving original maps/generations and requiring
exact same-packet completion/CRC. A self-disabling PPI group freezes the first
edge even when BLE delays software. RX retains the early IRQ until completion;
its FEM stays enabled. Separate TX-only DIO/FEM-clear and existing independent
cutoff preserve bounded transmission. Missing/mixed/error events are dropped.

Breaking wire5 headers and authentication domains distinguish these endpoints
from earlier TxDone/RxDone timing. The measured RTT still includes decoded
header and modem delay; its bounded effective ceiling is250ms. No inferred RF
epoch, symbol-airtime subtraction or fixed measured-bias constant is used.
RX RF-arrival and antenna calibration remain unavailable on the documented
SX1262 interface. Physical PPS results remain separate from host/native checks.

## 0.15.222 — separate diagnostic formatting stack lifetimes

Dispatch LoRa, shadow-PPS and clock replies before entering the general console
reply frame. Their temporary snapshots and formatting frames no longer stack
on top of the general reply's locals. Main, radio and observer stack allocations,
reply buffers, diagnostic schemas and timing behavior are unchanged. This closes
the zero main-stack headroom found during the first .221 live PPS capture;
native frame inspection and repeated live queries remain separate checks.

## 0.15.221 — observe LoRa clock phase against independent PPS

The existing causal shadow-PPS history can now observe the selected LoRa watch
map in GM or RC mode. It freezes the actual rate, physical timing anchor and
live RTT completion-delay correction before each PPS; later maps cannot improve
an earlier witness. BLE/LoRa withdrawals retire only their own observer input.
Raw shadow schema2 identifies the input, applied LoRa correction and uncorrected
phase. Input changes restart phase-blind startup qualification. PPS observations
never train LoRa or grant normal clock/source authority.

LoRa diagnostics retain the four matched RTT events, rate and capture incarnation
while their calibration context remains live. The result measures DIO1
completion delay, including modem receive/transmit offsets and propagation; it
is not a distance or calibrated propagation measurement. No fixed millisecond
subtraction, PHY change or new timing reservation is introduced. Hardware
PPS comparison remains a separate measurement gate.

## 0.15.220 — first RTT due after passive stabilization

A receiver's first request is immediately due, including across local owner
startup before any request has been armed. It can take the first admitted
source OFFER after its valid four-point rate fit and existing 20s no-BLE gate,
without an additional initial 60s client wait. Source pacing, hash admission,
silence/refusal, failed-attempt backoff and later successful refresh intervals
are unchanged. Temporary lab mode also leaves this initial request due.
This is a client policy update using the unchanged .219 source/diagnostic wire.

## 0.15.219 — temporary accelerated RTT diagnostics

Boot-bound CDC `lora-rtt 01` enables a five-minute volatile lab cadence:
5s source opportunities/retry floor, 5–15s failed-client backoff, and 15–30s
successful refresh. Query `lora-rtt`; `lora-rtt 00`, lease expiry or reboot
restores production timers. A mode exit preserves the original calibration
expiry and schedules the next request using production limits. BLE preference,
20s loss eligibility, physical event checks, radio deadlines and priority stay
unchanged. TZ cadence and the coarse4/P4 wire remain unchanged.

The .218 production-timer trial retained 359 snapshots (354 completed coarse
watch frames, 338 LoRa-selected) and no new source opportunity in its finite
240s RTT window. Its missing measurement is preserved separately from the
completed GM/RC/TZ/BLE checks and .217 physical RTT observation.

## 0.15.218 — separate link calibration from time availability

Keep a finite same-context link-delay cache across transient source withdrawal;
withdraw time immediately and require new physical timing for recovery. Neither
metadata nor packets renew calibration. Context/capture change, OFF, fault and
original expiry remain fences. Local context reacquisition may request after a
60s cooldown. This client policy uses the unchanged coarse4/P4 source contract.

The .217 finite trial completed one RTT (estimated effective mean link delay
1640501ns) and a 75s cooldown, retaining availability gaps. Its later RC check
asserted a completed display frame synchronously with timing acquisition; that
incomplete field population remains separate. No calibrated UTC claim is made.

## 0.15.217 — retain causal RTT request ingress

Preserve the original physical request RxDone projection before source-map
turnover, then require the exact verified RX event. Account for original ingress
time while consuming delayed processing from the existing transaction lifetime.
Widen the coarse request window to1.75s and client jitter to500..1000ms, retaining
the beacon guard and opportunistic response policy. Append optional refusal
reasons to diagnostics. Fence forwarded TZ to the exact current root/boot/epoch
and clear its old lease on source-context replacement. No timing/companion packet
layout or authority change.

The preceding .216 finite paired test retained working LoRa time/TZ but completed
zero RTTs: two client expiries, one source RX/refusal, no radio faults. It remains
a failed acquisition population; it does not qualify calibrated timing.

## 0.15.216 — optional LoRa RTT and coarse TZ

- Add bounded source-opened REQUEST/RESPONSE/FOLLOW measurements only for current
  LoRa-only listeners. One pending transaction, rate-limited opportunities,
  randomized admission/backoff, actual physical event stamps, optional responses
  and normal no-reply expiry preserve the BLE and ordinary LoRa timing owners.
- Keep a separate receiver rate/delay watch map in both GM and RC profiles;
  grant no serving-GM, HOT/election, BLE relay, RC7/RC9 or USB timing authority.
- Break the LoRa coarse companion to revision4 and domain PTOBR8D4 for the atomic
  selected-source TZ pair. Preserve timing/name layouts and all UTC coordinates.
  Other target ports are deferred; no compatibility path is provided.
- Retain hardware cutoffs, bounded shutdown and worker allocations; separately
  cap the complete new RTT/TZ mutable addition at512B against .215. Native and
  hardware verification remain separate from independent timing qualification.

## 0.15.215 — Restore the LoRa watch and coherent front screens

Restore the original Casio watch geometry, **LOR** source, separate live local
PPS indication, **LOR RMS**, GM/RC footer and RX bars. The dial reads **.25Hz**
for the unchanged four-second timing cadence. RF and Precision now use the same
selected LoRa snapshot, actual packet RSSI and valid relative link fit. Ordinary
BLE rendering and source preference remain unchanged.

An optional authenticated wire3 type3 packet supplies the immediate emitter's
actual name. It is accepted only against the current full time-valid companion
context, with its own monotonic sequence and original companion expiry. Names
never supply time or renew timing, coordination or USB permission. The listener
does not substitute a local alias; the transmitter supplies its resolved custom
NAME or verified unit label. Existing timing/companion bytes and vectors remain
unchanged. Name traffic yields to timing and existing FEM deadline guards.

A separate coarse display continuation lasts at most20 seconds from the original
physical pair, bridging an isolated miss while retaining the original12-second
functional/coordination limit. OFF, faults, context changes and applicable source
withdrawal revoke it. A completed relative fit may remain visible during ordinary
block rollover for less than24 seconds from its original endpoint, only with
current12-second timing input. Real fit reset reasons clear that result. The
publisher also refreshes evaluation time after preemptible event capture, closing
the same old-timestamp/new-model failure addressed by .214 in the UI worker.

Production-body checks cover authenticated naming, replay/context invalidation,
actual packet-status conversion, single-miss display continuity, original expiry,
fit provenance/rollover, timestamp preemption, both main publication paths and
front-three native pixels. Native inspection separately counts the complete
name/strength/display-state addition against a256-byte cap. These software
checks do not establish hardware continuity, optical appearance or UTC accuracy;
exact-device observations remain separate.

## 0.15.214 — Keep LoRa display snapshots in one time domain

Refresh the UI evaluation timestamp after copying each immutable model. A
publisher can preempt button/recovery work after the loop timestamp; comparing
its newer model with that earlier time briefly withdrew a valid LoRa clock.
Normalize microsecond LoRa samples to the renderer's millisecond bucket, with
the matching fractional UTC subtraction. A valid sample in the same bucket no
longer looks future-dated. Actual future buckets, arithmetic overflow/underflow,
faults, disabled reception and the original expiry still withdraw the clock.
The exclusive deadline is conservatively floored, never extended.

Host regressions exercise all 1,000 fractional microsecond positions, a publisher
preempting the actual worker before model copies, completed rendered dial pixels,
and independent negative controls for both original defects. A subsequent .213
hardware window had exposed a transient display withdrawal while the LoRa sample
was well inside its hold limit; its failure is retained separately. The .213
physical transmit-map repair, source leases, RF cadence, menu controls, BLE
parking and authority remain unchanged. Host tests do not establish hardware
continuity or independently measured accuracy.

## 0.15.213 — Preserve LoRa corrections and show the estimate dial

Preserve the original causal map projection of an already captured physical
TX edge before rapid source-map turnover can evict its formula. The provisional
projection becomes a correction only after the ordinary radio worker verifies
TxDone with the exact generation, capture epoch and tick in the same stream.
This also covers preemption before the transmit call returns. Source withdrawal,
context changes, shortened original limits, launch failure and closure retire
the provisional result. Newer formulas never map an earlier event.

A current authenticated LoRa UTC estimate can show the analog dial without BLE
or PLL qualification. The source remains visibly **LoRa**, with **ESTIMATE** and
**ACC --**; the clock and saver suppress PPS/BLE/GM authority indications. A real
expiry displays **LoRa WAIT** and withdraws the time/dial. The original 12-second
hold, four-second transmission cadence, BLE preference, sole configured
transmitter and all source/election/USB permissions remain unchanged. Menu holds
remain two seconds and idle timeout five seconds.

Production-body sanitizer regressions cover delayed map eviction, preempted
launch retirement, exact-event mismatches, original-limit shortening, withdrawal,
fault/stop fences, 180 seconds of synthetic display continuity and the exact
expiry boundary. These are host tests and rendered fixtures, not hardware
acceptance or independently measured UTC accuracy.

## 0.15.212 — Park BLE without restarting GM; two-second menu holds

BLE RX OFF now drains and parks the active BLE owner in both profiles. The
previous GM OFF path resumed its owner and could elect/serve as GM. OFF no
longer configures RC, resumes GM, advances incarnation or restarts the UI/time/
LoRa routines. The watch suppresses BLE/local-GNSS timing while parked and may
use only fresh independent LoRa reception. Automatic BLE/no-sync recovery stays
disabled; core/LoRa fault protection and original drain deadlines remain active.
Profile selection while OFF changes only the next requested profile. BLE ON
admits a fresh local authenticated context.

Menu holds are now exactly 2.0 seconds; every earlier debounced observed release
is short. Raw-edge classification retains release-debounce protection. Bounded
console checks use a 2200 ms hold. These controls do not qualify RF or UTC timing.

## 0.15.211 — One-button watch menu and receive controls

A 2.5-second hold on any ordinary GM/RC page opens the watch-style menu.
Tap advances through the enabled rows and a separate hold selects; the opening
hold cannot activate an item. Exit or five seconds without a press restores
the invoking page. The menu exposes opposite GM/RC mode, orderly power off,
BLE timing RX, the enrolled LoRa RX/TX role and Exit. Action labels update after
changes, which keep the menu open. TC-03's TX restriction in RC and existing
GM-entry TX re-arm policy remain intact. DC/PC controls remain separate.

BLE RX changes drain the current owner under its existing deadline, retire
old timing/admission state and resume in a fresh incarnation. RC parks while
RX is off; GM disables passive host/native discovery while retaining its
qualified local GNSS and client-serving path. Re-enabling reception uses local
discovery and fresh authentication. These volatile receive controls do not
persist a mesh selection or relax source qualification.

The identity/source/boot-bound `menu` query exposes menu/input/render state.
Explicit `menu tap` and `menu hold` requests inject bounded 120/2700 ms presses
through the same debounce/gesture path; `menu cancel` cancels a queued request.
No console request can latch the button indefinitely. These commands support
exact-device bench checks; physical button feel remains an operator check.

## 0.15.210 — Restore configured transmitter on GM entry

The explicitly factory-bound sole LoRa transmitter requests TX ON whenever its
profile changes from RC to GM. Its existing boot request is ON; a manual OFF
remains effective during the current GM session. Listener requests and images
without a transmitter binding retain their existing behavior. All source, fault,
maintenance and bounded radio-drain gates remain in force. Host regressions cover
repeated transitions, concurrent flag updates, listeners, disabled configuration
and fault/drain fences. Exact-device boot defaults remain private build inputs.

## 0.15.209 — Receive coarse changes while timing is locked

Keep the existing passive scan active for a selected normal TZ parent after
precision synchronization. The previous policy stopped it once timing was
usable, preventing later GM ANN/relay capability changes from reaching the
metadata owner. Preserve the scan interval/window, GATT/closure guards, PC and
legacy policy, precision payloads and timing authority. An ingress/owner
regression covers initial unknown followed by fresh authenticated TZ updates.

The complete frozen production host suite, eight provisioning checks, nine
console checks and all three own-device native inspections passed. TC-01/02/04
received .209 with actual application/protected-region readback; TC-03 was
excluded. The finite direct window failed availability amid qualified-source
dropouts, despite correct accepted pairs and local conversions. The full relay
window also failed availability with 26/117 known pairs per unit. The 600-request
USB probe returned only unavailable timing sources. See the
[automatic-TZ results](../../docs/t096/auto-time-zone-plan.md#local-209-results--29-october-2026)
for populations, retained predecessor failures and outstanding hardware gates.

The subsequent operator-authorized TC-03 update passed its own native inspection,
complete application/protected-prefix/tail readback and fresh RC boot, bringing
all four devices to .209. Its default TZ mode is auto; GM selects from own GNSS
and receivers inherit the serving source's pair.

The four-device 600-second direct window passed; both TC-03 and TC-04 returned
600/600 fresh valid USB UTC records. The 600-second relay window failed availability:
TC-03 had its intended route and precision lock/map in 96/116 samples, with 20
unavailable local conversions. Its TZ pair stayed correct in all 117 status
replies. Preserve the complete failed population; relay timing and full wire
certification remain open.

## 0.15.208 — Serving GM local timezone display

Evaluate the serving GM's local TZ status with its own qualified UTC snapshot,
using the same admission snapshot as its receivers. A serving GM has no follower
clock, so the prior display path reported unknown despite transmitting a known
pair. Preserve UTC, timing permission and precision calculations. An actual-body
regression covers the absent follower, DST transition and source-withdrawal gates.

## 0.15.207 — Western Florida automatic coverage

Resolve Florida's western Panhandle west of 86W to the Chicago calendar, while
keeping the 86W–85W band ambiguous and the eastern interior on New York. The
authored interior cuts reference the federal boundary description; they do not
claim to reproduce its river, waterway or county detail. Public interior and
ambiguous-band tests accompany the mapping. The .206 live acquisition exposed
the omitted western region and is preserved as a failed test.

## 0.15.206 — GM location-based timezone and DST

Select a rough regional zone from newly accepted own-GNSS coordinates, then
compute its current offset from pinned 2026f calendars through 2031. Three
minute-spaced matching fixes establish a zone; ambiguous/stale input permits
at most ten minutes from the last confirmation before unknown/UTC. Manual-zone
mode follows a chosen calendar; explicit manual-offset mode remains fixed.

Propagate dynamic pairs and explicit unknown through existing authenticated
coarse fields. Direct receivers consume ordered selected-GM ANN; relays reuse
the existing admission challenge to order changed snapshots. Scope/replay
fences and unknown withdrawal prevent old pairs from returning. UTC, precision
payloads, source/mesh epochs, USB coordinates and existing timing authority
remain unchanged. Normal builds default to auto; separate profiles reject TZ
configuration. Receipts bind the mode and selected database.

The generated image is 5738 B: 98 public names share 20 calendars/135 transitions.
All 97 IANA principal-location outcomes are retained (38 correct, 59 ambiguous,
zero wrong); this is coverage, not geographic accuracy qualification. Complete
added mutable state is capped at 256 B, with existing radio/USB/stack gates intact.
Native preparation and actual hardware acceptance remain separate records.

## 0.15.205 — Local time on the front clock

When coarse mesh TZ metadata is known and leased, page 1 and its analog
screensaver show local time. Both clock faces use the same offset; Chicago
-300 displays CDT and -360 displays CST. Unknown or expired metadata falls
back to UTC. Other valid forwarded regions use LOC until a label is available.
Source time, USB, diagnostics and precision remain UTC. No automatic DST or
geographic detection is added.

## 0.15.204 — Kernel uptime for standby GM time zone leases

Start the standby GM's coarse TZ lease from kernel uptime after an accepted
selected-root announcement. The prior path passed a past receipt timestamp to
a future timing-permission converter, which rejected it and left TZ unknown.
The four-byte wire format, three-period lease and precision behavior are unchanged.
An actual production-body regression covers the rejected old conversion and
selected-root/authentication gates.

## 0.15.203 — Consistent coarse wire layout in the native controller

Compile the application and both GM7 controller libraries with the same TZ wire
selection. Their shared job contains the coarse advertisement array, so different
selections change its layout and prevent reservations. Native inspection now
rejects missing or inconsistent flags in the actual compiler commands, including
the generated controller sources. Preserve the failed .202 acquisition attempt;
this correction still requires fresh hardware certification.

## 0.15.202 — Coarse mesh time zone

Add four authenticated TZ bytes to GM7 coarse control, JOIN and RC coarse control/capability
metadata, with explicit breaking coarse revisions and manual CDT (ID2/-300).
An RC learns the mesh pair from its authenticated parent and relays it unchanged.
Its coarse presence lease is three advertising periods and renews from existing
parent advertisements independently of precision correction/lock/map expiry.
G1/GR3/RC7 precision layouts, UTC clock calculations and USB timestamps retain
their existing behavior. No automatic TZ/DST selection is enabled.

The compact implementation uses a208B static allocation allowance versus the same-input
.201 image and unchanged RC8/radio/USB/stack reserves.
Builders use the shared compiler-output retention lifecycle. Offline historical
codecs remain explicit; normal runtime does not accept the old coarse wire.
Hardware installation and certification require their separate recorded gates.

## 0.15.201 — Preserve armed takeover across leader reboot

A new boot advertisement overlapping the old leader's cached advertisements
no longer clears an already armed HOT commitment or rejects its reservation.
Duplicate boots remain excluded from ordinary peer selection; only fresh
contact from the exact old leader can renew its silence deadline. Console
GM00 reports `leader_boot_overlap` using the existing snapshot storage.
The service regression reproduces the old disarm and follows receiver closure,
local-clock reservation, completed ANN, inherited epoch and precision enable.

## 0.15.200 — Retain HOT across total leader loss

Keep an already qualified, nominated HOT armed when the leader timing stream
expires. Drain the old receiver and promote the retained map when available;
otherwise use the independently qualified local source while preserving the
original epoch. A delayed control attempt may use the existing five-second HOT
lease instead of falling into the thirty-second cold election. Source health,
nomination revocation and fresh incumbent contact still cancel takeover.
Console gm00 reports hot_armed, takeover_due and takeover_clock without adding
static memory. No precision qualification is inferred from local fallback.

## 0.15.199 — Keep healthy leadership after late first G1

Treat the three-second first-G1 target as a latency diagnostic after committed
HOT promotion. A late or missing observation no longer withdraws a healthy GM
into the thirty-second cold election. Precision retains actual source expiry.
Expose handover_deadline_misses on gm00 and record the missed target once in
the existing journal. Source loss still withdraws; late/missing regressions pass.

## 0.15.198 — Preserve qualification through inherited-map promotion

A deliberate HOT takeover replaces the local GNSS UTC map with the retained
leader map. Start the UTC comparison at that map switch so an ordinary offset
does not falsely reset healthy-source dwell for30 seconds. All later UTC
comparisons and existing GNSS/capture/expiry checks remain active.

## 0.15.197 — One-shot callback lifetime

Keep ticker start completion with its native job slot. The pinned controller
retains one-shot callbacks after the start acknowledgment and can call them
again when a collision skips the event. A late failure now reports a dropped
control job; it cannot write a returned stack frame or release the operation
semaphore twice. The regression exercises delayed failure and drained reuse.

Disable the per-call source register witness. Ordinary retained crash capture,
exact-build offline decoding and its192-byte thread stack window remain enabled.
Follower reset counters and HOT transition diagnostics remain available.

## 0.15.196 — follower reset diagnostics

GM7 page9 exposes cumulative receiver withdrawals, their calling PC, and scope
reset counts/reason bits to diagnose repeated follower reacquisition. These
observations confer no clock authority. Four counters add16 bytes of static RAM.

## 0.15.195 — Distinguish unavailable association from scope change

Preserve bounded nomination preference when a same-boot candidate temporarily
cannot report its mesh association; a positively different mesh still removes
it immediately. Report explicit source ineligibility before the resulting empty
association, so console diagnostics identify the actionable cause.

## 0.15.194 — Sticky HOT nomination and switchover diagnostics

Retain the current same-scope candidate through up to30s of missing STATUS or
transient preparation loss. Explicit ineligibility, withdrawal/quarantine and
scope changes still remove it. Actual HOT confirmation and handover freshness
remain unchanged. Accuracy/variance fluctuations do not preempt the nominee;
configured priority or clock-class improvement retains the10s policy dwell.
Console gm00 records nomination count, cause, previous identity/boot, change
time and hold age; journal stages8/9 preserve old/new identities and full boots.
Apply upstream Zephyr PR123163 inquiry boundary correction to generated ticker.
Hardware acceptance is recorded separately; this is not a CPU-crash fix claim.

## 0.15.193 — Serialize native and HCI controller calls

GM submit, drain and phase updates now share one thread-side lock with HCI
commands. The pinned controller has a shared ticker completion semaphore, a
single-producer THREAD queue and a shared disable mayfly. Concurrent callers
could consume each other's completion and return with a stack callback still
pending. The lock preserves that single-caller contract while interrupt radio
work continues normally. No host Bluetooth call is made under the lock.
This repairs a reproduced race; attribution of historical CPU faults remains
unproven. GM protocol and scheduling tolerances are unchanged.

## 0.15.192 — Keep a successful takeover serving through schedule offset

A valid first G1 could be followed by a forced withdrawal solely because its
preferred management-frame placement differed by more than1.5ms. Continue
serving and use the existing bounded8us phase nudges instead. Source expiry,
actual first-G1 deadline, ownership and receiver precision checks are unchanged.
The service regression reproduces the old withdrawal and covers both offset
signs, near-half-frame offsets and repeated-sample suppression.

## 0.15.191 — Restore capture and retain the older live leader

An LLL-scheduled management AUX receive uses the primary scanner's cleanup
path when preempted or when its scan duration expires. Release its exact
PACKETPTR capture there, before the duplicate-done early return. Previously
that path could leave CC1 owned by management and block subsequent G1 capture
until another matching AUX completion. Queued cancellation cannot release the
current radio owner. No timing thresholds or wire protocol changes.

COLD followers also retain an older leader while authenticated G1/ROLE contact
advances, even when its ANN expires. Previously only ACTIVE/HOT/reserved GMs
excluded a newer contender at that point, allowing an ordinary follower to
switch away from a live older mesh. Actual contact expiry still permits ordinary
rediscovery. A regression reproduces the prior switch and checks both cases.

The regression executes the generated scanner cleanup and both production
capture adapters, reproduces the old failure, and verifies immediate G1 capture,
duplicate cleanup, foreign-owner rejection and failed-driver release behavior.
Hardware validation is pending; the separate CPU fault remains unresolved.

## 0.15.190 — Bounded journal capacity and periodic AUX classification

At startup only, a valid pending crash with no append capacity can reclaim a
page containing eight fully validated foreign ordinary schema5 events. Current,
crash, fault, unknown and malformed pages remain protected. The prior committed
crash page survives every erase/write boundary; the unchanged508B payload plus
4B commit and exact readbacks must succeed before acknowledgment or witness
arming. Captured-bank and public synthetic regressions cover interrupted writes,
conservative refusal and surviving-generation sequencing. Pending RAM is not
guaranteed across power loss, and torn occupied protected pages may still block.

Correct two parent pointers when the shared non-chain ULL AUX path has already
classified a receive report as periodic sync. A hash-pinned generated source
keeps the public dependency checkout unchanged. Actual production-body tests
cover periodic completion/continuation/stop, extended scanning and deferred
release; no assertion, reference-count, timer or exchange policy is removed.
GM/RC profiles, GATT, RC9, relay, USB and precision policy are unchanged. This is
offline preparation, not proof of a hardware trigger, CPU repair or sustained HOT.

## 0.15.189 — Functional GM shadow readiness separate from precision lock

A GM with a current same-scope fitted map, physical phase enclosure at most2ms,
fresh correction/source evidence and independent qualified local GNSS/PPS can
advertise shadow readiness and become the ordinary nominated HOT without the
strict receiver PLL lock label. The receiver's125ns phase/strict200ns history
and10s convergence dwell continue to govern its precision LOCK indication;
they no longer gate functional GM nomination. Reported RMS and precision lock
remain truthful. Missing or stale maps, wrong scope, unbounded phase and loss of
local source qualification still prevent new readiness. The existing retained
prediction bounds, source expiry, stop-before-start handoff, three-second HOT
bound and30-second ordinary fallback are unchanged.

The .188 ordinary-client eligibility and passive ARM witness remain included.
Normal RC profile GATT, RC9, relay and all shared servo policy are unchanged.
This is offline preparation: natural CPU corruption, sustained HOT and physical
output accuracy remain unresolved or unqualified.

## 0.15.188 — Ordinary RC source selection and passive ARM snapshot witness

Only an ACTIVE GM with the existing live JOIN source envelope advertises ordinary
connectable RC service. Followers retain GM management discovery, scanning and
local PPS/shadow readiness. Source loss, merge, yield or stop cancels an ordinary
JOIN through its existing callback drain; it cannot return a source-less ACCEPT.
Returning to actual ACTIVE restores ordinary admission. RC profile GATT, RC9,
relay and the functional/strict timing estimators are unchanged.

This diagnostic canary adds an explicit AAPCS assembly frame around the existing
source snapshot body. It records entry, post-call and saved callee registers and
traps a real mismatch before restoring or returning. It does not repair the
unresolved CPU corruption. The additional active frame is88B; original32B stack
arguments and return value are preserved. Native disassembly/CFI and actual
Cortex-M4 QEMU tests cover the production source/UTC path and synthetic offline
boundary violations. They do not reproduce full Zephyr/IRQ concurrency.

No retained allocation is added. After a previous crash has been durably saved
and read back, an active GM may reuse128B of the existing512B record for the
witness. Crash schema8 retains64B thread and64B ISR windows; the lost thread
range is original bytes64..191. Normal RC, inactive and unavailable witnesses
retain schema7's full192B thread capture. Earlier formats remain distinct.
The existing `gm 00` query exposes enabled/armed/current stage, sequence, boot,
capture-epoch low32 and prior-crash blockage. Export never acknowledges a save.

Thirty-second ordinary fallback, three-second HOT bound, source/physical expiry,
GM/RC profile separation and all publication fences remain. This is offline
diagnostic preparation; CPU repair, sustained HOT and output accuracy are not
established by the image or tests.

## 0.15.187 — Recover from delayed GM processing snapshots

Carry the completion handler's refreshed same-domain bridge back to its caller.
A stale processing snapshot or unavailable post-MAC clock read rejects that
operation without permanently failing the GM owner or erasing its lineage and
peers. A rejected snapshot cannot publish output, renew a captured receipt or
extend a source deadline. STOP and withdrawal always suppress output, including
when processing time is unavailable; an invalid sample cannot create a fresh RF
negative timestamp. An unread completion stays queued for a later valid cycle.

The existing GM diagnostic page adds owner failure, time rejection count and
local functional/physical source category without increasing static state.
The quality page distinguishes an owner fault from ordinary synchronization wait.
Real capture-domain changes, source/map expiry, physical HOT qualification,
30-second ordinary election quiet and the three-second HOT bound remain.
Wire packets and normal RC receive/GATT/RC9 behavior are unchanged.

Host regressions execute the production completion/cycle/owner ordering with
an advancing clock, delayed completion, transient clock unavailability, old and
future receipts, original expiry, explicit stop, true epoch changes and genuine
counter exhaustion. Offline tests and native builds do not establish hardware
recovery or precision qualification; the previously observed CPU fault remains
unresolved.

## 0.15.186 — Durable broadcast GM following and asymmetric merge

- Ordinary non-HOT fallback and initial election wait at least30s of leader silence; designated HOT retains the fast3s path. Reuse retained control fields for replay floors/receipt derivation to preserve the normal RC static-memory budget.

GM profiles follow authenticated direct G1 through the existing RC matcher and
causal fitter without JOIN, ANN source leases or control refresh sessions.
Ordinary ANN/ROLE selects identity and full UTC lineage; self-ACTIVE ROLE can
independently stop a newer mesh and begin listening. Only the newer ACTIVE
yields. A progressing authenticated direct header inhibits duplicate output
before fitting; retained publication floors are scoped to source/train. Actual
matched original/correction expiry still bounds time and map exports. Local
GNSS/PPS capture and source maps continue across receive and role changes.

Prepare ordinary traffic up to100ms ahead, including the next frame; remove
the3–7ms lucky-poll gate, completed-primary copy dependency, ANN-only silence
clock, source-expiry RX shutdown, exact diagnostic-generation gate, redundant
250ms correction gate and additional5s shadow preparation dwell. Control RX
overflow counts a lost observation; GM precision record loss retires association
and reacquires through the same receiver. Real clock/driver faults stay distinct.
HOT nomination/ordinary STATUS echo and three immutable YIELD/WITHDRAW copies
remain. Normal RC admission/GATT, RC9, relay, USB and LoRa behavior is preserved.

See the [implementation guide](../../docs/t096/gm7-implementation.md) for timer
policy, replay limits and offline checks. Physical multi-GM acceptance and the
separate unexplained CPU faults remain open; no flash or hardware qualification
is implied.

## 0.15.184 — Simplified control admission and active-mesh discovery

S1 separates one causal peer/boot freshness fact from physical timing descriptor
admission. Fresh ordinary ANN/STATUS no longer renegotiate control on role,
lineage or source/train changes; a losing newer ACTIVE stops before physical
following. Keep exact descriptor lineage/token/generations, source expiry,
replay/terminal floors and real timing readiness. Delayed ANCHOR cannot erase
newer accepted control. Reduce pending nonces four→one and remove A1 reserved
frames, identity-bit copies, frozen retry UTC/residues/attempt state. Diversify
one immutable ordinary copy per frame across45/50/55ms, with the existing three
controller contexts and one bounded response arbitration. Ordinary nomination,
next STATUS HOT and three immutable YIELD/WITHDRAW copies retain their guards.
Pin enabled GM scanning to37 without phase-driven restarts. Add one bounded,
owner-validated USB YIELD request for an already announced, fresh ordinary HOT;
equal-quality nodes can yield without inventing quality differences. DC/RC and
stale source/scope/nominee requests remain fenced; command acceptance is not RF
completion.

Add authenticated heard-only peer display with unknown timers and distinct
fresh-control/descriptor facts, plus bounded RX/TX/event/merge/source records in
the existing journal. Preserve ordinary RC/client GATT/RC9, relays, USB, LoRa and
the .181/.182/.183 fixes. Production-body offline tests and native inspection
remain separate from actual RF convergence/HOT/events, unexplained CPU faults,
endurance and calibrated UTC/output acceptance. See the S1 amendment and GM7
implementation guide for exact scope and reproducible checks.

## 0.15.183 — Sample source processing time after its coherent input

Copy the GM7 clock metadata and physical source map together, then refresh the
paired processing clock under that same bounded lock before evaluating ages.
A PPS or RMC published after the earlier cycle timestamp could otherwise look
like future input and reset qualification despite being current. Return the
validated bridge to the caller; failed or changed clock domains remain fenced.
Keep original GNSS/PPS timestamps, freshness horizons, dwell and HOT/stop gates.
The focused regression fails on the original production ordering and passes
with the correction, using synthetic kernel/capture interleavings. This does
not establish the exact field withdrawal trigger or resolve CPU corruption.
The offline crash decoder also stops before CFI when the original or recovered
PC lies outside allocated executable ELF sections; raw registers remain intact.

## 0.15.182 — Reopen PT from a fresh GM control grant

Publish the GM7 grant, anchor, roster and bounded resume atomically. A control
withdrawal previously left PT stopped after a later valid local election or
authenticated follower contact. Separate this fast mailbox operation from HCI
consumption and preserve service stop, fatal/resource, original expiry and HOT
handoff precedence. Fence old or in-flight PT output and LoRa/shadow exports
against the current full binding and original horizons. First GM opt-in waits
for an unmanaged PT job to finish its exports. Two bits use existing input
padding; ordinary RC publication remains on its original path. Add named
`pt_stopped`, `pt_managed` and `pt_binding_matches` observations to `gm 00`,
without changing its existing keys or diagnostic storage. Focused tests execute
the real producer, PT, codec and native start/stop bodies with fake HAL/HCI.
These are offline behavior checks; actual RF delivery and the separate CPU
corruption remain unqualified.

## 0.15.181 — Allow initial election after an expired remote timing map

After the GM7 owner grants an initial election, use the independently qualified
local physical source to place its first ANNOUNCE. A retained remote lineage
without a live delivered timing map previously suppressed the reservation even
after all initial-election checks passed. Retain that lineage for birth, founder
and term inheritance. Fresh incumbents, rank, quiet/backoff, local GNSS dwell,
source expiry, HOT takeover and negative scheduling keep their existing checks.
A focused production-cycle regression covers first-ANN completion and these
guards with fake kernel/HAL/RF boundaries. This does not identify the separate
CPU corruption or establish hardware election or timing qualification.

## 0.15.180 — Retain a bounded CPU crash record and persist on reboot

Keep the existing256B fault capsule and add one512B retained record with original
integer registers, exact source/build/silicon/boot identity and up to192B of
known thread stack plus64B of ISR stack. Fatal capture uses only bounded static
storage and direct reads of known allocations, without flash or kernel locks.
Before radio startup, the existing bank0 owner appends one schema7 journal slot
and verifies payload plus commit before acknowledging RAM handoff. Latest crash
and ordinary-event pages are independently preserved across source upgrades;
no safe capacity or failed handoff leaves RAM pending and reports a separate
persistence error without blocking healthy GM startup. No bank1 or enrollment
writes are added. Read-only diag chunks0100–0107 export retained data; the offline
decoder requires the exact build and stops CFI unwinding at unavailable context.
Increase the GM7 ISR reserve from2176 to3072B for the fatal path; actual native
resource review remains required. This diagnostic change does not identify or
fix the unexplained CPU corruption, and does not qualify physical retention,
failover, UTC accuracy or hardware operation.

## 0.15.179 — Keep GM owner liveness on the CONTROL watchdog

Remove the GM7-only terminal check that counted queue and execution wall time
against 100 ms. The transport's existing 100 ms operation deadline starts at
worker execution; these were different budgets. Preserve serialization and cost
diagnostics, the original 30-second accepted-CONTROL watchdog, source/RF expiry
and the original cleanup deadline. RC behavior is unchanged. A focused production
supervisor-to-watchdog composition retains stale-owner, expiry and error gates.
The field wall overrun's delaying call and separate CPU corruption remain unknown.

## 0.15.178 — Refresh processing time after GM receive

Refresh the same-epoch processing bridge after owner receive, which independently
samples time during decoding. Passing its older timestamp to the next REQUEST
operation could permanently stop a cold GM before its first request. Preserve
the captured RX time, original deadlines and all qualification checks. The
bootstrap composition now also runs with an advancing owner clock. The separate
CPU pointer-corruption faults remain unresolved.

## 0.15.177 — Bootstrap GM followers before a physical phase map

Allow an authenticated ordinary ANNOUNCE locator to place a bounded nonce
REQUEST without qualified local GNSS or an already selected G1 map. Treat its
primary/discovery-copy phase as a guess; it grants no positive output, STATUS,
source, phase or HOT authority. Freeze retry-placement UTC in the immutable
REQUEST job's existing storage and use its actual RF START at completion,
preserving the A1 residues and original nonce/source deadlines. Keep ANCHOR,
subsequent control and captured G1 admission independent. Production-body tests
compose actual causal bootstrap with the normal full-identity GRv3/G1 receiver,
including older retained self lineage, absent UTC, refusal and response loss.
Includes version176's normal JOIN and resumed-progress corrections and retains
version175's fault diagnostics. The separate version174 CPU fault remains
unresolved; these offline checks establish no hardware qualification.

## 0.15.176 — Preserve time-client initialization and resumed progress

Retain the GM7 server's incoming normal JOIN connection through its existing
MTU/discovery and authenticated time exchange. Previously its outgoing-control
policy could retire that connection on the first owner poll. Keep the original
expiry, release, shutdown and callback drain limits; ordinary RC services are
unchanged. On a fully drained GM resume, record one actual CONTROL handoff sample
and retire the prior completed close state and current authority flags. A dormant
publication could otherwise trigger the unchanged30s progress watchdog before
the first resumed publication, particularly after a long RC interval. Queries
and pending reset retries do not refresh this sample. The original watchdog
decisions, transition bounds and source validity checks remain. Version175's
register diagnostics remain; the separate version174 CPU fault is unresolved.

## 0.15.175 — Preserve hardware fault registers

Diagnostic-only normal GM/RC candidate: enable the pinned kernel's extra
exception information and retain supplied integer registers in the same64word
fault capsule. Format4 uses actual memory/bus/usage exception provenance and
checked ISR-stack bounds before reading the saved callee registers. Formats2/3
remain readable; controller/assertion failures retain format3. SCB values are
post-kernel-clear and cannot establish BFAR validity. The separate watchdog role
record and all source, radio, HOT, RC/GATT/relay and timing behavior remain
unchanged. This collects evidence for an unexplained hardware BusFault observed
with version174; it does not claim to fix that fault or establish acceptance.

## 0.15.174 — Retire refused GM reservations

Roll back a refused first-ANNOUNCE reservation before releasing its job, and
retire absent completion at the original end. Process measured results first;
retain possibly exposed lineage and fence stale callbacks. Consume each original
primary opportunity once. Allow25ms of CPU construction lead while preserving
RF windows, actual3ms native admission, immutable samples/expiry and handoff
deadlines. Include29ms in the negative-only phase enclosure. Add same-size local
reservation-stage/error/failure diagnostics and distinct native timing refusal
codes. Actual service/controller regressions cover refusal-to-success recovery,
late result processing, early-queue cancellation and explicit fake CPU delays.
Ordinary RC/GATT/relay and other clients remain unchanged. These offline results
do not establish hardware acceptance or calibrated accuracy.

## 0.15.173 — Bind GM resume and physical UTC samples

Bind the current capture epoch only when an explicit RC-to-GM transition has
drained its old owners. Keep running-worker epoch faults terminal. Stop cancels
pending reset/start; failed start retains ordinary cleanup ownership and error.
Pair physical functional UTC with its actual capture tick and project to a fresh
same-epoch bridge for phase scheduling. Preserve coarse fallback timestamps,
original source horizons, backstep fences and the independent60s GNSS dwell.
Version172 could reject cold RC-to-GM resume at epoch0, and variable capture
latency could appear as a false UTC backstep. Actual dispatcher/service/source
tests cover both failures, warm transitions, cancellation, expiry and errors.
Ordinary RC/GATT/relay, USB, LoRa, DC and PC contracts remain unchanged. Offline
tests and builds do not establish hardware acceptance or calibrated accuracy.

## 0.15.172 — Serialize the GM clock pair

Sample the kernel/HF bridge in a bounded IRQ critical section so scheduler or IRQ
preemption cannot turn a healthy HF domain into a spurious wide-pair ESTALE. The
100us enclosure, physical domain/epoch faults and original deadlines remain
unchanged. Restore the prior IRQ key on every path. No HOT policy or RC service
changes. Actual service plus actual HF-reader regressions cover preemption,
intrinsic excess latency, stale/invalid domains, epoch replacement and drain.

Version171 fixed initial asynchronous readiness, but a later worker could close
on an unprotected software clock pair. These offline checks do not establish
measured critical-section duration, RF behavior or UTC accuracy.

## 0.15.171 — Wait for the initial GM capture domain

Initial GM startup waits for the existing asynchronous capture owner to publish
its HF domain before arming diagnostics or attempting normal service. The
original boot deadline and capture timeout remain fixed; driver faults, failed
start, maintenance and poweroff cancel once and cannot revive later. Ordinary RC
startup and runtime profile switching retain their existing paths. Report pending
or terminal startup separately from active GM7 diagnostics. Version170 could
attempt GM startup before capture publication, return ESTALE, and suppress the
later start with its one-shot flag. The regression now composes actual main,
time-start, capture and GM7 service bodies with fake public driver boundaries.

New offline source/build review is required; earlier170 receipts are historical.
No RF, output-continuity or calibrated UTC qualification follows from this fix.

## 0.15.170 — GM7 offline engineering

Replace GM-profile HOT/coordinator GATT policy with implementation2 connectionless
STATUS/ANNOUNCE, causal REQUEST/ANCHOR freshness and local HOT preparation. Apply
frozen A1 discovery and C1 provisional birth/exposure semantics. Keep normal
GM-to-RC JOIN/G1/GRv3, RC7/UCS1/RC9, clients, USB, LoRa RC8, DC and PC contracts.
Add scoped GM peer ROLE timers, local owner timers, bounded native complete-event
management and prospective G1 phase arbitration. Historical GM5/6 is selected
only by the explicit regression build option.

Validation and unverified operating assumptions are recorded in the
[GM7 implementation guide](../../docs/t096/gm7-implementation.md). Offline results
and native images do not establish RF delivery, physical takeover timing,
endurance or calibrated UTC accuracy. Hardware review remains separate.

Detailed release and validation notes, moved from the T096 README and build guide.
Entries describe their source version at the time; older policies, deadlines and
candidate labels are historical, not current operating instructions.

For current behavior, use the [T096 README](README.md),
[GM operating guide](../../docs/t096/gm-operations.md),
[build guide](../../docs/t096/build.md) and
[diagnostics](../../docs/t096/diagnostics.md). The
[project changelog](../../CHANGELOG.md) retains the wider release chronology,
including versions not repeated here. Test results do not qualify hardware;
failures, missing observations and unknown accuracy bounds remain part of each record.

Copyright (c) 2026 Jonathan Yantis. Original documentation: MIT. Third-party
patches retain their [source notices](NOTICE.md).

## 0.15.169 — Preserve PPS phase in the UTC basis

The source UTC owner now selects a whole-second offset from its coarse UTC
observation. Previously it froze the arbitrary UART/servo fraction into the
authenticated offset, shifting every downstream UTC timestamp even after the
PPS-relative map converged. Nearest-second selection refuses exact half-second
ties and overflow. Existing offset immutability, contradiction/source fences,
map availability and original deadlines remain. Unknown PPS/UTC association
stays unknown; this arithmetic fix does not certify the absolute second label
or GNSS/GPIO/RF accuracy. GM election and role policy are unchanged.

## 0.15.168 — Report actual GNSS HDOP

GD2 adds checksum-valid GGA HDOP in dimensionless hundredths to the reported
GNSS status and unchanged election quality. The 90-byte record has a new version
and MAC domain; the decoder retains strict 88-byte GD1 support with HDOP unknown.
Blank, negative, malformed, overflowing or unsupported-precision HDOP stays
unknown without changing ordinary GGA/time acceptance. The field fits existing
clock-view padding. Metadata cadence, TTL, precision and source qualification
remain unchanged. The local clock query exposes GGA age and raw HDOP for audits.

## 0.15.167 — More frequent source diagnostic windows

GD and GS alternate in the existing one-second nonprecision update, publishing
a fresh GD report no earlier than two seconds after its last successful update.
This gives passive clients five times the GD exposure of the original ten-second
cadence. The 88-byte record, 30-second diagnostic TTL, advertiser count,
controller limits, precision packets and qualification/failover gates are unchanged.
Reception remains subject to the client's actual radio opportunities; retained
historical diagnostics are not current source evidence.

## 0.15.166 — Occasional source diagnostics

A compact authenticated GD1 announcement reports the serving root's actual GNSS
fix/PPS observations, qualification result, satellites and snapshot ages, plus
its unchanged election quality tuple. One existing nonprecision advertising
window per ten seconds carries the 88-byte report; other windows retain GS.
Precision packets, controller data limits and qualification/failover gates stay
unchanged. Clients bind the original report to root/boot/mesh epoch and retain
independent expiry/replay fences. Reported quality is descriptive, including
unknown accuracy and variance; DOP, antenna health and UTC traceability are not
measured. Host, native and field validation are recorded separately.

## 0.15.165 — Mesh epoch inheritance

One mesh source epoch is inherited through authenticated G5 STATUS6 and retained
through successive GM replacements, failovers, temporary source/transport loss
and runtime role changes. Only an unassociated first standalone ACTIVE creates
a new epoch. Local physical generations continue to fence qualification,
withdrawal, UTC translation and finite grants independently. Root, boot and
publication/train changes still fence old timing maps. The group key epoch is
unchanged. STATUS is now 164 bytes with a versioned MAC; upgrade participating
GMs together. Public G1/RC7/LoRa timing layouts are unchanged.

The production-body regression exercises eight successive replacements until
all original identities are gone, plus independent source requalification.
UTC-path tests use distinct local and mesh epochs. Host/native results and
finite hardware observations are separate; no phase-continuous handoff or
absolute UTC accuracy is implied.

## 0.15.164 — LoRa startup watchdog ownership

Version164 prevents the independent LoRa watchdog from interpreting startup
flash-scan bytes as live owner state. One boot-zero atomic readiness word outside
the reused scratch union is published after LoRa initialization and before worker
launch. Until then the observer returns before reading that union. The original
30s monitored-stall bound, terminal-first-cause rule and sticky hardware fault
remain. This adds one atomic word; native resource deltas are a separate check.
No timer, retry, controller, pairing or RF policy changes.

A composed actual scanner/LoRa regression reproduces the old pre-initialization
timeout and later START/EIO record with zero SPI transfers, using a synthetic
valid public journal record and explicit observer interleavings. It verifies the
new gate, initialization publication and unchanged post-initialization watchdog
bounds. The ownership gap and unchanged LoRa bodies predate163. The two observed
163 startup recoveries match this chain, but their erased prior scan rows are
unavailable; the exact physical triggering row remains an inference. This fix
does not address or classify the separate historical controller assertions.

## 0.15.163 — Pinned controller fixes and failure diagnostics

Version163 brings two pinned public controller fixes into generated copies of
ordinary native GM/RC, including explicit verbose builds. The Zephyr
[radio-disable fix](https://github.com/zephyrproject-rtos/zephyr/commit/355648a69f5137c68d86fe577ddb256e7da74d12)
resets timer PPI/DPPI routes before clearing SHORTS and requesting DISABLE.
The ZMK fork's [connection cancellation fix](https://github.com/zmkfirmware/zephyr/commit/10ba6d0cb38bc3d258775d27982f707599320085)
changes same-owner zero-exchange central/peripheral preemption from EBUSY to
ECANCELED. Forced-event protection and asynchronous completion remain. Full
public patches, Apache-2.0 provenance, input/output hashes and exact source
membership are recorded; the pinned SDK checkout is unchanged. DC/PC and
BabbleSim are excluded. Queue capacity, assertions, priorities, timers, pairing,
precision policy and RF configuration remain unchanged.

Actual-source host controls distinguish the old cleanup route and cancellation
behavior, retain ownership until an explicitly delivered fake DISABLED interrupt,
then run actual connection ISR cleanup and FIFO retirement. Missing completion
still reaches the original full-queue assertion. HAL/IRQ, LLCP/HCI, ticker and
mayfly boundaries remain models. These fixes require native and field checks;
neither test establishes the physical initiator of the source162 failures.

Version163 also improves diagnostics for the unresolved controller fatal.
On failed prepare allocation only, four previously unused counter words retain
current LLL owner/abort callback and existing preempt, mayfly and ticker state
under the same IRQ fence as the seven queued preparations. The two pre-existing
preempt callback objects move one-for-one; no healthy controller hook, new state,
queue capacity, timer, priority or protocol policy is added. Exact source/build
mode and CRC are required for decoding. A current cut does not establish why
retirement stopped. Native and physical acceptance remain separate.

A rejected optional health note no longer consumes its detail window or reported
counter changes. It retries through the existing one-second throttle and alternate
watchdog opportunities, normally every two seconds; admitted healthy detail keeps
its original60s cadence. This corrects reproduced diagnostic delivery loss, not
the controller fatal. Console admission does not acknowledge host delivery.

## 0.15.162 — Current-session health refresh and generation retirement

Version162 keeps authenticated current-session source health fresh through the
existing accepted clock map when a new HELLO echo is too wide to replace that
map. It rechecks the original record expiry with the old map and its drift;
map evidence, source expiry, finite grants and all timers remain unchanged.
Changed sessions, missing or aged maps cannot use this path. A production-wire
regression covers the refresh and negative cases in the ordinary G5 suite.
This fixes an offline reproduced source-refresh inconsistency matching a field
withdrawal class; it does not establish the cause of the separate silent peer
or qualify physical HOT durability.

Version162 also retires receiver generation floors when a former ACTIVE
leaves that role. Its own issuance counter and outstanding grant deadlines are
preserved; an unrelated new GM may start at a lower generation. Same-GM
HOT/COLD retries retain their replay floors. The regression composes actual
native JOIN admission, STATUS and signed management after the role change.

## 0.15.161 — PPS/HOT durations and shadow-page restoration

Version161 restores the continuous PPS duration on every GM precision screen
and the HOT duration for the standby, using the existing hold timestamps.
The GM Bluetooth beat icon is restored beside RMS. ACTIVE duration, COLD
reception and stream RMS remain visible. This corrects
the160 display regression. Dedicated shadow page6 again works for GM and RC
profiles under its existing source/serving-GM guards; GM precision page2 stays
observational, while RC precision sampling remains enabled. No protocol timer changes.

## 0.15.160 — COLD timing reception

Version160 lets every COLD GM follow the ordinary authenticated precision stream
using the existing passive leaf receiver path. COLD remains outside the selected
GM/HOT control pair and gains no successor grant or output permission by receiving
time. This supersedes the earlier no-PA COLD policy and removes the LoRa-TX-only
exception. Independent local GNSS qualification continues.

The precision screen always presents current stream RMS (or -- when unavailable),
with COLD STANDBY/TIMING SYNC status for an unappointed receiver. GM shadow-PPS
sampling is held off on precision page2 while troubleshooting. RC precision page2
and dedicated page6 in either profile retain intentional shadow sampling; stream RMS and shadow PPS
statistics are distinct. Timer, election and controller policies are unchanged;
the retained prepare-FIFO fatal remains unresolved.

## 0.15.159 — Fresh standby input before readiness checks

Version159 refreshes coherent direct PT input before the G5 HOT/ACQUIRING
readiness tick, preserving the PT owner's observation timestamp and expiry.
ACTIVE, COLD, RC and relay paths retain their existing timing update. This fixes
an offline reproduced stale CONTROL-input refusal; it changes no election,
takeover, timer or RF policy and does not resolve the open controller failures.
The normal HOT page is observational; only dedicated shadow page6 requests
and arms PPS sampling. This is not evidence of a controller-crash cause.
The separate stream-loss takeover draft remains evaluation-only.

## 0.15.157 — Ticker progress under competing reservations

Version157 orders force before age within the existing ticker class. A queued
connection restart could otherwise cause two competing ACL reservations to defer
to each other indefinitely. The focused actual-body regression reproduces this
under oversubscribed DLE reservations; it proves sampled callback progress, not
field causation or universal fairness. Cross-class precision precedence, timers,
pairing, RF configuration and source156 diagnostics remain unchanged. Native and
field qualification are separate gates.
Run the focused portable regression with
`python3 firmware/t096/tools/ticker_fairness_tests.py --deps artifacts/deps --out artifacts/ticker-fairness`.
It extracts queued production bodies from the pinned dependency; counter/compare
HAL, mayfly delivery and LLCP/LLL completion remain explicit fake boundaries.
The ordinary `tools/test.py` suite includes it.

## 0.15.156 — Quiet prepare-FIFO failure capture

Version156 reuses the existing prepare-FIFO observer only when enqueue fails.
Normal native GM/RC images retain the failed owner and seven queued owners/flags,
without successful-operation counters or periodic timing/controller streams.
Existing capsule schema3 replaces its latency/interrupted-frame region; source,
boot, assertion, PA status and CRC remain. Unavailable or incomplete cuts are
UNKNOWN. Queue capacity, assertions, timers, pairing and RF policy are unchanged.
This diagnostic candidate still requires native/field checks and does not fix
or qualify HOT durability. See [source156 decoding](../../docs/t096/diagnostics.md#prepare-fifo-failure-only-capture-source156).

Version156 normal native GM/RC builds include quiet prepare-FIFO failure capture.
Its generated ULL mode/hash is pinned and inspected separately from the explicit
verbose canary. Ordinary builds contain no success counters or periodic controller/
timing streams; DC/PC exclude the capture. Source155's patch identities and the
upstream scheduler policy remain frozen. The full host runner covers actual
MFIFO and retained-capsule fixtures; native static/stack/flash and exact-device
checks remain separate gates. See the [source156 schema](../../docs/t096/diagnostics.md#prepare-fifo-failure-only-capture-source156)
for UNKNOWN handling and the schema3 loss of secondary IRQ/thread-frame fields.

## 0.15.155 — Controller failure diagnostics

Version155 adds failure-only capture of the original peripheral latency-cancel
callback status before its unchanged controller assertion. Three more first-fault
journal records expose current connection/ticker counters and marks. Generated
controller copies use a separate pinned diagnostic patch; the upstream backport
and existing precision scheduling policy remain unchanged. No timer, retry,
pairing rule, periodic probe or retained storage is added. These diagnostics
classify failures; they do not establish a fix or durable HOT operation.
See [source155 decoding](../../docs/t096/diagnostics.md#controller-failure-snapshot-source155).

Version155 normal native GM/RC builds apply a separate hash-pinned controller
diagnostic patch to generated copies of ticker.c and ull_peripheral.c. The
upstream91430 patch, existing precision scheduling policy and SDK checkout stay
unchanged. Native inspection requires exact generated hashes and one compiled
copy of each of the three controller translation units; DC/PC exclude the new
fault diagnostics. Run with ordinary, nonoptimized Python so generator assertions
remain enabled. The focused production-body/decoder/generator checks are:

```sh
CC=clang python3 firmware/t096/tools/controller_fault_diag_tests.py --deps artifacts/deps --out artifacts/check-controller-fault
```

The full host runner includes these checks. Fault hooks use the existing fatal
PA lane and first-fault journal, documented in the [source155 schema](../../docs/t096/diagnostics.md#controller-failure-snapshot-source155).
Full native static/stack/flash checks, exact-device installation and bounded
observations remain separate gates. Passing fixture schedules does not establish
field ordering, a controller fix or HOT durability.

## 0.15.154 — Controller retirement snapshot

Version154 extends that first-disconnect snapshot with current controller/LLCP
scalars under the same short native IRQ fence. Three fault-only journal records
report handle matching, local procedure/state, PRT and expiry counters. No SDK
patch, reference change, periodic probe, queue or static storage is added.
A current handle is not a controller incarnation; an inactive slot cannot prove
HCI-buffer blockage. Timer, pairing and radio behavior remain frozen.

## 0.15.153 — Disconnect host snapshot

Version153 adds a fault-only internal host snapshot at the existing first
unretired-disconnect timeout. Host state and TX/deferred work flags occupy
existing fault-record padding and unused watchdog detail bits; no timer,
pairing, radio rule, storage capacity or console cadence changes. These separate
samples narrow the stalled boundary without proving its cause. Durable physical
HOT remains unqualified. See [snapshot decoding](../../docs/t096/diagnostics.md#disconnect-host-snapshot-source153).

## 0.15.152 — CONTROL failure classification

Version152 records the accepted CONTROL failure subtype and service error in the
existing watchdog capsule, without changing reset behavior, deadlines or storage.
It distinguishes stale CONTROL publication, terminal service error and expired
incomplete closure. This is diagnostic coverage, not a crash correction; physical
pair durability remains unqualified. See [capsule decoding](../../docs/t096/diagnostics.md#control-watchdog-detail-source152).

## 0.15.151 — Shared control work budget

Version151 shares the existing1s budget across G5 initiation and each CONTROL
pass's GATT work; ordinary RC retains100ms. G5 scan-stop retries share the existing
5s retirement bound. G5 inventory/control queues defer to original authenticated
expiry, while HELLO and legacy coarse-time guards remain. Delayed callback and
JOIN/STATUS tests cover renewal, aggregate work and original expiry. Physical radio fairness
and sustained pair durability remain unqualified.

Version151 shares the existing1s G5 duration across initiation and aggregate GATT
work per CONTROL pass. G5 scan-stop retries use the existing5s retirement budget.
Queued G5 STATUS and non-HELLO control records retain original session/signed
expiry instead of an additional500ms queue-age gate. Ordinary RC, HELLO, source
and precision checks remain unchanged. Public tests include delayed callbacks,
queue work, original expiry and reference retention; physical radio fairness
and sustained HOT durability still require field checks.

## 0.15.150 — Quiet ordinary builds and incumbent contact

Version150 keeps unsolicited timing and controller console streams in explicit
controller-diagnostic builds only. Ordinary images retain the bounded timing
journal, explicit queries and independent watchdog/fault capture. This reduces
formatting and USB work without changing protocol, source or ownership bounds.
COLD clocks use their existing sparse discovery opportunity to renew a live
known incumbent before considering unrelated inventory. A reproduced native
scheduler case previously let competing candidates consume the120s contact
window. New JOIN/STATUS proof is still required; an unreachable incumbent keeps
its original expiry and fallback. No timer, queue or authority is added.
The149 physical run failed with an unretired incoming connection; this diagnostic
reduction is not a demonstrated fix or proof that diagnostics caused the failure.

Version150 ordinary GM/RC builds also omit the unsolicited timing console stream.
The existing `--controller-diagnostics` option enables both timing and controller
streams. Explicit timing queries, the bounded journal and watchdog remain active
in ordinary builds. Compare exact ordinary and diagnostic images under the same
placement, roles and bounded observation cadence before attributing any failure
to diagnostic load; host and native checks alone do not measure that effect.

## 0.15.149 — Control budget and conditional grant ownership

Version149 unifies G5 management freshness, READY, contact, acquisition and repair
around one45s control budget. The original90s successor grant is conditional:
an ACTIVE issuer retains its outstanding control owner through that grant's
original expiry, even if a phase or peer-proof window expires. It cannot mint a
replacement while confirmation is pending. Matching confirmation completes the
original attempt; a confirmed unchanged tuple renews without repeating the initial
5s stability dwell. Changed boots, source epochs or publication require fresh
stability. Fast500ms probes, original1s records and all source/PT expiry remain
independent. No new timer storage, queue or ownership buffer is added.

The148 physical run met the GM receiver policy but failed HOT durability:78/78
cohorts over600s had no network/radio errors, with a longest complete ACTIVE/HOT
interval of53.938s. LoRa TX and RC correction progressed. The first readiness
horizon lapse remains unexplained; the subsequent10s repair timeout is confirmed.
Version149 is an offline candidate until separately built and observed on hardware.

Normal GM version0.15.149 uses [G5 ACTIVE/HOT/COLD](../../docs/t096/gm-standby.md).
Authenticated control maps each remote instant with its own original conservative
clock-drift guard; a long finite-grant deadline cannot shorten a separate record
TTL. G5 uses1s original control records and500ms probes with90s finite grants.
Source/PT validity, wire layout and stored state remain unchanged. Legacy control
records retain250ms.
Its outer coordination type19/domain5 is distinct from the preserved inner
AUTH_CONFIG5, legacy JOINv4 and RC7 timing. During a staged update, updated RC
images can receive legacy timing; enter GM only with the explicitly compatible
G5 population. Existing old GM control cannot mint a new finite successor grant.

## 0.15.148 — Passive LoRa policy for solo GMs

Version148 permits passive LoRa reception on a solo GM, including a solo
serving GNSS GM. Recent authenticated BLE participation suppresses GM reception
independently of brief PT/map loss: original10s remote membership, direct
STATUS contact (original120s), current proved/accepted JOIN, or original client
and demand leases. Local attempts and reported root/selected IDs are not contact.
Expiry is evaluated by the progressing serialized owner; no new lease or timer
is created. Silent passive listeners beyond their contact lease are unobservable.
RC reception and the sole configured GM transmitter are unaffected. Manual
`requested` remains separate from `rx_suppressed`; old LoRa UTC/coordination is
fenced immediately, while physical closure still requires every acknowledgement
within the original200ms drain. A stalled owner retains conservative suppression
until the existing watchdog recovery. The148 hardware observation verified this RX policy, but not durable HOT.

## 0.15.146–0.15.147 — Fair G5 servicing and failed HOT observations

Version147 uses one fair four-class G5 dispatcher, a shared500ms probe cadence
and1s original G5 control records. Legacy records retain250ms. The5s coordination
lease,15s finite grants and independent source/PT/replay fences remain unchanged.
Version146 formed physical HOT but lost source permission; delayed-owner wire
replays expose response traffic starving HELLO and exceeding retry capacity.
The147 host candidate passes those bounded schedules; its subsequent physical HOT failed. Durable physical HOT,
controller recovery and CONTACT reliability remain unaccepted. Matching GM
versions are required.

## 0.15.144 — Connection retirement and optional controller canary

Version144 issues normal connection closure once and retains the original2s
retirement deadline through disconnect, TX and public-call callbacks. Missing
retirement becomes a terminal service error for the existing watchdog; buffers
and references remain owned until real completion or reset. READY freshness now
shares the existing2s management lease, preserving source/PT validity and all
original message/grant bounds. An explicit diagnostic canary records controller
prepare FIFO contents in the existing fault capsule; it is off by default.
These changes do not establish the cause or resolution of the controller assert,
physical HOT durability, failover latency or UTC accuracy.
The [remaining acceptance plan](../../docs/t096/gm-standby.md#development-checkpoint-and-remaining-acceptance)
keeps admission, source qualification, HOT renewal, watchdog reset measurement
and fourth-participant testing as separate open checks.

Version0.15.144 adds `--controller-diagnostics` to the normal GM/RC build command.
It defaults off; DC/PC reject the option. The receipt, generated build identity,
watchdog binding and `controller_diagnostics:true` status distinguish this image.
It keeps the seven-entry controller FIFO and existing resource reserves. The
[diagnostic schema](../../docs/t096/diagnostics.md#controller-prepare-canary) documents the bounded
console summary and conditional retained failure snapshot. This is an observation
variant, not a controller failure workaround or hardware acceptance.

```sh
CC=clang python3 firmware/t096/tools/controller_diag_tests.py --deps artifacts/deps --out artifacts/check-controller-diag
CC=clang python3 firmware/t096/tools/gm_drain_tests.py --deps artifacts/deps --out artifacts/check-gm-retirement
CC=clang python3 firmware/t096/tools/health_tests.py --out artifacts/check-health-capsules
```

## 0.15.143 — Per-timestamp causal-map bounds

Version143 bounds each authenticated remote timestamp by its own causal-map
clock-drift distance. A future finite grant keeps its full conservative guard
without shortening a separate short message expiry. Original response clipping,
source/grant lifetimes, all cadences and repair dwell remain unchanged. A fixed
host delivery-burst regression checks continued HOT within valid map bounds;
physical RF durability and the controller preparation assertion remain open.

## 0.15.142 — Same-epoch candidate requalification

Version142 permits a newer non-ACTIVE inventory report to describe physical
requalification in the same source epoch. The withdrawal floor remains stored:
old/equal reports and same-epoch ACTIVE claims stay rejected until the existing
causal HELLO path supplies its independent proof. Inventory can nominate a peer;
it supplies no source map, HOT status or grant. No timer, state or resource changes.

## 0.15.141 — G5 ownership and dispatch

Version141 makes discovery windows start new work only. An accepted G5 transient
retains its original initiation cap (1s for G5 since151, otherwise100ms)
and5s resource expiry; JOIN/STATUS share
that original expiry, clipped by the current phase. One consumed initiation sets
the existing G5 retry opportunity, without a separate completion cooldown or
selected-anchor override. A fair pair dispatcher retains original message due
cadences and prioritizes an expiring response without restarting the ordinary
turn. CONTACT/ACQUIRE/HOT/REPAIR reuse the existing phase deadline. No stored state,
buffer, slot, source/grant lifetime or watchdog allowance is added. Host checks
cover software boundaries; physical durability remains a separate check.

## 0.15.140 — Fixed successor acquisition budget

Version140 gives a new successor acquisition one fixed45s budget, including the
existing5s stable-READY dwell. Contact remains30s; repeated exchanges cannot renew
either deadline. This allows more time for cold delivered-map convergence without
changing source, map, management, grant or repair gates. No role or state is added;
an unsuccessful selected candidate can occupy the pair15s longer. Physical
convergence and continued HOT renewal still require independent testing.

## 0.15.139 — CONTROL publication watchdog coverage

Version139 stops feeding after30s of stale CONTROL publication in either ordinary
profile, including a pending transition. A terminal service error or unfinished
closure past its original deadline stops feeding immediately on observation; the
existing30s hardware parent then resets the MCU. This adds no drain grace, state,
timer or RAM. Completed closures with historical deadlines and live COLD workers
remain valid. GPS/RF silence alone is not a worker failure. Production host tests
cover the decision; physical reset latency requires a separate hardware check.

## 0.15.138 — Change-driven source HELLO

Version138 restores the existing change-driven HELLO scheduling for new source permits
and epochs before the G5 return. It changes no source, map, grant or timeout bound.
The `network.control` diagnostic exposes existing management/pair deadlines, last
HOT withdrawal and receive latency/backlog counters without new stored state.

## 0.15.137 — Contact phase and causal anchor handoff

Version137 keeps one bounded contact phase before actual successor acquisition;
sparse COLD discovery cannot spend the PA acquisition deadline before appointment.
It also retains the original causal JOIN anchor across control promotion so a
delayed precision-owner job can acquire the selected root without fabricated timing.

## 0.15.136 — Consume latched precision close intent

Version136 prevents foreign inventory JOIN from briefly putting a serving G5
ACTIVE into passive timing mode. CONTROL consumes PT's latched close intent even
if the scope recovers between cycles, preserving the first resource-drain deadline.

## 0.15.135 — Missed inventory retry

Version135 applies the same5s retry policy to missed and completed inventory
opportunities while ACTIVE has no selected peer, retaining the original1s window,
100ms connection attempt cap and2s discovery cooldown.

## 0.15.134 — G5 ACTIVE/HOT/COLD coordination

Version134 implements [G5 ACTIVE/HOT/COLD coordination](../../docs/t096/gm-standby.md):
one serving ACTIVE, one appointed successor and a separate bounded COLD inventory.
Physical source qualification continues independently of coordination inhibition.

Finite successor grants, bounded repair/cooldown and paged `gm` diagnostics support
unstable/off-host testing. The sole requested LoRa transmitter may retain ordinary
BLE leaf timing while COLD; that exception adds no GM-control/HOT authority.
G5 has an explicit new outer control envelope; AUTH_CONFIG5 and RC7 timing are
unchanged. Host/simulator success does not qualify physical multi-GM durability.

The COLD receiver exception above is historical; source 0.15.160 supersedes it
with ordinary COLD reception.

## 0.15.132 — Bounded NSS/FEM launch commit

Version0.15.132 corrects an RF launch-availability regression: worker wakeup
after a completed SetTx was incorrectly used as the command's commit time.
The dedicated SPI1 owner now controls NSS through public GPIO, with no CS
owned by the SPI context. Successful asynchronous byte completion enables the
original360/450ms FEM cutoff and releases NSS in the same bounded GPIO/timer
fence. The later worker uses that commit upper bound; it never renews the timer.
No SPI transfer or wait runs in the completion callback. Precommit has a separate
finite360/450ms bound, the original metadata finish deadline is checked at commit,
and BUSY30ms/DMA10ms and unsafe-buffer retirement remain unchanged. Cancellation
or a rejected/failed transfer asserts reset before NSS can commit a partial
command. A known committed launch with no DONE at cutoff remains a terminal
fault; pending physical DIO capture still wins over delayed software callbacks.

The `launch` diagnostic contains `[budget_us,precommit_us32,FEM_start_us32,
NSS_commit_upper_us32,committed]`, all in the same boot-local monotonic domain.
Unsigned subtraction handles its32-bit wrap; these observations are not radio
TX-start timestamps or output-accuracy measurements. Stage9 first-fault records
identify precommit/deadline aborts. The existing512B journal scratch funds these
fields without increasing static RAM or reducing any reserve. Native inspection,
sanitizer/fake-boundary controls and actual TX progress remain separate gates.

## 0.15.131 — Foreign LoRa root constraint on GM eligibility

A live foreign LoRa root inhibits local ACTIVE/HOT unless current direct
matching-root BLE admission permits normal coordination. An immediate relay
parent cannot substitute for the actual GM. Self-root echoes remain rejected,
and original hold/withdrawal/source fences remain.

Version0.15.131 supplies the accepted physical-pair root to election as a
per-cycle negative constraint, without another static owner or reserve cut.
Timing-only root/epoch may inhibit; a matching companion boot is required for
eligibility restoration. Current authenticated direct JOIN plus direct captured
BLE map, or current direct GM control/service, permits ordinary source
readmission. The existing source/HOT/management/output fences still apply.
Relay identities, advertisements and expired scopes cannot grant eligibility.
The original LoRa hold is never renewed by metadata/query time. This policy
does not grant RC7 timing authority or prove exclusion across RF partitions.

## 0.15.130 — One-shot LoRa toggle and retained fault history

Version130 fires the LoRa toggle once at1.5s and consumes that press, while
intentional4s poweroff stays on other pages. Its schema6 journal carries the
primary fault through ordinary commits/page erases until a newer terminal
cause supersedes it, within the existing bank0 owner and RAM reserve.

Version0.15.130 carries the primary LoRa fault in schema6 bank0 records until a
newer terminal fault supersedes it. Original fault boot uses reserved words39/40;
ordinary event boot remains4/5. Reason flags0x400/0x800/0x1000 identify new fault,
carried copy and terminal primary. No extra append cadence or flash region is
used: the ordinary verified commit hands off evidence before obsolete-page
erase. Startup restores the newest valid copy. App changes keep existing
source-bound journal initialization; preserve evidence before updating.

## 0.15.129 — Launch and drain scheduling

Version0.15.129 keeps the original200ms drain bound, temporarily wakes/prioritizes
only inhibited closure above priority10 console/diagnostic work, then restores
normal priority11. BLE owner priorities remain unchanged. Before retiring a
SetTx as phase3, its full340/420ms chip timeout must still fit the original
360/450ms FEM window; a late unretired launch closes/counts/journals EINTR and
keeps existing retry cadence. A previously latched DIO keeps its physical capture.
Real phase3 timeout, SPI and unretired-DMA faults remain terminal. Stage8 records
use word4 for the original FEM-enable millisecond so launch age remains visible.

## 0.15.128 — Stalled-start cancellation

Version0.15.128 advances the driver cancellation serial before a watchdog trip.
A stalled start returning from capture/resource acquisition must fail its
original reset-release fence. The production-driver regression fails against
127 and passes with128; this does not fabricate a physical worker stall.

## 0.15.127 — Durable LoRa fault observer

Version127 captures the first LoRa fault through the existing event journal and
uses the hardware watchdog for real transport faults or a frozen owner. Unsafe
DMA is retained until MCU reset. The record distinguishes actual closure and
journal success/failure; a conditional retained reset capsule carries the cause
across a same-image watchdog boot. Source/RF silence alone never requests reset.
The journal's startup scan scratch funds this observer without added static RAM.

Version0.15.127 adds a durable LoRa fault observer. The existing diagnostic scan
scratch has a separate lifetime after initialization, before the LoRa thread is
created. No stack/controller/USB reserve is reduced. The `lora` response adds
`watchdog`, `fault_record` and `owner`; their layout is documented in the
[RC8 guide](../../protocol/rc8/README.md). Real transport errors remain latched
until physical watchdog reset; no unretired DMA buffer is reused. Journal writes
use only existing bank0 at0xe1000..0xe2fff, with normal radio-aware admission,
readback/CRC/commit and the original finite maintenance deadline (40s in145;
older images retain their own deadline). App-only updates and all672
protected-block comparisons retain their original scope; journal storage is
already outside that protected population. Conditional retained-RAM evidence is
not a power-loss durability guarantee. Physical recovery/retention and live
stack/coexistence remain separately measured exact-device gates.

## 0.15.126 — Bounded SetTx BUSY recovery

Version0.15.126 adds BUSY-high deadline recovery only for an unfinished SetTx
with healthy retired DMA. Other BUSY/transport/completed-launch faults retain
their bounds. Hardware diagnostics use existing padding for BUSY abort count
and last opcode; `sizeof(r2_lora_hw_diag)` remains52. Page7, link-fit logic and
all original reserves remain unchanged. The source change requires new exact-
device functional/coexistence checks before field acceptance.

## 0.15.125 — Prior correction validation and link diagnostics

This source corrects prior-correction validation ordering: the full immutable context
is populated before validating a carried prior event. Version124 discarded those
corrections despite mapped physical TX events. It remains an unqualified canary integration until its
separate native/resource and authorized exact-device checks pass.

Page7 shows source/parent diagnostics and an RX-only LoRa link affine residual
RMS from4..16 matched physical radio event pairs. COLLECTING/NO TIMING identify
missing local fit data. The metric measures relative consistency; it is separate
from advertised parent/BLE quality and grants no absolute accuracy bound.
Reset-aborted software launches consume their possibly transmitted sequence,
retire fully and restart at a bounded cadence; real completed-launch timeouts
remain faults. Timing and companion hardware cutoff durations are unchanged.

Version0.15.125 keeps wire3 bytes/domains while correcting prior-event preparation,
adding bounded ambiguous-launch recovery and page7 RX link affine residual RMS.
`lora_rc8_tests.py` includes an independent high-precision Decimal residual oracle
over synthetic corrected physical pairs; this is not a hardware accuracy result.
The compact LoRa view stays48B; the RX-only sufficient statistics add56B inside
the boot-role union. Complete native ELF and exact-device stack checks must still
meet the original4096B added-static ceiling without reserve reductions.

Version125 populates the immutable context before validating a prior correction;
version124 discarded that correction because its not-yet-populated context failed
validation. A production-service test now feeds two service-generated physical
timing packets through the receiver and requires an accepted prior event.

## 0.15.123–0.15.124 — RC8 wire 3 integration

This integration summary accumulated through source 0.15.146; later fixes are
recorded individually above.

The [RC8 wire3 integration](../../protocol/rc8/README.md) adds exact actual-GM or
selected authenticated locked-BLE follower exports, an independent lower-quality functional
estimate, page7 controls and a bounded priority11 radio worker. BLE remains
preferred while usable. A transmitting follower needs no local PPS; an actual
GM retains its own PPS/source gate. Timing packets carry the full root identity and source epoch; a missed companion
still permits functional acquisition. Companions describe boots, parent and measured
quality about every120 seconds and on significant changes. Cold passive freshness and total uncertainty are UNKNOWN;
optional independent admission improves assurance. RC8 grants no RC7 timing,
GM promotion, RC9 or USB authority.

The version 131 election constraint is recorded separately above. This
integration was an unqualified canary pending its own native/resource and
authorized exact-device checks.

Normal0.15.146 builds include the [RC8 wire3 integration](../../protocol/rc8/README.md).
The default transmitter factory is zero, so LoRa hardware does not start. An
explicit normal-only `--lora-transmitter-factory` takes a16-digit exact factory
identity verified against ignored T096 registry metadata. It is included in the
private build/watchdog identity; a display alias grants no permission. The
configured transmitter requests TX ON only in GM profile, including when it is
a locked authenticated GM-profile follower without local PPS. An actual serving
GM retains its qualified own PPS/source requirement. Every other enrolled T096 requests passive
RX ON. TC01 in RC profile cannot transmit or receive its own stream.

The `lora` query exposes full context/root/boot/source epoch (unknown boots stay zero
until a matching companion), current and corrected
sequence, physical captured event, original source envelope/map generation,
accept/reject/replay/cache/missing-map counters, UNKNOWN uncertainty, selected
source, actual worker stack unused bytes and bounded closure status. `lora 00/01`
controls only the configured role; page7 fires the same volatile request once at1.5 seconds. The claimed press
cannot poweroff if held longer; intentional4-second poweroff remains on other pages. Functional UNKNOWN
freshness is explicitly allowed as secondary time when normal BLE is unusable;
it grants no normal-source or future RC9 authority. Host/source/worker/radio
fake-boundary tests run in the full runner. They do not operate hardware or
qualify RF, coexistence or output accuracy. Native linked RAM must prove the4096B
added-static ceiling; existing owner/controller/USB/stack gates remain.

Wire3 retains80-byte timing packets, adds128-byte descriptive companions roughly
every120 seconds plus coalesced events, and carries root identity/source epoch
in every timing packet. Companions never renew a timing sample. Current-context
loss withdraws the sample; stale diagnostic floors cannot withdraw newer timing.
The timing cutoff remains340ms chip/360ms FEM; companions use420ms/450ms.
After packet preparation the radio owner rechecks the original timing deadline
immediately before FEM enable. Missing parent GNSS/PPS evidence remains UNKNOWN.

## 0.15.122 — Palette framebuffer

The palette/DMA arrangement recovers 7,680 bytes of static RAM.

Version 0.15.122 replaces the 25,600-byte RGB565 framebuffer with 12,800 bytes
of palette indices and one persistent 5,120-byte DMA buffer. The fixed palette
preserves all 17 original RGB565 colors; there is no second full conversion
frame. Five pixel submissions share the original 250 ms deadline and keep the
public synchronous driver's completion/abort ownership. A failed batch ends
the frame before another conversion or submission. The 4 Hz ordinary and 8 Hz
RF-page cadence, UI stack and all memory/controller inspection gates remain.
`framebuffer_tests.py` checks exact reconstructed pixels against the production
drawings' direct RGB565 sink, bounded conversion and every command/payload
failure boundary; it is also included in the full host runner. Matching physical
display, BLE/USB service and stack observations remain exact-device gates.

## 0.15.110 — Failed-parent retirement

Version 0.15.110 adds failed-parent retirement to the production selector and
durability tests. Run `rc_selection_tests.py` and `rc_durability_tests.py` using
the commands above. These cover loss deadlines, empty neighborhoods, fresh
admission of returning identities and actual-owner drain boundaries with fake
hardware. They do not qualify physical failover.

## 0.15.109 — Finite RC passive search

Version 0.15.109 makes RC passive search finite (10 ms per 20 ms interval),
retaining the degraded-parent 5 ms/20 ms watch. The focused test compiles the
actual application scan parameters and pinned primary scan preemption callback:

```sh
CC=clang python3 firmware/t096/tools/rc_passive_scan_tests.py --deps artifacts/deps --out artifacts/check-passive-scan
```

`--legacy-continuous` is an expected-failure parameter control, not a controller
queue-overflow reproduction. A canary must separately retain exact MCU boot,
source, reset reason and fault capsule through the RC-to-GM transition. No
controller assertion, queue capacity, RAM margin or cleanup deadline is changed.

## 0.15.108 — Serialize incoming GM admission

Version 0.15.108 holds the native GM G1 advertiser closed while its single
incoming transient JOIN slot owns a connection. The pinned public
`BT_LE_ADV_OPT_CONN` already includes one-time behavior; the owner now waits for
actual slot release before restarting advertising. The production discovery
suite covers retained ownership after a disconnect request and actual callback
release. `--legacy-busy-advertiser` is an expected-failure control. No static
state or deadline is added. RC marker callback tests preserve original ATT errors.

## 0.15.107 — RC admission envelope and MTU completion

Version 0.15.107 uses RC7's coarse replay interval consistently for initial
GM admission and renewal, while preserving the normal GM/control adapter's
strict 100 ms half-width. Both adapters share record validation and expiry math.
The RC MTU completion regression verifies that a previously negotiated usable
MTU can recover Unlikely Error only on a live link. No new static state or
retry is added. Both focused suites are included in the full host runner:

```sh
CC=clang python3 firmware/t096/tools/rc_gm_admission_tests.py --deps artifacts/deps --out artifacts/check-gm-admission
CC=clang python3 firmware/t096/tools/rc_mtu_tests.py --deps artifacts/deps --out artifacts/check-rc-mtu
```

## 0.15.106 — Signed serving-GM discovery

Version 0.15.106 adds signed serving-GM discovery to the RC owner. Compact
locator storage funds a fixed 40-byte failover state and queue arrival timestamps;
the static RAM inspection minimum remains unchanged. Run its production selector
and ingress checks with:

```sh
CC=clang python3 firmware/t096/tools/rc_gm_failover_tests.py --deps artifacts/deps --out artifacts/check-gm-failover
```

## 0.15.105 — Native GM scan-stop and connection drain

Version 0.15.105 bounds native GM scan-stop contention to a fixed 500ms
recovery interval, with public stop retries at most every 20ms. Success must be
observed before releasing scan ownership. A duplicate connection whose close
races a natural disconnect retains its reference until its actual callback;
Command Disallowed/Not Connected responses cannot alone release it. Missing
callbacks originally retained a two-second failure deadline; version145 uses the
negotiated supervision plus5s and a shared40s outer cleanup budget. Terminal transport
diagnostics are saved without needing a pre-fault console poll. These checks
do not extend source, authentication, election or maintenance deadlines.
Bounded native transport indices use eight-bit storage to retain the unchanged
1,024-byte static RAM inspection minimum with the additional retry state.

```sh
CC=clang python3 firmware/t096/tools/gm_drain_tests.py --deps artifacts/deps --out artifacts/check-gm-drain
```

## 0.15.100–0.15.104 — Bounded selection storage and recovery

Version 0.15.104 narrows three bounded route/admission indices without changing
their values or reducing diagnostic, stack or transport capacity. Version
0.15.103's eight-byte scheduling hint crossed a native alignment boundary and
failed the unchanged 1,024-byte static margin gate; it was not deployable.
Version 0.15.103 allows an explicit parent identity to select a direct GM as
well as a relay, with no additional static state or change to automatic selection.
Version 0.15.102 adds a source-unavailable scheduling hint to 0.15.101's
preserved retry policy and pinned AUX observations. The hint adds eight bytes
of state; native inspection still requires at least 1,024 unallocated bytes.
Version 0.15.100 introduced transport hold and earlier RC7 renewal.
Run the combined production policy and publication regressions with:

```sh
CC=clang python3 firmware/t096/tools/rc_relay_renewal_tests.py --deps artifacts/deps --out artifacts/check-relay-renewal
CC=clang python3 firmware/t096/tools/rc_source_wait_tests.py --deps artifacts/deps --out artifacts/check-source-wait
CC=clang python3 firmware/t096/tools/rc_transport_hold_tests.py --deps artifacts/deps --out artifacts/check-transport-hold
CC=clang python3 firmware/t096/tools/initiator_aux_tests.py --deps artifacts/deps --out artifacts/check-initiator-aux
```

The full host runner includes these checks. A retained periodic train carries no timing
corrections while the existing timing gates are invalid; it cannot extend a
child lease, source, map or authentication deadline. Build/native inspection and
actual protected-region/application readback remain separate hardware gates.

## 0.15.99 — Maintenance reset enumeration

With 0.15.99, explicit maintenance still drains owners and accepts commit inside
the original READY deadline. The subsequent hardware watchdog reset can take
30 seconds. Exact-device update tools must use a finite post-commit enumeration
allowance that accommodates this latency. Do not retry prepare/commit or extend
their original deadlines while waiting for the bootloader.
