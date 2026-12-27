# Manuscript history

## 2026-12-27 — LoRa timing profiles, Draft 3 for public review

- Update the [source](ptob-lora-profiles.tex) and [PDF](ptob-lora-profiles.pdf) labels for public review. The [publication record](editions/lora-profiles-2026-12-24-draft-3-publication.json) links the public files to the reviewed edition at `5a334c40`.
- Retain the 24 December evidence cutoff, three schedules, bench limitations and proposed work. No additional measurements or firmware qualification are included.

## 2026-12-24 — Choosing a LoRa Timing Profile for PToB

- Draft 3 at `5a334c40` adds automatic profile discovery and the T096 and HT1 packet prediction checks after a manual MR to SR switch. The [edition record](editions/lora-profiles-2026-12-24-draft-3.json) identifies the author-review source and PDF. The checks did not measure pulse accuracy.
- Draft 2 remains at Git revision `c0d3f4d6`. Its [approval](editions/lora-profiles-2026-12-24-publication.json) applies only to the [Draft 2 files](editions/lora-profiles-2026-12-24.json).
- Draft 2 compares airtime and correction age for LR, MR and SR. The seven-page revision includes a modeled loss example, a proposed LoRa backbone with BLE extensions and planned LR2021 ranging. It adds no field measurements or firmware qualifications.

## 2026-12-22 — Approval for future publication

- Record approval of [Standard BLE Wire Proposal, Draft 2](editions/standard-ble-1-draft-2-publication.json) at `3d48964d` and [Boundary Clocks over BLE, Draft 1](editions/boundary-clocks-2026-12-22-publication.json) at `99370e34`.
- Preserve the reviewed source, PDF and edition bytes, including the draft labels. Both papers remain drafts. Publication and website deployment are deferred.

## 2026-12-22 — Boundary clocks over BLE, author review draft 1

- Add the [six-page study](ptob-boundary-clocks.pdf), [LaTeX](ptob-boundary-clocks.tex), [edition record](editions/boundary-clocks-2026-12-22.json) and [table verifier](../tools/verify_boundary_clocks.py). Preserve the October study, its evidence and the wire proposal.
- Recount phase bands and local update age in the October pulse rows. Retain reference-invalid, expired and unobserved opportunities. Compare polling and expiry counters across six December attempts and examine five separate eligibility windows.
- The PToB 1.0 profile supplies design context. The retrospective analysis adds no measurements, current hardware acceptance or independent output calibration.

## 2026-12-22 — PToB 1.0 Standard BLE wire proposal, author review draft 2

