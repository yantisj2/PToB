# Claim and evidence index

These dated collections support review of specific experiments. They are not a
single pooled benchmark or a statement of current firmware acceptance.

The [December BLE correction-age study](../papers/ble-correction-age/README.md)
keeps the selected observations and replay code with the manuscript.
Five monitored windows yielded 11,924 paired decisions, only eight in the
275–300 ms band. The [controlled delay replay](../papers/ble-correction-age/delay.json)
uses 276 matched originals. Its estimates do not establish absolute UTC accuracy.

The [research portal](https://ptob.dev/research/#measurements) summarizes the
measurement methods and results alongside the papers.

The **30 October 2026 [PToB Viability preprint](../papers/ptob-viability-preprint.pdf)**
is the latest approved public-review synthesis across these collections.
Its [edition manifest](../papers/editions/viability-2026-10-30.json),
[source and evidence audit](../papers/editions/viability-2026-10-30-audit.json)
and [publication approval](../papers/editions/viability-2026-10-30-publication.json)
retain the selected inputs, separate populations and review history.

| Claim or question | Evidence | Boundary |
| --- | --- | --- |
| HT1 and T096 Fixed500 LoRa receive timing and holdover | [December 11 in-room results](lora/2026-12-11-fixed500/README.md) | Local PPS and captured SX1262 edges on HT1-1 and TC-04. HT1 adaptive holdover improved the earlier capture in replay. TC-04 candidate parity is from replay. |
| T-Watch GNSS-free BLE / LoRa / HOLD service and source transitions | [November 17 common-clock study](twatch/2026-11-17-common-clock/README.md) | Completed fixed primary and separate parent-repetition cohorts; paper withdrawn and further research deferred; model consistency and sampled continuity, not independent UTC/output or holdover accuracy |
| Pi 5 RP1 PIO pulse capture beside the GPIO interrupt, and chrony PPS poll timing | [November 21 PIO pilots](pi5/2026-11-21-pio/README.md) | Approved for publication; five development pilots of 90–900 s on one unit, every pulse and gap kept; PIO period scatter near 50 ns in 60 s blocks against 0.5 µs for the interrupt in the one long calm capture; direct markers bracketed to ±0.58 µs with the link split unknown; `poll 0` bursts to 24–26 µs correlated with late chrony processing, mechanism not established; no burst in 8.2 h under `poll 2`, wraps inferred; a 5 s and 10 s network time shift that chrony followed over the PPS, cause not identified; no independent reference, not accuracy or acceptance |
| Pi 5 / M-HAT forward PPS gateway continuity and timing tails | [November 2 Pi final window](pi5/2026-11-02/README.md) | Approved for public draft review; 600/600 pulses, 872 ns GPIO phase RMS / 4.809 µs absolute P99 / 7.017 µs max; disciplined-clock feedback metric, not independent UTC or Ethernet accuracy |
| Longest sampled sub-1 µs W12 holdover at P99 | [October 30 holdover](w12/2026-10-30-holdover/README.md) | Replayed 64 s rolling device grid; separate 75 s fixed cohort, failure at 76 s; later 24 s windows retained; BLE-relative sampled shadow, not independent UTC/output |
| Current W12 delivered clock, UTC-basis repair and downstream TX baseline | [October 24 W12 baseline](s3/2026-10-24-w12-utc-basis/README.md) | 522/600 W12 PPS eligible, 60.328 ns RMS / 180 ns maximum; downstream 451/600 and 211 ns maximum; sampled TX 58/120 and 226 ns maximum. Availability and calibrated UTC/output gate remain open |
| ESP32-S3 empirical fine capture and completed-window tails | [October 22 fine follow-up](s3/2026-10-22-fine/README.md) | 657 eligible / 660 nominal opportunities, three invalid, no nominal missing; actual 166.590 ns RMS / 1591 ns maximum, all tails retained; empirical RX, estimated TX and output target unqualified |
| ESP32-S3 relative timing and the gap to Nordic event timestamps | [October 22 S3 study](s3/2026-10-22/README.md) | Incomplete fixed 660-second attempt, 615 valid / 660 nominal opportunities; disabled capture ending and separate historical Nordic population; raw 80 MHz activity is not a qualified RF timestamp |
| Awake training-window budget and potential wake/listen power tradeoffs | [October 19 PC117 pilot](power/2026-10-19/README.md) | Six separate runs, all windows and missing observations; RF stayed on, energy/drift curves hypothetical, sleep and calibrated output pending |
| Current BLE-derived RC versus USB Direct timing | [October 17 USB comparison](usb/2026-10-17/README.md) | Fixed shared-bus window; sanitized observations, separate RX/chrony/availability populations; clean-bus and independent UTC validation pending |
| Current admission/continuity fixes and unresolved USB blackouts | [October 16 stability engineering](stability/2026-10-16/README.md) | Separate v63/v67/v68/v69 and W12 observations; failures retained; no durability or UTC qualification |
| USB/chrony delivery, oscillator-extension research and system viability | [October 15–16 research](research/2026-10-16/README.md) | Shared-source agreement; separate historical runs; hypothetical scaling models |
| V14 boundary-clock regeneration, prospective one-RC phase, and renewal | [October 12 V14 research](v14/2026-10-12/README.md) | 504 observed edges with complete 602-opportunity accounting; fractional PPS phase, not calibrated UTC or output |
| Prospective edge calibration and causal publication in the October 2 papers | [Historical paper collection](papers/2026-10-02/README.md) | PPS-shadow, internal compare, and W12 predictions retain different methods and populations |
| Software-map convergence and native lock in the October 3 follow-up | [PLL collection](papers/oscillator-pll-2026-10-03/README.md) | Hardware-derived errors and sampled states; not quartz/carrier or electrical-output qualification |
| v12 behavior under declared scheduling, loss, and clock assumptions | [Numerical model](v12/model/README.md) | Synthetic inputs; historical model differs from R2 firmware |
| R2 control/service and P1 behavior in a controller/PHY simulator | [R2 simulation](v12/r2/simulation/README.md) | Synthetic clocks/sources; failed P1 campaign retained |
| What the selected T096 hardware campaigns actually observed | [R2 hardware](v12/r2/hardware/README.md) | Finite installation/startup/UI/service observations; open precision and continuity limits retained |

Each collection preserves its own protocol/profile, source/image identities,
denominators, failures, and unknowns. A build result inside a hardware campaign
record remains a build result. A reviewed simulation remains simulation.

## Integrity and reproduction

Run from the repository root with Python 3.9 or newer:

```sh
python3 evidence/twatch/2026-11-17-common-clock/verify.py
python3 papers/mcxo-holdover-duration/tools/verify.py
python3 tools/verify_evidence.py
python3 tools/verify_v14.py
python3 tools/verify_research.py
python3 tools/verify_viability_paper.py --replay
python3 tools/verify_stability.py
python3 tools/verify_usb_results.py
python3 tools/verify_power.py
python3 tools/verify_s3_fine_paper.py
python3 tools/verify_w12_utc_results.py
python3 evidence/pi5/2026-11-21-pio/verify.py
```

The November 2 Pi gateway verifier binds the bytes of its publication, and
tracked files such as `.gitignore` have changed since. Run it from that
revision instead of the current tree:

```sh
pi5_edition=$(mktemp -d)
git archive 5b0728ed757bc29c7a92f8cba5bb12afbd1c2bf9 | tar -xf - -C "$pi5_edition"
python3 -B "$pi5_edition/tools/verify_pi5_gateway.py"
```

The previous S3 edition's source/PDF verifier runs at its recorded historical
revision; its immutable manifest binds the previous bytes. The fine follow-up
verifier checks the current selected data and matching edition.

This checks all imported evidence files against the [import manifest](imports/2026-10-09.json)
and recomputes seven PLL capture populations from the included derived samples.
The V14 command checks its [separate receipt](../papers/imports/v14-2026-10-13.json),
recomputes both PPS populations/diagnostic deltas and verifies the frozen RC1
tables/examples using the preserved proposal's hash-checked Git revision.
It also checks the [V14 public review edition](../papers/editions/v14-rc-2026-11-06-publication.json)
and coarse TZ known answers. Include the recorded history when cloning. The
[12 October RC1 proposal](https://github.com/yantisj2/PToB/blob/9614cc23ead214d9197521091a7d98fdace2eb52/papers/ptob-v14-sig-proposal.pdf)
is the manuscript for the frozen evidence.
The original [verification record](v14/2026-10-12/verification-2026-10-13.json)
retains its dated checks, separate from historical C, raw extraction and hardware.
The v12 model has its own [standalone test instructions](v12/model/README.md).
The stability command checks the selected public summary hashes and aggregate
accounting; private raw logs are excluded, so physical extraction is not reproduced.
The [local verification record](imports/verification-2026-10-09.json) distinguishes
checks rerun for this import from historical results.

The import manifest records original and public hashes, selection, and every
redaction. Local silicon identifiers, private checkout prefixes, and one raw
console fragment were removed; numerical results, cohort aliases, and incomplete
record denominators were retained. Original sealed archives were not modified.

Paths inside historical records are **archive provenance locators**, not live
links or assertions that those files are included. Original code hashes and seal
verification outcomes are preserved as historical records; this import did not
reverify private archives. Raw console/RF/instrument captures, enrolled images,
and the full R2 build environment are not included. Consequently, reviewers can
inspect summaries and reproduce the documented subset, but cannot independently
reconstruct every physical experiment from this checkout.

Original evidence records and included derived CSV datasets are licensed under
[CC BY 4.0](LICENSE.md). Executable model and verification code uses MIT.
