# Delayed correction pilot · 15 December 2026

**Prospective protocol v1 · Jonathan Yantis · prepared before collection.** Run an offline comparison of one update applied versus omitted on the same previously trained receiver. No output, admission, qualification, channel or protocol changes. Keep this edition and the retrospective results frozen. Record amendments before new measurements.

## First 15 minutes

1. Check power, factory bindings, installed receipts, diagnostic capacity and new faults. Use HT1-1 as the PPS-fed GM, TC-02 as the one RC relay and HT1-2 as the downstream RC. TC-02 ended in GM mode. Record prior roles, verify independent GM service and use temporary runtime selection for the test. Restore prior roles on exit. Record actual firmware, parent and root boots, counter epoch, map, power, antenna positions, reference calibration, air conditions and starting die temperatures. Keep SID 12 at 16 Hz with ordinary authentication, existing correction limits and automatic map selection. No second parent or LoRa training in the measured path.
2. Check timing capture capability before committing a block. A separate calibrated pulse source must be hardware timestamped on the receiver's extended 16 MHz timebase and mapped to the same epoch as the parent with known fixed delays. Never discipline either branch from those edges. Verify epoch, polarity, edge spacing, path delay, uncertainty, counter continuity and flagging of missing edges on a dry capture. Calibrate on a separate prior segment. Record raw and corrected coordinates. Do not center errors on scored observations. Record the common-mode uncertainty if both clocks rely on GNSS.
3. Prefer 100 Hz independent edges. If only an independently associated local GNSS PPS is available, label the entire block **PPS endpoint only**. No within-second maximum or continuous accuracy claim. Without either input, collect BLE availability and transport diagnostics only. A USB arrival time, the GM's own PPS, a screen value or a summary RMS cannot substitute.
4. Verify the holdover trace has uninterrupted accepted sequences. Obtain the inherited age of the exact matched parent correction at its original radio event, plus the following per-event fields. The ordinary schema 3 cursor alone lacks inherited age. Before scoring, join authenticated correction metadata to the accepted event using parent boot, epoch, publication, event, channel and capture association. Use receiver-side records or an independently decoded, unambiguous parent log. Confirm the original capture tick, completion tick, reference generation and commit. The indexed fields in the export below are the result of this review. **If unavailable, pause the primary test.** A read-only instrumented capture would then be required. This package contains no hardware driver or firmware change.
5. Run the synthetic checks below. Perform a 30 s excluded dry capture. Verify that the two exports cover the same boot and clock epoch as the raw cursor, timing fit and reference, including through an ordinary reception gap. Compare replay and observed map generations and rates. If the hardware uses a fixed phase bias, express the reference in the uncorrected parent coordinate by subtracting that predeclared bias from reference time. Stop if its sign or magnitude is uncertain.

## Fixed collection plan

Use six separately acquired 180 s blocks with 60 s of prior settling each. Collect complete streams from settling through the end. Start scoring after the first 48 updates of a new replay, with no search for favorable subwindows. Preserve all acquisition failures, skipped blocks and the final incomplete second. Hold placement and AP settings fixed, log natural losses, wait 30 s between blocks and reacquire the receiver separately. Keep GNSS outages, parent/term changes, clock discontinuities, unknown associations or lost accepted-pair records as failed blocks. Do not silently replace them. Keep failures and all raw exports under ignored local artifacts. A reboot, clock epoch change or new calibration begins a different cohort. Record end temperatures and check faults before releasing USB.

Age at commit is inherited microseconds plus rate-scaled receive-to-completion time rounded up by the map implementation. Bands 0–4 have lower bounds 0, 225, 250, 275 and 300 ms, inclusive, with an open upper limit in the last. Count consecutive missed scheduled downstream receive opportunities immediately preceding the original event, using aligned TX completions and receiver status. Classify 0, 1 and 2 or more. Preserve no-transmission and ambiguous alignment separately. Never infer a burst from a trace cursor gap. Use no fabricated ages, forced rejections, post-hoc loss injection or interpolated parent timestamps.

## Export contract and dry run

Run from this directory with Python 3.9+ and a C11 compiler. The commands below are offline. Use a fresh private directory per attempted block. File paths below assume the repository's ignored artifacts directory.

- `pairs.jsonl` contains the original reviewed downstream schema 3 holdover trace, one page per line. Keep a single source and boot. Verify capture association separately.
- `ages.csv` header is `boot,seq,tick,parent_age_us,missed_before,scope_valid`. Use the accepted sequence in field 1 (zero-based), completion tick in field 4, exact inherited age and burst above. Set scope_valid to 1 only for reviewed, authenticated, continuous, unambiguous records. Preserve rejects in the source evidence.
- `edges.csv` header is `boot,type,tick,time_ns`. R rows use the independent hardware edge tick and calibrated reference time. X rows mark a known missed scheduled edge with its expected tick and zero time. Include the full schedule from before scoring through at least the final update. Never score an X. Export integer ticks and nanoseconds. Reject simultaneous event and reference ticks until ordering is resolved.
- Keep raw files, source versions, hashes, clock and RF logs, association checks, missing data, edge uncertainty and the reason for every failed block. Use a fresh output directory on a failed schema check.

```sh
python3 -B test_score.py
run=../../../artifacts/local/correction-age-pilot/block01
python3 -B prepare.py "$run/pairs.jsonl" "$run/ages.csv" "$run/edges.csv" "$run/events.csv" --hz 100
python3 -B score.py "$run/events.csv" "$run/decisions.csv" --hz 100 > "$run/summary.json"
```

Use 1 for both rates in PPS mode. The join checks schema, accepted sequences, boot, scope flag and schedule. It cannot establish authenticity or independent reference quality. Inspect errors before using output. Never mix rates within an analysis.

## Fixed analysis

For each decision after warm-up, clone the replay clock and fit before incorporating the candidate. Apply the update in one branch and omit only this update in the other. Preserve scheduled slew and train both branches with every subsequent accepted input in order. Reference rows never train the clock. The replay tests the map estimator conditional on recorded input. It does not model changed traffic, admission or a physical actuator.

Use the common edges in (commit, commit + 1 s]. Require exactly 100 edges at 100 Hz or one edge for the PPS endpoint. Missing edges, unexpected counts, invalid maps and truncated horizons retain a denominator row with blank scores. Mark a failed causal replay as a block failure. Report coverage and reasons. For each complete pair compute peak absolute phase in ns for each branch, apply minus skip, and sampled crossings at or above 1,000 ns. Preserve both outcomes. A negative difference favors applying. Analyze each age and burst cell within block first. Summarize by median of block medians with full range and counts, including blocks with no data. Treat overlapping decisions as correlated. Report the distribution of incomplete pairs and check sensitivity to the stated reference uncertainty.

This is a pilot. Do not propose a threshold from cells with fewer than 20 complete decisions per block in at least four blocks. Even with coverage, show sign by block, adjacent bands and the calibration uncertainty before interpreting a crossover. Report inconclusive, flat or conflicting findings. No automatic firmware change follows from these results.
