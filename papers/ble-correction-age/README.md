# When Is a BLE Timing Correction Too Late?

Jonathan Yantis · 14 December 2026 · six-page author-review draft. No publication approval.

[Paper](main.pdf) · [LaTeX](main.tex) · [Computed tables](results.json) · [Prospective experiment and scorer](pilot/README.md) · [Edition and hashes](edition.json)

Three separate hardware windows compare settled eligibility on a 16 Hz path at 250, 275 and 300 ms. Offline replay then asks how two later BLE observations compare with the same frozen map. Neither analysis measures the advantage of accepting a late update against independent time. The experiment is prepared and unrun.

## Reproduce

Run from this directory in this repository at the paper edition. Use Python 3.9+, a C11 compiler and Tectonic 0.17 with the standard bundle. The first TeX build may fetch public packages. No device or private input is required.

```sh
python3 analyze.py > /tmp/ptob-correction-replay.json
diff -u results.json /tmp/ptob-correction-replay.json
python3 -B pilot/test_score.py
python3 verify.py
tectonic main.tex
```

Verify the committed PDF before rebuilding if exact byte identity matters. Rebuilds can change PDF dates or identifiers. The verifier checks the edition bytes. The replay links the repository's [clock routines](../../firmware/t096/src/rc_boundary.c) with unused radio functions discarded. Use the source from this edition. Source revision 72e5c82c contains the same clock code. The harness initializes a fresh estimator per run. The projected observations do not reproduce admission decisions.

## Selected evidence and provenance

Original hardware observations, 14 December 2026. Selected after collection by availability of both alternate endpoint controls on the single-relay HT1 client. Earlier two-limit comparisons, direct reception, different cadence, channel surveys and earlier stock-quartz tests are outside this population. No records from those studies were used to fill gaps. The manuscript's 0.18 ppm example is arithmetic. It supplies no calibration.

- [Sources](data/sources.csv) records firmware suffixes, relay set, observed rates, missed trace counts and SHA-256 identities of the original private endpoint, observation and rate files. The standard and alternate relay maps were c00fc0ff1f and e00ff01f1f in little-endian display order. Client revisions were 02c1448c in A/B and 781a2324 in C. The GM used the full fallback map. These runs predate the current fleet. No current-device acceptance is inferred.
- [Gate counters](data/gates.csv) retain both reads of both pages per run. Each source page contained 16 little-endian 32-bit words. We checked status, boot and build continuity. Words 1 and 2 give limits converted from microseconds to ms, 4–6 give observed, live and control durations, and 8–10 give falls and skips. End 0 is the initial read. The page label 300 carries a 250 ms control in C. In results.json the live_closed_us_by_page array follows page order 275, 300. Each numbered page gives span in microseconds, live limit, live percent, live falls, control limit, control percent and control falls. No wrapping counter occurred. C's 250/300 page yields 1.579497 s closed from 59.985992 s observed.
- [Accepted observations](data/observations.csv) contain all downstream schema 3 accepted pairs in capture order, fields 2–4. Per run the first receive tick is translated to 16,000,000 and parent time to 1,000,000,000 ns. Completion ticks share the receive offset. The accepted sequences were consecutive from 29–2635, 27–1272 and 162–1035 respectively. The raw and translated replay residual streams matched. No upstream interpolation, RF reconstruction, identity or enrollment data enter this dataset.
- All rates and trace-loss counts are descriptive capture metadata. The endpoint and replay results can be recomputed from the public selections. Raw instrumentation files are excluded. Prospective synthetic fixtures are kept separate.

Copyright © 2026 Jonathan Yantis. Original paper, figures, selected measured data and derived results are [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Original code and ordinary documentation are [MIT](../../LICENSE). Existing firmware retains its own notices.
