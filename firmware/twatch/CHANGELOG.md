# T-Watch Ultra changelog

## 0.1.52 — Restore the battery ADC scan

- Restore the AXP2101's normal ADC scan when a diagnostic
  override directs every conversion to one input. Discard the old conversion
  and use the next measured cell voltage and the chip's own percentage.
- Record the version from the application CMake file and the actual Git
  worktree state in offline build receipts.

## 0.1.51 — Direct battery readings

- Restore direct AXP2101 percentage readings, show measured cell
  voltage and refresh Battery every five seconds. Request a gauge-only reset
  on a detected stall and keep sampling during display sleep. Experimental
  model uploads in 0.1.49 and 0.1.50 failed physical readback and were removed.

## 0.1.48 and earlier development updates

- In 0.1.48, rearm the loss survey after the same direct GM recovers, while
  retaining the five-minute survey cooldown.
- In 0.1.47, keep qualified BLE handoffs alive through brief periodic-report
  gaps during JOIN. Reserve direct-GM reception until timing loss and expedite
  owner recovery after a confirmed late primary-sync closure.

- In 0.1.46, require a fresh BLE fit strictly below 200 ns at selected PLL
  lock before recording BLE history. Retain the opening fit in diagnostics.

- In 0.1.45, gate BLE history on first PLL lock and LoRa RMS on five minutes
  since the first authenticated full META. Tap either chart to cycle through
  Peak, Current and Mean. Weight the fallback strip by actual LoRa clock time.

- In 0.1.44, retain up to 64 clock publications during display startup and
  cold rendering. Drain at most 16 per UI pass.

- In 0.1.43, add Timing history with independent BLE/LoRa fit scales,
  path-colored BLE peaks, a LoRa fallback strip and ranked BLE parent time.
  Collect history from existing publications during panel sleep.

- In 0.1.42, switch the diagnostic Bosch tilt detector off on battery and
  verify its rate on cable changes. Keep the wrist-wake accelerometer at
  12.5 Hz on both power sources.

- In 0.1.41, wake the LoRa worker on packet interrupts and reduce main-task
  polling after confirmed BLE OFF. Reuse the watchdog’s mesh snapshot for the
  display authority check. Skip legacy GNSS aid work and idle USB drain checks.
  Bound stack scans and chart aggregation while preserving battery history.

- In 0.1.40, give a pending standby create time to deliver its callback before
  cancellation. Ignore failed callbacks from a retired primary generation.
- Restart after five minutes of persistent BLE fault or main/host stall with
  BLE enabled. Preserve the restart packet across reboot, including owner
  progress, periodic HCI, LoRa, USB and storage state. Keep repeated identical
  recovery refusals from rotating out earlier evidence.

- In 0.1.39, when following a healthy GM, defer standby surveys only for
  actual direct-session renewal. A coarse refresh warning alone no longer
  suppresses relay sampling.

- In 0.1.38, give the GM more time to acquire and collect authenticated timing
  reports over an active relay. Keep the six-second survey bound and the
  healthy-handoff evidence thresholds.

- In 0.1.37, track up to three alternate relays and give each a turn across
  bounded background surveys. Prefer a sampled direct GM or a verified
  shorter path. Preserve the incumbent through admission, even when sampling
  finishes near the end of a survey, and recheck ownership after scanner calls.

- In 0.1.36, reserve the internal BLE lifecycle stack at boot so BLE OFF
  can complete when internal heap is fragmented. Keep the worker asleep when
  settled and store task-only USB console buffers in PSRAM.

- In 0.1.35, keep extended scanning active while the controller acquires a
  standby sync. `rc-parent release` returns a healthy diagnostics-pinned relay
  to AUTO with its current timing intact for a live handoff check.

- In 0.1.34, keep the LoRa replay table in PSRAM to relieve internal memory
  pressure during display startup. USB status identifies the display startup
  step that failed.

