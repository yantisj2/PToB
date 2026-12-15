# When Is a BLE Timing Correction Too Late?

Jonathan Yantis · 15 December 2026 · eight-page draft approved for public review. The PDF preserves the author-review label of the reviewed manuscript.

[Paper](when-is-a-ble-timing-correction-too-late.pdf) · [LaTeX](when-is-a-ble-timing-correction-too-late.tex) · [Computed tables](results.json) · [PPS results](endpoints.json) · [Delivery and delay results](delay.json) · [Study design](pilot/follow-up.md) · [Edition and hashes](edition.json)

The earlier three-window BLE study and the new five-window local PPS pilot answer different questions. The new pilot recorded 65.3% eligibility at 300 ms and 34.5% under the concurrent 275 ms shadow rule. Only eight of 11,924 complete comparisons fell in the 275–300 ms band. The controlled offline test compares the same 276 selected originals at five imposed ages. Section 8 gives a worked timing budget for designers.

## Reproduce

Run from this directory in a checkout with Python 3.9+ and a C11 compiler. Only the optional last command needs Tectonic 0.17 and the standard bundle. The first TeX build may fetch public packages. No device or private input is required.

```sh
python3 analyze.py > /tmp/ptob-correction-replay.json
diff -u results.json /tmp/ptob-correction-replay.json
python3 -B pilot/test_score.py
python3 -B endpoints.py > /tmp/ptob-endpoints.json
diff -u endpoints.json /tmp/ptob-endpoints.json
python3 -B pilot/delay.py > /tmp/ptob-delay.json
diff -u delay.json /tmp/ptob-delay.json
python3 -B verify.py
mkdir -p ../../artifacts/paper-build
tectonic --outdir ../../artifacts/paper-build when-is-a-ble-timing-correction-too-late.tex
```

Verify the supplied PDF before rebuilding if exact byte identity matters. Rebuilds can change PDF dates or identifiers. The verifier checks the edition bytes. The replays compile the [frozen estimator](clock/src/rc_boundary.c) with unused radio functions discarded. The C file, matching include/rc_boundary.h and protocol/group_auth.h are byte-identical selections from firmware/t096 at 381d3df11918fcdae5dbd444774dbf6be099cc5d. They retain [Apache-2.0](../../LICENSES/Apache-2.0.txt) notices. No device configuration or keys are included. The snapshot keeps replay independent of later changes in the firmware tree.

## Local PPS pilot, 15 December

The [original protocol](pilot/README.md) preceded acquisition. The first route supplied two transport-only attempts with no receiver PPS. The other four planned attempts were withdrawn before acquisition. The replacement route used a T096 grandmaster, a T096 relay and an HT1 client on 0.15.469 with a receiver-only diagnostic extension (6c321f4a). It appended authenticated age and match context to the bounded trace. Five of six attempts had full monitoring. The sixth lost the GM host monitor about 11 seconds into scoring. Its 2,551 received updates and 180 pulses are excluded throughout. Dry runs are excluded. The first replacement window's setup overlapped restoration of the earlier receiver. Exact placement and external interference were uncontrolled.

[Window metadata](data/pps/windows.csv) gives counter deltas in microseconds from complete polls inside each interval. The live and 250 ms control share live_span_us. The 275 ms control uses other_span_us. Falls count transitions out of eligibility. The last two hashes identify the original merged replay input and the private receiver stream respectively. Fit checks count sampled agreements for both fitted and applied rates. The capture checks, match, loss alignment and gate deltas precede export and cannot be independently reconstructed from the selections alone.

Files 1–5 in [data/pps](data/pps/) retain all accepted inputs in the 180 s windows plus bracketing pulse rows. Each window ends at tick 2,928,000,000 after a common translation of capture and completion ticks. Parent and pulse nanoseconds share a translation placing the first included reference at one second. The provisional +10,543 ns receiver bias has already been subtracted from the pulse coordinate. No phase centering is applied. Loss codes 0, 1, 2 and 3 mean zero, one, two or more and unknown. Use endpoints.py for this edition. It preserves unknowns separately and enforces the scheduled cutoff even where the drain contains another edge.

In endpoints.json the keys 0–4 indicate bands beginning at 0, 225, 250, 275 and 300 ms. A slash adds the preceding loss class. Missing cells have zero observations. Sensitivity shifts reference times by ±100 ns. Nominal opportunity counts are planning calculations only. All selections and derived data are credited to Jonathan Yantis under CC BY 4.0.