- Align the [proposal](ptob-1-standard-ble-proposal.pdf), [depth note](../protocol/rc7-depth/README.md) and [T096 diagnostics](../docs/t096/diagnostics.md#rc7-local-fit-lifetime) with the implementation. The local fit expires at 750 ms for RC2 through RC4 and 500 ms below RC2. Admission, signed source expiry and cumulative age still limit service independently.
- The [Draft 2 record](editions/standard-ble-1-draft-2.json) binds the revised source and PDF. Draft 1 remains at `c8db2b28`. The correction changes no firmware and adds no hardware evidence.

## 2026-12-22 — PToB 1.0 Standard BLE wire proposal, author review draft 1

- Add the [ten-page proposal](ptob-1-standard-ble-proposal.pdf), [source](ptob-1-standard-ble-proposal.tex) and [edition record](editions/standard-ble-1-draft-1.json). Preserve the 6 November V14 public review edition.
- Describe the T096 cold-start channel survey. Specify the 16 Hz bearer, depth-dependent admission and phase reuse, and separate direct and relay renewal. Flag the RC2 local fit lifetime discrepancy between the depth note and the reference implementation.
- Define role-specific admission, steady-service and recovery checks. No new experimental population, hardware acceptance or output calibration accompanies the draft.


## 2026-12-15 — Public review of the BLE correction-age study

- Add the [reviewed draft](ble-correction-age/when-is-a-ble-timing-correction-too-late.pdf) and [publication record](ble-correction-age/publication.json). The PDF and LaTeX retain their reviewed bytes. The prior edition is at cdf86a69.
- Include delivery counts, a five-age controlled replay and a worked quartz timing budget. The replay adds no new hardware measurements.

## 2026-12-15 — BLE correction age and PPS endpoints

- Revise the [author-review draft](ble-correction-age/when-is-a-ble-timing-correction-too-late.pdf) with five
  fully monitored windows, paired local PPS replay, selected measurements,
  [edition manifest](ble-correction-age/edition.json) and a separate
  [follow-up design](ble-correction-age/pilot/follow-up.md). The first
  edition remains in Git at 442d1257. This edition preceded public review.

## 2026-12-14 — BLE correction age and quartz holdover

- Prepare the first [author-review draft](ble-correction-age/when-is-a-ble-timing-correction-too-late.pdf) with
  matched clock projections, selected counters, [edition hashes](ble-correction-age/edition.json)
  and a prospective apply-or-skip pilot. No independent phase result or public
  release is claimed.

## 2026-11-06 — V14 BLE service and profile public review

- Publish the approved release candidate at the existing manuscript paths.
  Update the cover and reviewer instructions. Preserve the October proposal and
  the November author review copy in Git with their edition manifests.

## 2026-11-04 — sparse LoRa timing paper approved for public review

- Record author approval for public draft review and feature *Sparse One-Way
  LoRa Clock Transfer: Bandwidth Experiments, Authenticated Two-Step Timing,
  and a Fixed-500-kHz Validation* in the root research section and paper catalogue.
- Give the canonical PDF and LaTeX matching descriptive filenames. Preserve
  the reviewed manuscript bytes, seven-page layout and selected evidence;
  retain the previous PDF review link as a byte-identical copy.
- Preserve the original preparation manifest and approval checkpoint in Git.
  A separate publication receipt records the subsequent approval and named
  edition; historical author-review labels remain in the reviewed manuscript.
- Commit this research packaging locally. The user explicitly deferred pushing
  until the firmware fixes can be delivered together. No push, website
  deployment, new measurement, firmware edit or final-paper promotion occurs.

## 2026-11-04 — sparse LoRa timing retrospective for author review

- Add the seven-page *Sparse One-Way LoRa Clock Transfer: Bandwidth
  Experiments, Authenticated Two-Step Timing, and a Fixed-500-kHz Validation*
  with matching LaTeX/PDF, original vector figure, edition manifest and
  primary-source ledger. Publication and submission remain unapproved.
- Describe the hopped narrow/high-bandwidth screen, common-channel
  intermediate sweep and selected 922.4 MHz / 500 kHz / SF11 / CR4/8 design.
  Preserve their PHY differences, small nonmonotonic populations and raw
  endpoint bias rather than assert a universal bandwidth optimum.
- Retain the complete 900-opportunity T096 .288 future window, 269.140 ns
  RMS delivered-model phase and six populated interval-age bins after a
  frozen four-pair prior. Keep independent GNSS-input witnessing distinct
  from electrical-output or portable UTC qualification. Preserve the
  incomplete .287 denominator and heterogeneous availability limits.
- Select sanitized field-level datasets and license them CC BY 4.0 with
  Jonathan Yantis credit. Public offline analysis reproduces statistics,
  calibration median and airtime; it does not reconstruct private acquisition
  or establish calibration uncertainty. No raw lab logs, credentials,
  enrollment, images, physical identities or private history are imported.
- Prepare this retrospective solely from existing records. No new captures,
  firmware changes, hardware operations, push, publication or draft promotion
  accompany the paper.

## 2026-11-03 — Starlink hybrid draft authorized for GitHub publication

- Publish the approved seven-page Starlink hybrid paper, its unchanged reviewed
  LaTeX/PDF, selected evidence and offline reproduction helpers on GitHub main.
- Import only this research package from the reviewed local checkpoint, with
  research links and paper-specific verification; exclude all unpublished
  firmware, client, target and unrelated changes and their commit ancestry.
- Preserve the prepared edition manifest and record companion-document changes
  in the publication receipt. Keep the earlier unapproved beacon feasibility
  manuscript local; it is not a dependency of public reproduction.
- No new measurements, manuscript edits, final-paper promotion, hardware
  qualification or website deployment accompany this publication.

## 2026-11-03 - Starlink hybrid timing public-review packaging

- Record author approval for public draft review and feature the paper in the
  root research section and research catalogue under its reviewed title.
- Give the package the canonical `starlink-wifi-hybrid-timing` name, including
  the descriptive PDF and LaTeX filenames. Update reproduction paths and the
  verifier; retain the previous PDF review link as a byte-identical copy.
- Preserve the reviewed source/PDF, seven-page layout, selected data, historical
  evidence identities and measured results. A separate approval receipt records
  promotion from author review to public draft review; the manuscript's original
  review labels remain. No new hardware results or final-paper promotion.

## 2026-11-03 — two-run Starlink paired-clock author-review revision

- Revise the canonical Starlink paper around two fresh R1–R2 locked-validation
  windows, carrying all 13 continuous methods unchanged. Each retains all
  1800 physical/local/AP PPS and all 900 verified future predictions per method,
  including complete prior phase-base and target-input histories. No data gaps,
  numerical mismatches, new faults or bridge resets are found in either window.
- Lead with own-prior-phase-corrected RMS against the AP-free all-NTP WLS900
  control: nominated robust AP 19.226/8.240 microseconds versus 37.180/35.662.
  The first gain reduces bias while slightly worsening centered scatter; the
  second reduces both. Preserve ordinary-AP and servo regressions, raw phase
  above 200 microseconds and the shared-Huber local control's AP-derived weights.
- Retain all five paired windows and 72,000 selected method/opportunity records
  for public standard-library error/statistics recomputation. Separate that
  reproduction from private acquisition, physical-map, model-publication and
  base-witness replay; do not import raw logs or private identities.
- Preserve the original three-window plan and its later author-directed stop
  after R2, declared before R2 future scoring. R3 is not acquired under that
  amendment and is not reported as a failed/missing trial. Parameters remain
  locked; no data-quality acceptance requires microsecond performance.
- Separate transactional bridge publication, fresh queued-edge association,
  integer continuity arithmetic and bounded read retries from estimator changes.
  Preserve reset barriers, native unknowns and actual inter-window logging gaps
  with recorded reprime; historical failures are not retrospectively repaired.
- Retain the SL026 failed 98.1% availability gate and its measured 98.0% common
  coverage. Record separate author acceptance to proceed, without relabeling it
  as a pass or claiming qualification of a different image/boot.
- Keep SL025 P1–P3 and the SL024 frozen study as distinct historical evidence,
  including incomplete input/base histories and poor timing tails. Preserve
  GNSS-only fixed phase calibration, unpartitioned source/path/client jitter,
  hypothesis-only physical attribution and unknown UTC/output uncertainty.
  Zero canonical gate rejects do not demonstrate field spike rejection.
  Record the fresh logging workload steps as causal-attribution confounds;
  holdover beyond the 60-second lease and post-hoc detrended precision remain
  separate from continuous-service accuracy. Publication is not approved.

## 2026-11-02 — Pi gateway draft authorized for GitHub main publication

- Record the subsequent push authorization and publish the unchanged seven-page
  paper with its complete final measurement population and Pi target.
- Keep unrelated unpublished LoRa history outside the publication ancestry and
  preserve the prepared source/PDF, draft status and unqualified output bounds.

## 2026-11-02 — Pi / M-HAT gateway draft approved for public review

- Preserve the reviewed seven-page source/PDF and its prepared edition while
  recording approval in a separate publication receipt. GitHub delivery remains
  held locally for operator review.
- Publish-ready selected results retain all 600 final-window pulses, 600 quality
  snapshots, 599 new-to-new periods and 597 chrony reference updates. GPIO phase
  RMS is 872 ns, absolute P99 4.809 µs and maximum 7.017 µs; continuity does not
  qualify sub-microsecond output or independently measured UTC.
- Keep troubleshooting private. Linux USB/SOF input from a T096 RC and reverse
  external-PTP-to-PToB operation remain proposed; neither is a measured result.

## 2026-11-01 — Zephyr timing paper approved for public review

- Add the seven-page *Trustworthy Hardware Timestamps in Zephyr: Event
  Association, Clock Continuity, and Service Availability*, with canonical
  LaTeX, unchanged reviewed PDF, source identities and primary-source ledger.
- Record subsequent author approval separately from the preserved preparation
  receipt and manuscript labels. Link the draft from the research catalogue
  and repository research section; keep original paper/figure CC BY 4.0 credit
  to Jonathan Yantis and ordinary metadata/verifier MIT.
- Check publication identities, citation resolution, all 25 inspected public
  source identities and the historical V14 archive replay. Preserve 602 nominal
  opportunities, invalid/expired references and missing witnesses. No native
  source-ordering rerun, new hardware experiment or firmware qualification is
  claimed. Comparative hardware work remains proposed; website work is separate.

## 2026-10-30 — main viability preprint approved for public review

- Publish the approved [17-page viability preprint](ptob-viability-preprint.pdf)
  and matching LaTeX on GitHub for public review, with a separate
  [approval receipt](editions/viability-2026-10-30-publication.json). Preserve
  the reviewed source/PDF, preparation manifest and final audit byte for byte.
- Update current repository research links to the canonical latest PDF and
  source. Keep prior editions and dated evidence identities in Git.
- Publish the paper and documentation only. This remains a research draft;
  no arXiv submission, website deployment or hardware qualification occurs.

## 2026-10-30 — expanded viability synthesis for author review

- Revise the main paper from 15 to 17 pages at the original 11-point type size
  and margins; preserve the 16 October source/PDF through exact Git identities.
- Add the separate ESP32-S3 fine-capture and W12/T096 PPS/TX populations, the
  shared-bus USB RC/DC comparison, awake sampling pilot and W12 frozen-clock
  holdover. Retain tails, rejected/withheld observations, failed gates, longer
  hold failures and later shorter rolling windows.
- Refresh GM7/RC7 succession, trust, dynamic paths and timezone separation;
  distinguish implementation from current hardware qualification. Extend the
  PTP, robotics, media and positioning discussion using the later studies.
- Clarify the composition-level contribution against prior BLE and secure-time
  work. Keep random-error hop models hypothetical and remove misleading large
  arithmetic hop ceilings. Replace obsolete private-path references with pinned
  public sources, selected data and verifiers.
- Incorporate two independent research reviews: foreground the service contract,
  distinguish delayed reconstruction from prospective clock scoring, preserve
  historical quantile conventions and define the holdover fail/unknown rule.
- Bind source, PDF, compiler and evidence inputs in a new edition manifest;
  preserve immutable import receipts and verify superseded imported bytes from
  recorded Git history. Check all 29 references, 47 PDF destinations, 42 external
  links and 22 pinned public source-byte matches; record publisher access limits
  and their metadata cross-checks. Replay the eight supporting offline verifiers,
  inspect all pages and rebuild the source-only review package independently.
  No hardware, push, publication or arXiv submission is performed.

## 2026-10-30 — holdover paper filenames for GitHub preparation

- Give the approved holdover LaTeX/PDF a descriptive shared filename,
  `ptob-empirical-sub-microsecond-holdover`, without changing either file.
- Update live links, build commands and current packaging identities; keep
  original edition paths/hashes as historical provenance and retain draft status.

## 2026-10-30 — holdover research approved and packaged

- Record author approval without changing the reviewed LaTeX/PDF or results.
- Keep compact paper sources and figure inputs beside a standalone verifier;
  move selected observations, protocol and source snapshots to a checksummed
  evidence archive. Regenerate large derived tables locally.
- Preserve original seals and prior editions in Git. Prepare for GitHub without
  pushing, submitting, claiming peer review or upgrading firmware qualification.

## 2026-10-30 — empirical W12 holdover duration for author review

- Prepare a new MCXO-inspired study around the longest experimentally supported
  sampled sub-1 µs P99 hold duration. Twelve seconds is historical context,
  rather than the objective or a stopping rule.
- Use frozen offset clocks, run-prefix maxima and per-age populations; preserve
  fresh C-1/C-2 capture windows, longer-age failures, expiry unknowns and changes
  over time. Keep historical selected-output quantiles separate from duration.
- Report a fully replayed 64-second device-grid frontier and a separate mature
  fixed-cohort 75-second frontier, with failure at 76 seconds. Retain the later
  24-second capture-end results rather than substituting the best window.
- Package selected numeric records, exact source pins, public replay and a final
  implementation schematic with matching source/PDF and edition identities.
  Temperature remains shadow-only; independent output/UTC and GM transition
  qualification remain open. This is an author-review draft, with no submission
  or publication promotion.

## 2026-10-30 — current V14 SIG proposal for author review

- Refresh the proposal around GM7 broadcast election, ACTIVE/HOT/COLD behavior,
  conditional 2.5 s / 3 s succession, immutable YIELD/WITHDRAW and inherited
  mesh birth; replace coordinator/connected-GM and fixed-route descriptions.
- Describe RC7 dynamic paths and current G7V4/JOIN5/coarse8 wire bindings,
  including exact mixed-endian TZ fields and authentication domains. Add
  concise dynamic TZ/DST, ordering, three-period leases and UTC separation.
- Keep the proposal current-design-only. Move revision context to this history
  and the new edition manifest; omit the historical byte-table/hex/evidence
  annexes and refer readers to public contracts/codecs for detailed bindings.
- Preserve the 12 October preprint, frozen contracts, original import receipt
  and all evidence hashes. Historical verification resolves only the replaced
  proposal pair through its exact hash-checked Git revision; the new checker
  verifies the current pair and independently checks four public TZ HMAC vectors.
- Build and visually inspect the matching PDF, with exact source pins and
  compiler identity in the edition manifest. This is an author-review proposal;
  physical failover/relay availability and UTC/output qualification remain open.
  No firmware, hardware, publication, submission, commit or push is part of this edit.

## 2026-10-26 — latest multipath and indoor PNT drafts approved for public review

- Publish Jonathan Yantis's nine-page *Reducing Timing Tails and Multipath
  Sensitivity in an Operating BLE Precision Mesh* and the separate *A Shared
  Time Base for Indoor PNT*, with source, PDF, analysis/verification and licenses.
- Preserve reviewed manuscript/PDF bytes and original pending-approval receipts.
  Separate publication records bind the current approval and ancillary README
  and verifier changes. Preserve the previously approved PToB-IPS edition.
- Export only the multipath receipt's 18 explicitly selected historical source
  files with unchanged bytes and recorded provenance, so reproduction needs no
  unpublished branch. These are frozen research references, not current builds.
- Retain failures, tails, missing/invalid records and population boundaries.
  All papers remain research drafts; no new hardware experiment, demonstrated
  multipath cause, localization qualification or stable promotion is claimed.

## 2026-10-26 — PToB-IPS public draft review approved

- Jonathan Yantis approved the 15-page theoretical IPS paper for integration
  into main and GitHub public review. Preserve the reviewed LaTeX, PDF and
  analytical JSON bytes, with matching preparation and publication receipts.
- Add the paper to the research catalogue and root research section. Publish
  the standalone analytical/evidence verifier and build instructions. Update
  only its identity adapter and publication README; the analysis is unchanged.
- Keep the original preparation receipt immutable. Record approval and the
  ancillary changes separately. The earlier sensor-fusion draft remains local;
  its preservation seals are provenance metadata rather than public dependencies.
- The paper proposes surveyed beacons, GNSS-like joint position/clock estimation,
  aligned periodic advertising timers and a 16/8/4 Hz receive calendar. Clock
  averaging, native capture resolution, bias floors and motion remain theoretical
  budgets. No IPS implementation, positioning qualification, new hardware
  measurement, firmware change, stable promotion or submission is asserted.
- Publish only the paper and research integration. T096 branch work, other local
  firmware commits, private working material and unrelated changes stay local.

## 2026-10-24 — low-level ESP32-S3 public draft approved

- Jonathan Yantis approved the seven-page instructional paper for public review,
  its addition to the timing research page, and discreet links from the ESP32
  schematic and hardware guide. Publish the matching source, PDF, manifest,
  selected aggregate supplement and verifier together.
- Keep the approved PDF and LaTeX bytes unchanged. Record publication approval
  separately from the immutable preparation receipt. The paper remains a draft;
  approval does not establish calibrated UTC or full timing qualification.
- The authorized source push includes W12 0.2.10 and T096 0.15.169, including the
  UTC-basis fix, regressions and documentation. Private enrollment, images and
  raw laboratory records remain excluded.
- Publish the later post-169 W12 baseline as a separate dated evidence collection:
  all 600 W12 and 600 downstream PPS records, 120 selected TX records and 600
  GNSS predictions. Preserve invalids and tails, with reproducible statistics;
  the approved paper's earlier populations and bytes remain unchanged.

## 2026-10-24 — low-level ESP32-S3 implementation draft

- Add a distinct seven-page instructional draft and matching LaTeX/PDF; preserve
  the reviewed 22 October empirical paper and its manifests unchanged.
- Explain driver-owned continuous MCPWM capture, counter extension, exact packet
  joins, narrow IRAM clock apertures, capture-frozen causal predictions, dense
  channel-aware fitting, bounded GNSS shadow curvature and four-projection
  programmed TX estimates. Keep source expiry and activation races explicit.
- Select sanitized aggregate observations with explicit CC BY 4.0 licensing;
  retain source populations, downstream missingness, all tails, unknown RF/UTC
  bounds and FAIL full certification. Public raw-row recomputation is unavailable
  for the new observations. Add an offline identity/accounting/equation verifier.
- Record the T096 whole-second source repair without claiming fresh hardware
  results. Current source pins and this paper await separate publication.
  No hardware action, source push, deployment or draft promotion accompanies
  this preparation.

## 2026-10-22 — ESP32-S3 follow-up repository publication

- Jonathan Yantis approved committing and pushing the measured-results follow-up,
  matching source/PDF, selected evidence and research-hub links to GitHub with
  the N30 firmware changes. Retain draft status, all reported failures and the
  distinction between internal causal RMS and downstream relative PPS error.
  This does not promote a stable edition or submit the paper to a venue.

## 2026-10-22 — ESP32-S3 empirical fine-capture follow-up draft

- Replace the working source/PDF with an eight-page research-draft follow-up;
  preserve the previous reviewed edition and manifest in Git and link its bytes
  from the new `s3-timing-2026-10-22-fine.json` receipt.
- Lead with measured output, complete-window coverage and all retained tails.
  Remove general synchronization theory and the formal numerical-clock model;
  retain the implemented method, reproducible accounting and concrete next steps.
- Quantify four eligible excursions above 1 us (39.302% of uncentered squared
  error) without removing them. Add public recomputation of that tail accounting.
- Report exact packet-associated empirical RX-fall capture, one continuous
  counter and a separate sparse causal comparison, with both target failure
  and unavailable cases retained. RF END/ADDRESS and physical accuracy remain
  unqualified; TX remains a programmed software estimate.
- Add the completed fixed 660-second observation: 657 eligible, three invalid,
  zero nominal missing, observed post-window fence; RMS 166.590 ns and maximum
  1591 ns. Keep the old incomplete window and prior best short legacy result
  distinct. Preserve all tails and the internal-quality/output distinction.
- Record 51016 ns as a new provisional offset selected after reusing the
  completed cohort for calibration; a separate fresh N31 first-48 transfer retained 48 eligible + 16 invalid,
  mean +115.167 ns, RMS 150.954 ns and maximum 362 ns. Same-total transfer
  retained positive bias and failed the sub-100 ns target; no retuning.
  Add sanitized rows, reproducible standard-library verification and proposed
  endpoint/TX/causal/tail-reduction gates. No stable promotion, submission,
  commit or push is authorized by this local preparation.

## 2026-10-22 — ESP32-S3 public draft review

- Jonathan Yantis approved publishing the reviewed ESP32-S3 timing study and
  its selected sanitized evidence alongside the robotics paper, so the cited
  source populations and offline checks are publicly obtainable.
- Publish the matching source/PDF, immutable receipts and verifier together.
  Preserve the original incomplete 660-second outcome and all evidence limits.
  This approval does not publish N30 firmware development, qualify hardware,
  submit either paper or promote a stable edition.

## 2026-10-22 — robotic gPTP/TSN public draft review

- Jonathan Yantis approved adding the robotic gPTP/TSN paper to the public
  research collection. Publish the reviewed PDF, matching LaTeX, immutable
  edition receipt and offline verifier together, with catalogue and root links.
- Retain research-draft status, historical evidence populations and all stated
  limits. This approval does not qualify interoperability, standards conformance
  or hardware, promote a stable edition, or authorize manuscript submission.

## 2026-10-22 — robotic gPTP/TSN edge-adaptation research draft

- Add a standalone paper and matching PDF in the Bluetooth timecode study's
  style, with a dated primary-source review, original architecture figure,
  proposed domain/source/event/quality contract and ROS 2 acquisition adapters.
- Distinguish wired-domain ingress, later isolated Ethernet egress and the
  unimplemented BLE media adaptation; derive motion, holdover and schedule
  examples and propose independent validation with complete failure accounting.
- Add an offline analytical verifier and source/PDF/build/review receipt.
  Preserve separate historical populations and prior editions. No firmware
  change, new hardware measurement, conformance claim, submission, push or
  public-review promotion accompanies this local preparation.

## 2026-10-22 — ESP32-S3 precision timing research draft

- Add an eight-page draft with matching LaTeX/PDF and a selected, sanitized
  evidence supplement for causal S3 timing, aggregate relay calibration and
  a prospective 660-second relative-PPS attempt. Retain its incomplete ending,
  invalid reference record, nominal missing opportunities and earlier failures.
- Compare with a separate historical Nordic population and distinguish
  production controller timestamps from the default-OFF 80 MHz observer.
  Packet endpoint, path-delay and independent output qualification remain open.
- Include an offline statistical verifier, exact edition/source/PDF identities
  and provenance. No submission, push or promotion of the research draft.

## 2026-10-22 — Bluetooth timecode public draft review

- Jonathan Yantis approved the 22 October Bluetooth timecode paper for public
  draft review alongside the repository's other research. Publish the reviewed
  PDF, matching LaTeX, immutable edition receipt and offline verifier unchanged.
- Link the paper from the root research section and record its public-review
  status in the paper catalogue. This approval does not promote a stable edition,
  submit the manuscript to a venue or qualify the proposed compatibility layers.

## 2026-10-22 — shared time base and Bluetooth timecode compatibility

- Added a standalone research draft and matching PDF proposing a time/quality/event
  contract, exact rational media coordinates and ecosystem-specific presentation
  adapters, with an original vector architecture figure.
- Added a dated primary-manufacturer/standards survey, explicit proprietary-interface
  and legacy-quality limits, separate historical PToB evidence populations, an
  unknown-preserving error budget and staged independent recorded-event validation.
- Added an offline arithmetic/edition verifier and a new source/PDF/build/review
  manifest. Preserved prior editions and draft status; no firmware change, new
  hardware measurement, vendor integration, submission, push or promotion.

## 2026-10-19 — awake timing information and wake/listen power potential

- Added the new standalone research draft, matching PDF, four reproducible vector
  figures, explicit energy/drift scenarios and concrete physical sleep test protocol.
- Added selected sanitized PC117 derived observations, failures, denominators,
  coverage, claim provenance and public offline checks; earlier populations remain
  separate and original seals unchanged.
- Bound source/PDF, build identity and evidence in a new edition receipt. Retained
  draft status; no physical power/sleep test, arXiv submission or release.

## 2026-10-16 — USB/chrony, White Rabbit and viability research

- Added three unchanged source/PDF pairs: October 15 USB/chrony (11 pages),
  October 15 White Rabbit study (10 pages), and October 16 viability (15 pages).
- Preserved draft status and older editions; added explicit selection/provenance,
  three private-field redactions, matching hashes and destination visual review.
- Added delivery/tracking CSV checks and reproducible hypothetical model tables.
  Raw captures remain excluded; no accuracy, continuity or target acceptance upgrade.

## 2026-10-13 — V14 successor papers and research

- Added the October 12 V14-RC1 proposal (22 pages) and V14 research preprint
  (19 pages), preserving their source/PDF bytes and draft status.
- Added an immutable import receipt and separate V14 scientific exports,
  literature/build/review provenance, and the frozen RC1 contract and vectors.
- Preserved all observed PPS classifications, missing opportunities, expiry
  counters, and normative implementation issues; no precision claim was upgraded.
- Added public offline population/document checks and figure reproduction that
  require no private checkout. Earlier manuscripts and manifests are unchanged.

## 2026-10-09 — oscillator/PLL and evidence import

- Added the amended October 3 oscillator/PLL source unchanged.
- Exported a matching 17-page PDF, replacing the preceding 16-page snapshot
  for this repository; virtual-lock and proposed SoftPLL text are now included.
- Added the edition receipt, historical paper evidence, and PLL derived samples.
- Kept v12 model, R2 simulation, and R2 hardware records in separate collections.
- The October 2 proposal/preprint bytes and scientific claims are unchanged.

## 2026-10-09 — initial repository baseline

- Imported the latest matching proposal and main research preprint pairs,
  both dated 2026-10-02, unchanged in content and PDF bytes.
- Retained draft status, author credit, AI assistance disclosure, and the
  2026-10-02 evidence cutoff. No v12/R2 results added to either paper.
- Applied CC BY 4.0 through the companion license notice and repository policy.
- Established local Git history as the record for subsequent manuscript edits.
- Supporting research datasets and protocol implementation remain pending.

See [the immutable import receipt](imports/2026-10-09.json).