- In 0.1.33, probe alternate BLE streams while the AUTO path is healthy. A
  well-received authenticated direct GM can replace a working relay after
  fresh admission. The primary timing owner stays active
  during sampling and admission. Record probe attempts as well as established
  syncs and authenticated reports.

- In 0.1.32, let BLE OFF take over a pending parent rebind within its original
  deadline. Retire both periodic sync owners when a standby create completes
  during shutdown. BLE ON rediscovers nearby sources and admits them afresh.
  LoRa retains replay floors for up to 16 authenticated emitters per boot.

- In 0.1.31, settle Digital face status changes for 1.25 seconds so brief
  reception gaps do not repeatedly replace the source, PLL, or recent metrics.
  A PENDING admission reply delays the next request to that relay. Successful
  lease renewals retain their original schedule. USB reports standby syncs,
  received packets and progressing authenticated packets separately.

- In 0.1.30, briefly observe a second periodic BLE train when the active
  path degrades. In AUTO, sample the active grandmaster and a nearby
  publishing relay on the same authenticated root when visible. A candidate
  must show fresh advancing reports before the watch requests admission after
  sustained timing loss. Promotion reuses the verified radio sync with a
  fresh physical capture epoch. Elective rounds are capped at six seconds
  with five minutes between them.

- In 0.1.29, keep a previously usable RC7 parent through bounded packet or
  correction gaps and try its known periodic train first. A silent train
  gets the existing three-second receive window. Advancing authenticated
  reports can keep it eligible within the existing 15-second progress limit.
  Clock permission, replay and lease expiry keep their original deadlines.
- Show the received BLE source and the BLE, RC1 or RC2 RMS label independently
  of the clock's PLL state. Show the device alias when it fits and is known.

- In 0.1.28, keep the last trained BLE rate through a brief RC2 permission
  gap on the same admitted path. Wait up to 250 ms before steering toward
  LoRa, with immediate fallback on binding changes or radio faults.

- In 0.1.27, let the matching sync-loss event finish an RC2 teardown when
  the controller has already lost the transmitter. Keep the receive fence
  and the original two-second deadline while the controller owner drains.

- Recover RC2 timing after packet loss in 0.1.26. An authenticated correction
  carried by the current train can complete an earlier physically timestamped
  packet even when the correction carrier lacks an RF timestamp. The shared
  clock resumes a recently held RC2 path on a fresh physical observation and
  reports holdover entries and duration over USB.

- Use a three-second receive timeout for an authenticated RC7 train in BLE100 in
  0.1.25. The watch can keep listening after a short RF gap while the signed
  permission, replay and lease checks still govern clock delivery.

- Keep listening to the current RC2 train during a timestamp association gap in
  0.1.24 when its authenticated publications still advance on the same
  controller receive epoch. Corrected timing, replay, and lease gates still
  apply, and the original corrected-progress timeout still ends acquisition.

- Retain the authenticated RC2 receive train during bounded timing permission
  gaps in 0.1.23. Follow resumes when valid time returns on the same train.
  Physical reception, progress, replay and lease limits still apply.

- Add 0.1.22 functional RC2 delivery on the shared clock when the receiver
  has a current authenticated and physically corrected RC2 model. Relative
  quality or forecast refusals select `BLE_COARSE` with unknown precision.
  Time permission expiry still withdraws authority at the original deadline.

- Fix 0.1.21 receiver metrics under common-clock delivery: show fresh BLE RMS
  first, then LoRa RMS, with independent source labels and expiry. Preserve
  eligible BLE P99 hold-duration evidence, show large RMS values with scaled
  units, and retain separate GNSS comparison statistics. Export the last
  rendered receiver value/source/time for diagnostics. Timing control, source
  authority, fixed corrections and CPU policy are unchanged.

- Add 0.1.20 `TWATCH_GNSS_FREE_SNAPSHOT_V1`: independent frozen BLE and LoRa
  models and the persistent common clock at one causal local tick, with full
  UTC, lineage, original expiry, physical observation IDs, applied corrections
  and retained pre-update innovations. Keep this separate from captured PPS.
  Add an explicit reviewed study-only fixed-prior option; unmatched paths
  retain unknown calibration. The priority controller and CPU policy are unchanged.