## Delivery and controlled delay

[Delivery counts](data/pps/delivery.csv) cover the same five windows. Each row is a selected aggregate from the 15 December host observations. The final column identifies the private relay stream by SHA-256. The corresponding receiver stream identity is in windows.csv. TX events are changed relay log entries within the host sampling boundaries. RX events were matched by event byte and channel to a unique observed transmission within 0.5 s. Host time disambiguates counter wraps and never enters the phase fit.

Table 9 starts with successful original receptions. We looked for an original event reference in each of the next two completed transmissions. Unknown follow-up content (43) and uncertain reception of an offered reference (1) are combined in the final row. An absent match over two transmissions says nothing about later delivery. The raw radio logs remain private. The package verifies both partitions and totals. Median and nearest-rank 95th percentile processing-inclusive delays come from completion minus capture ticks divided by 16,000 for milliseconds, using all accepted pairs within each receiver window.

[Controlled replay](pilot/delay.py) builds [the delayed branch test](pilot/delay.c) against the v1 fitter. All 11,924 complete zero-delay pairs must match the original scorer. For the same original it computes target ticks using inherited age and fitted rate at 277.5, 282.5, 287.5, 292.5 and 297.5 ms. It checks achieved age, rejects overtaken or discontinuous inputs, requires one common pulse and skips overlapping horizons. The prior map must remain younger than 300 ms through the latest target. Recorded context was continuous, but per-input authenticated deadlines at artificial times are unavailable. The replay cannot certify live admission. No new hardware trial was performed for this revision.

In [delay.json](delay.json), last_minus_first compares the absolute error at 297.5 ms with that at 277.5 ms. Better means smaller at the later target. The 95th percentile is the nearest rank of the magnitude of the paired change. The two shifted references are sensitivity checks in ns. Counts of 57, 54, 54, 59 and 52 come from one session. No two-session or natural-loss coverage claim is made. The separate diagnostic projection of expired prior maps is outside this paper.

## Selected evidence and provenance

Original hardware observations, 14 December 2026. Selected after collection by availability of both alternate endpoint controls on the single-relay HT1 client. Earlier two-limit comparisons, direct reception, different cadence, channel surveys and earlier stock-quartz tests are outside this population. No records from those studies were used to fill gaps. The manuscript's 0.18 ppm example is arithmetic. It supplies no calibration.

- [Sources](data/sources.csv) records firmware suffixes, relay set, observed rates, missed trace counts and SHA-256 identities of the original private endpoint, observation and rate files. The standard and alternate relay maps were c00fc0ff1f and e00ff01f1f in little-endian display order. Client revisions were 02c1448c in A/B and 781a2324 in C. The GM used the full fallback map. These runs predate the current fleet. No current-device acceptance is inferred.
- [Gate counters](data/gates.csv) retain both reads of both pages per run. Each source page contained 16 little-endian 32-bit words. We checked status, boot and build continuity. Words 1 and 2 give limits converted from microseconds to ms, 4–6 give observed, live and control durations, and 8–10 give falls and skips. End 0 is the initial read. The page label 300 carries a 250 ms control in C. In results.json the live_closed_us_by_page array follows page order 275, 300. Each numbered page gives span in microseconds, live limit, live percent, live falls, control limit, control percent and control falls. No wrapping counter occurred. C's 250/300 page yields 1.579497 s closed from 59.985992 s observed.
- [Accepted observations](data/observations.csv) contain all downstream schema 3 accepted pairs in capture order, fields 2–4. Per run the first receive tick is translated to 16,000,000 and parent time to 1,000,000,000 ns. Completion ticks share the receive offset. The accepted sequences were consecutive from 29–2635, 27–1272 and 162–1035 respectively. The raw and translated replay residual streams matched. No upstream interpolation, RF reconstruction, identity or enrollment data enter this dataset.
- All rates and trace-loss counts are descriptive capture metadata. The endpoint and replay results can be recomputed from the supplied selections. Raw instrumentation files are excluded. Prospective synthetic fixtures are kept separate.

Copyright © 2026 Jonathan Yantis. Original paper, figures, selected measured data and derived results are [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Original code and ordinary documentation are [MIT](../../LICENSE). Existing firmware retains its own notices.