- Fix 0.1.19 GM/root roaming: source-specific calibration applicability no longer
  vetoes authenticated clock availability. Apply extra path corrections only to
  matching sources and mark unmatched paths uncalibrated. Return to receiver-
  qualified BLE after 100 ms of advancing physical observations, with the same
  clock and bounded slewing. Export live clock/source readiness without GNSS PPS.

- Correct 0.1.18 BLE return qualification after short mapping refusals. Withdraw
  authority during the refusal while retaining qualification only within the
  existing 500 ms physical-progress bound. Real absence, source/domain changes
  and original permission expiry still require their original guards.

- Prepare 0.1.17 to correct the common-clock LoRa tracking regression: use the
  frozen predictor's instantaneous frequency, allow bounded frequency learning
  from fresh physical pairs after BLE handover, and follow model phase through
  a 5 µs/s coarse slew. Restore cancelled steering after brief mapping refusals
  without counting repeated projections as new training or renewing expiry.
  Add rate-transition accuracy and polling-invariance regressions; hardware
  acceptance requires an early tracking gate before the longer test.
- Bind the generated shared-clock calibration/activation header into the native
  runtime build identity. Support separately reviewed local shared-clock
  activation in 0.1.16; the public build remains disabled by default. Distinguish finite
  engineering handover checks from the longer precision campaign.
- Record the selected 20-minute parallel baseline, fresh 120-second correction
  check and seven-minute common-clock functional observations, with full
  denominators and coarse/holdover drift limits. Keep exact-device profiles,
  raw captures and enrolled images local.
- Prepare 0.1.15 to reject an unmapped PPS without treating its absent scope as
  a new source. Resume only on a fresh eligible pulse from the same authenticated
  context; source/reference/capture/sequence changes still restart settling.
  Support signed LoRa event corrections strictly inside half a second, with
  positive/negative millisecond projection and profile-boundary checks. Keep
  delivery disabled until separate offset validation.
- Export both full radio UTC projections at each PPS so common-clock review can
  detect integer-second disagreement as well as signed modulo-PPS phase.
- Fix 0.1.14 counter-bridge brackets at each owner's actual hardware CURRENT
  latch, excluding software extension and receiver bookkeeping. Preserve the
  20 µs refusal limit, causal anchors and original model expiry; export both
  bracket widths and bridge incarnation for PPS diagnostics. A refused observer
  bracket does not invalidate a healthy fine capture owner.
- Retain bounded coherent RMC history in 0.1.13 so UART delivery just after PPS
  does not discard the preceding fresh GNSS reference. Preserve current fix,
  freshness and reference-loss gates. Add owner and reference-order regressions.

- Reduce main-task stack pressure in 0.1.12: keep main presentation inputs,
  radio candidates, time-zone scratch and parallel receiver snapshots in bounded
  PSRAM allocations. Preserve the internal main stack and radio memory budget;
  include the complete publication/selector call chain in native stack checks.
- Preserve capture capability metadata in the indoor test tool. Count compact
  command acknowledgements separately from clock observations, and keep known
  GNSS reference reacquisitions separate in PPS analysis.


- Implement 0.1.11 parallel physical-PPS comparisons for BLE and strict LoRa,
  with causal counter brackets, independent contexts, ten-second settling and a
  bounded CRC diagnostic ring. Add an offline raw-response decoder.
- Implement one delivered-clock controller with BLE fine updates, qualified
  return dwell, slower LoRa fallback and retained-rate HOLD. Keep delivery
  disabled by default; activation requires separate validated corrections and
  an exact-device/path profile. Preserve raw receiver fits and USB maintenance.
  Host/native verification is separate from installed acceptance.


- Add offline preparation and analysis for a 90-minute BLE/LoRa PPS campaign:
  separate corrections, held-out validation, shared-clock handovers and learned
  holdover. Check original model availability/expiry, context separation,
  correlated LoRa pair counts and clock continuity. Explicit capability and calibration
  gates distinguish the installed selected-BLE-only image from the candidate.

- Add one offline check command covering all watch regressions and capture
  parsers, with per-check logs and an aggregate receipt. Native builds and
  hardware qualification remain separate.

- Prepare 0.1.10 for separately measured empirical fine-input phase profiles.
  Keep exact-device inputs and baseline evidence local; validate a corrected
  image against a separate post-flash PPS cohort. This is a provisional
  aggregate-path adjustment, without a running GNSS feedback loop or UTC bound.

- Prepare 0.1.9 to retain scored PPS samples across brief permission gaps on
  the same selected BLE path. Hide paused results and require a new eligible
  physical PPS to resume; preserve source/context, GNSS reference and capture
  discontinuity resets. Add the observed settling-reset regression with real
  controller/witness tests and expired-permission negative cases. Fixed phase
  calibration still requires a measured, settled baseline and residual check.

- Prepare 0.1.8 with a bounded `v12 control` status path and compact mutation
  acknowledgments/refusals. Preserve exact identity/nonce/ticket/CRC binding,
  original drain/ACK deadlines and direct BLE/LoRa/fine/display/GNSS retirement
  proofs. Detailed Shadow statistics use their own response, preventing the
  expanded 0.1.7 normal status from consuming maintenance capacity.
- Fix the GNSS power-acknowledgment race and prevent rearm after retained
  cleanup/start/health failures. Preserve first cleanup evidence and expose
  receive-only UART/NMEA activity for indoor checks. Add actual-controller,
  maximum-width production formatter, fragmented parser/handshake, overflow,
  backpressure, reconnect and physical-proof regressions. Hardware qualification
  remains separate from offline acceptance.

- Prepare 0.1.7 Shadow as a fourth face with original Casio/Garmin inspired
  graphite/lime styling, satellite sky/reception displays, physical PPS flash
  and animated search/fix/PPS/settling/measurement stages. Gate GNSS BLDO1 to
  the awake visible face and require UART/capture/rail retirement for maintenance.
- Add a read-only PPS witness on the existing fine owner's unused CH1, separate
  from radio association and training. After ten phase-blind settling seconds,
  show signed MEAN, P99 ABS and RMS; reset across source/reference/gap changes.
  Gate statistics to fresh selected BLE/RC1/RC2, withhold invalid sky geometry,
  preserve missing/skipped samples and mark approximate histogram tails.
  Native/host checks and synthetic previews are offline; no installation,
  independent timing accuracy or power savings are established.

- Prepare 0.1.6 power field candidate: CPU DFS 80–240 MHz with explicit BLE
  startup/retirement and panel holds; continuous timing counters and existing
  BLE capture requirements remain intact.
- Block empty console output on notification and suppress USB polling/formatting
  on battery. Cable transitions count discarded output and invalidate partial
  commands while preserving fault records and original deadlines.
- Use panel Sleep In/Out and display-enable sequencing while retaining touch
  power and polling. Transfer fresh pixels before Display On. Add actual-code
  host regressions and a power field-test checklist; energy savings remain
  unmeasured. LoRa and IMU behavior are unchanged.

- Move Battery chart scratch and large UI working state into explicit PSRAM
  allocations. Reuse the single-owner summary, bound column counters and expose
  UI stack headroom. Retain the failed first runtime's freeze/StoreProhibited
  evidence; a source memory fix alone does not establish installed acceptance.

- Add the Battery app with aligned battery-percentage and display-on charts,
  a selected-period display-on total and compact uptime. Default to one hour;
  allow 6/12/24-hour scales. Sample the gauge every 30 seconds even during
  display sleep and retain minute buckets in bounded PSRAM for a rolling
  24-hour boot session. Preserve unknown intervals and reset history at reboot.
- Handle the upper-left AXP2101 short-press key as display sleep/wake, including
  explicit sleep on USB power. Consume wake gestures, suppress immediate wrist
  re-wake and preserve PMU recovery behavior. Add host retention, panel-duty,
  navigation and PMU acknowledgment regressions plus native-renderer fixtures.
  Host rendering and offline compilation do not establish installed acceptance.

- Enable configuration-retaining SX1262 sleep between authenticated transmit
  windows. Wake two seconds before predicted SYNC or META and sleep immediately
  after complete authenticated data, unless another window remains outstanding.
  Wait through the eight-second SYNC/FOLLOW deadline when data is missing, then
  stay in continuous RX until reacquisition. Require four consecutive pairs and
  two periodic META observations. A missed pair/META, context change, worker gap
  or invalid counter map discards the forecast and restores continuous RX until
  full reacquisition. Preserve clock/capture epochs, replay floors and models.
- Add RAM-only actual sleep/wake residency and failure diagnostics, bounded
  NSS/BUSY wake, boosted-gain verification and OFF/IRQ race regressions. Sleeping
  radio service polls at 50 ms while the timing counter continues. Hardware wake
  reliability, live packet coverage and supply-current savings remain unqualified.

- Refresh the public target guide with all four face previews, everyday controls,
  build/update steps and explicit build-time location and tide-station setup.
  Keep experimental radio, wrist-wake and accuracy limits visible.

- Prevent repaired BLE permission expiries from repeatedly resetting source
  return qualification or forcing LoRa while authenticated pairs continue.
  Pause qualification through bounded sub-500 ms gaps, retain a cumulative gap
  budget, and expose switch/reset reasons with raw receiver counters on USB.
  Offline regression coverage does not establish field acceptance.

- Reserve the BLE host stack before SDK allocation, retire the temporary power
  worker, and use fresh admission IDs across same-boot radio restarts. Separate
  retained operating failures from cleanup safety; allow one bounded cleanup
  after eligible startup failures and radio-only recovery after 90 seconds.
  Require physical retirement proofs for maintenance, retain immutable first
  faults in dedicated flash slots, and deduplicate repeated recovery refusals.

- Bound malformed Bosch IMU FIFO parsing: reject unknown zero-size records,
  propagate wake-FIFO errors, and prevent large-buffer copy-index wrap. Parser
  errors disable gesture service while the UI and timing continue. Add UI phase,
  age and loop-progress diagnostics independent of the last rendered snapshot.

- Implement watch-owned BLE host/controller shutdown and restart, fencing host
  events and timestamp readers while preserving the continuous held clock and
  oscillator estimate. Rebuild the controller mapping and require fresh admission
  after restart; expose actual controller state and bounded lifecycle failures.
- Replace the fixed LoRa transmitter pin with authenticated field-emitter discovery,
  retaining four non-evicting replay floors across radio OFF/ON and requiring
  fresh metadata/pairs after emitter changes. Physical reception on the updated
  image remains a separate check.

## 0.1.5 — development, 2026-11-16

- Apply the N30 LoRa owner safeguards to the watch: repeated OFF requests retain
  the original 200 ms drain, mode intent survives worker delay, and a quick
  OFF/ON retires the previous capture/model before starting a fresh generation.
  Reject old callback cookies and immediately fence revoked timing snapshots.
  Use full-width worker timestamps across the diagnostic heartbeat wrap.
- Keep watch operating-fault recovery separate from sticky cleanup failures.
  Run the shared owner race cases and watch recovery cases under ASan/UBSan;
  native builds remain offline preparation, with hardware validation pending.

## 0.1.4 — development, 2026-11-15

- Add Solar as the third persistent watch face, with a fixed Central 24-hour
  dial, location-derived sunrise/set and twilight chords, lunar phase and four
  chamfer-aligned circular subdials for RMS, sampled P99 hold, source strength
  and approximate predicted tide progress. The clock moves smoothly opposite
  the current civil-hour sun while seasonal horizons change behind the fixed
  scale. Preserve unavailable/expired states and three-way directional swipes.
  Native previews and year-round geometry checks are offline preparation, not
  installed hardware acceptance.

- Replace watch MCU fault/no-time resets with independent 90-second radio-only
  recovery requests, bounded owner retirement and an asynchronous NVS reason journal.
- Prevent retained BLE display estimates from blocking warm LoRa failover; use
  actual receive progress, repeated failure observations and stable BLE return.
- Preserve the last trained oscillator across BLE restarts and repeated parent
  acquisitions in the same boot counter. Initialize each new GR3/RC7 model only
  after its own authenticated physical pair, with fresh phase, fit and quality;
  keep prior time explicitly HOLD before that pair, including gaps over30s.
  Do not transfer source permission, lock or sampled P99 across the context.

- Add a compact offline Santa Rosa Beach Gulf calendar backend: approximate
  sunrise/set and civil twilight, Central DST conversion, and NOAA Destin/East
  Pass high/low predictions with explicit 2026–2027 coverage. Expose a smooth
  daylight brightness value for future consumers; manual brightness is unchanged.

- Refine Digital with local zone abbreviation, independent LoRa reception bars
  and integer P99 durations. Default to 30s sleep with 15/30/60/90s choices;
  keep the panel awake on valid USB power and transfer fresh content before reveal.

- Keep the BLE recovery timer armed after a previously working source disappears,
  even when its ten-second discovery evidence expires before the fifteen-second
  stall threshold. Use the existing bounded rebind and fresh authentication;
  rate-limit repeated silent recovery to once per minute. Field verification pending.

- Add an explicit watch-only relative fine receiver profile: RX17 hardware
  falling capture feeds the shared G1 servo in one continuous counter domain,
  with 50 ns delivered coordinates and a watch-derived phase convention.
  Preserve independent LoRa capture, unsupported/ambiguous input refusal,
  maintenance release and the default no-pad image. RF/UTC calibration remains
  unknown; field performance is separate from host regression results.
- Replace inactive strict-calibration holdover fields with sampled frozen-clock
  P99 trials. Preserve pending trials through short same-context interruptions,
  retain real error tails, and invalidate changed source/receiver contexts.
- Add servo phase/rate, fit and permission diagnostics, finite RX-only packet
  cohorts, a continuous-owner monitor and isolated BLE/LoRa recovery captures.

- Trial a settled-pose wrist detector in the measured left-wrist/buttons-elbow frame; retain Bosch tilt as a diagnostic witness. Preserve five-second glance and sustained arm-lower dismissal. Add pose readiness/rejection diagnostics and one bounded retry for a short interrupt-status read failure, never FIFO replay. Worn-watch validation remains pending.
- Add independent BLE/LoRa controls in Settings with owner-state feedback. Radio choices last for the current boot; both default ON after reboot. Add a finite hardware cycle harness that checks retirement and restart of each receiver. Wrist recognition remains experimental and unreliable in operator testing.

- Keep authenticated coarse BLE/relay time usable while precision fits train;
  retain coarse LoRa time after numerical fit failures without waiting for META.
- Run both streams independently with a 500 ms presentation grace and stable
  quality-aware return to BLE; retain display-only time until reboot.
- Slew wall-clock corrections and all mechanical indications; hold brief
  glitches and move unknown RMS gradually toward maximum without a red bar.
- Add Bosch BHI260AP on-sensor glance wake with a separate 5-second glance;
  sleep-only one-shot arming after wrist-tilt testing missed raises;
  normal touch/button sessions retain the saved 90/120/180-second timeout.
- Restore and transfer changed Instrument tiles, with pixel-equivalence checks
  against full rendering; accept the fixed five-row source diagnostic frame.
- Add actual-codec loss/recovery regressions and a bounded exact-device mobile
  capture harness. Physical gesture reliability, mobile RF accuracy, panel
  smoothness and battery endurance require hardware observations.

## 0.1.3 — development, 2026-11-15

- Replace Instrument reception indicators with a calendar-style source aperture,
  centered PLL phase well and matching LoRa receiver-active jewel.
- Align mirrored apertures, captions and phase geometry; remove the red source
  selector triangle.
- Remove the red MIN annotation from the hold dial; lower-bound-only evidence
  parks unavailable instead of implying an exact sampled hold duration.

## 0.1.2 — development, 2026-11-14

- Refine Instrument with directional bevels, recessed concentric subdials,
  centered scale lettering and luminous pilot-style hands.
- Combine the source selector, PLL phase disc and LoRa receiver-active jewel;
  distinguish RC9 from BLE-derived sources.
- Change Instrument RMS to a linear 0 ns–10 µs dial with an over-range flag.
- Add release-resolved horizontal face swipes with persisted selection;
  preserve tap controls and consume the complete first wake gesture.

## 0.1.1 — development, 2026-11-14

- Refine Digital with corner-safe insets, chamfered instrument framing and MODE.
- Add olive Instrument with analog time, RMS and P99 hold dials, reception
  shutters, moon-like PLL and battery reserve. Persist either selected face.
- Default/minimum display sleep is 90 seconds; migrate older short settings.
- Keep presentation time through missing snapshots with a separate bounded local
  clock. Withdraw precision indicators during this display-only extrapolation;
  source authentication, timing leases and receiver behavior are unchanged.
- Host behavior and native render checks cover unknown states, limits, face
  selection, timeout and presentation-only continuity. Hardware precision and
  endurance remain unqualified.

## 0.1.0 — development, 2026-11-14

- Establish a separate Ultra V1 SX1262 target using the W12/N30 timing backend.
- Add a native 410 × 502 digital face, launcher, face selector and persisted
  brightness/display-timeout settings.
- Separate display QSPI from passive LoRa SPI, use native USB diagnostics and
  keep GNSS off. Preserve runtime BLE discovery and authentication fences.
- Add factory/session/ticket-bound USB ROM entry after the original bounded
  maintenance drain and complete USB acknowledgment.
- Installation, physical power behavior and timing qualification remain separate
  commissioning gates; no inherited precision or battery-runtime claim.

- First-device commissioning: app-only installation and full application readback,
  protected-prefix/tail preservation, native display rendering, authenticated BLE
  reception and active SX1262 RX observed. Software USB ROM entry and return
  passed. Physical touch/aesthetic review, fallback timing, precision and battery
  endurance remain unqualified. Initial display command validation failure and
  USB reset-path failure were retained and corrected.

### Lower-left button shutdown

- Debounced double-click requests guarded AXP2101 power-off; single-click wake/launcher remains available after a 450 ms recognition window.
- Startup-held BOOT, long holds and failed maintenance drains cannot trigger software shutdown. No MCU reset fallback. Host gesture/drain checks pass; physical power-off is pending.

### Solar internal-memory correction

- Compute twilight-band heights one column at a time, removing a 6,560-byte internal-DRAM table from display startup. All 55 native previews are byte-identical.
- The preceding image passed flash readback but failed display initialization on two starts; those failures remain in local evidence.

### Button sampling independent of rendering

- Move lower-left button sampling to a 5 ms ESP timer callback; rendering and IMU I2C no longer hide short clicks. The callback never performs shutdown or bus work.
- Add RAM-only gesture, sample-gap and shutdown-stage diagnostics to USB status. Preserve the original guarded drain and PMU shutdown operation.
- Regression reproduces missed 70 ms presses at 200 ms UI sampling and detects one double-click at the new cadence.

### Solar swipe responsiveness

- Capture touch independently of rendering, retaining completed swipes while the frame is busy. Both directions away from Solar, stale-screen rejection, bus errors and wake consumption have host regression coverage.
- Both display and touch owners must stop before PMU power-off. Physical swipe responsiveness and timing are checked separately after installation.

### First-contact display wake

- Wake on initial touch contact and notify the waiting UI immediately. Consume that entire gesture and retain fresh-frame-before-reveal behavior.
- Add detection-to-reveal, render and flush wake diagnostics without periodic flash writes.
