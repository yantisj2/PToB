# Reproduction tools

## Fast offline timing checks

Run the seeded relay histories, P1 renewal schedules and RC1 pairing tests in
parallel. Use the same SDKs and Clang as the candidate check. Add `--gm` for
GM owner tests including request timing across a clock wrap.

```sh
CC=clang CXX=clang++ python3 -B tools/fuzz_v1.py --sdk "$IDF_PATH" \
  --deps artifacts/deps --out artifacts/new-fuzz
```

Use a fresh output directory. Each suite records its results there. These
simulations cannot establish RF delivery or measured precision.

## Standard BLE candidate

In a clean checkout, use the Nordic build environment with pyelftools,
Clang and the pinned SDKs. Pass retained build directories from that commit.

```sh
CC=clang CXX=clang++ artifacts/deps/venv/bin/python -B tools/check_v1_candidate.py \
  --matrix all --deps artifacts/deps --sdk "$IDF_PATH" --nm "$NM" \
  --out artifacts/new-candidate "$t096" "$ht1" "$corese" "$ss3" "$w12" "$n30"
```

Set NM to a symbol reader supporting the ESP ELF files. The full check includes
Nordic memory budgets and setup, confirms the four ESP builds agree on names,
and exercises receiver permission expiry. The default matrix covers the first
four boards. Use `--matrix p1` for W12 and N30 alone. Matching build inputs
still require comparison with the current deployment registry and device
readback. The receipt covers offline checks only.

Verify the approved seven-page Pi/M-HAT draft from its publication revision.
The verifier checks the 600-pulse/600-snapshot population, all tails, protocol
health and the original publication file hashes. Export the revision to a
temporary directory to run the exact check from a current checkout:

```sh
pi5_edition=$(mktemp -d)
git archive 5b0728ed757bc29c7a92f8cba5bb12afbd1c2bf9 | tar -xf - -C "$pi5_edition"
python3 -B "$pi5_edition/tools/verify_pi5_gateway.py"
```

This uses public Git history and the Python standard library. It reproduces
the selected evidence arithmetic and publication identity checks offline.
See the [paper](../papers/pi5-mhat-gateway/README.md) and
[Pi setup and source checks](../gateways/pi5/README.md).

Native firmware builds automatically retain the latest two successful images per
device/profile and release compiler intermediates. Use
`python3 -B tools/firmware_artifacts.py plan --out artifacts/storage-plan.json`
to review cleanup of existing output. See [firmware storage](../docs/firmware-storage.md)
for recovery pins, applying plans and offline verification.

Run `python3 tools/verify_ble_tail_multipath_paper.py` to verify the latest
26 October public review draft's cadence, propagation, channel-mix regression,
holdover, loss-age and confidence examples, distinct W12/N30 populations and
edition identities. Selected reviewed source snapshots make the check independent
of unpublished branch history. See the [multipath paper](../papers/ble-tail-multipath/README.md).

Run `python3 tools/verify_indoor_pnt_paper.py` to verify the 26 October indoor
PNT draft's analytical timing/motion budgets, clock composition, correlation,
geometry, hypothetical pilot/cost examples and separate historical populations.
This standard-library offline analysis operates no hardware and qualifies no
localization, UWB integration or GNSS equivalence.
See the [indoor PNT paper](../papers/indoor-pnt/README.md).

Run `python3 tools/verify_indoor_ips_paper.py` for the 26 October PToB-IPS public
research draft. It checks pseudorange/clock recovery, geometry and covariance,
quantization, correlated averaging and bias floors, aligned multi-rate receiver
reservations and cyclic conflicts, motion arithmetic, selected W12/N30 data and
publication identity. It needs only Python 3.9+ and the public checkout. The
unpublished predecessor is not required. All IPS examples are analytical model
output, not hardware or positioning qualification. See the
[paper and build guide](../papers/indoor-ips/README.md).

Run `python3 tools/verify_s3_fine_paper.py` from the repository root to check
current ESP32-S3 follow-up rows, eligibility, full-window tails, training-derived
offsets, subset identities, denominators and the matching source/PDF manifest.
This standard-library offline verifier does not open hardware or reproduce the
private physical extraction. The [fine-capture collection](../evidence/s3/2026-10-22-fine/README.md)
retains the completed 660-second result and its unqualified output target.

The original `tools/verify_s3_paper.py --require-long-cohort` binds the previous
source/PDF bytes. Run it at the historical revision recorded in the
[follow-up edition receipt](../papers/editions/s3-timing-2026-10-22-fine.json),
`70a9c69ad6f823b8ca1acaf28180c7c010fe748e`, to reproduce that edition. Its
[original manifest](../papers/editions/s3-timing-2026-10-22.json), evidence and
verifier semantics remain unchanged; replacing the working paper does not
reclassify the original incomplete 660-second attempt.

Run `python3 tools/verify_robotics_edition.py` to check the 22 October robotic
gPTP/TSN draft's causal map composition and validity, unknown-bound propagation,
motion, holdover, serialization and simplified schedule examples, candidate
pilot denominator, statistical illustration, separate historical populations,
bibliography and edition identities. The launcher supplies the exact historical S3 citation to the unchanged sealed
verifier, so newer paper editions do not break reproduction. This offline
standard-library check does not implement gPTP, operate devices or establish TSN/robotics qualification.

Run `python3 tools/verify_timecode_paper.py` to check the 22 October Bluetooth
timecode draft's exact rational frame/sample examples, all nominal-day drop-frame
minute transitions and invalid labels, boundary ambiguity, hypothetical drift and
holdover arithmetic, bibliography keys, and edition/source/PDF identity. This
standard-library check does not implement a vendor protocol or qualify hardware
or interoperability. See the [paper catalogue](../papers/README.md).

Run `python3 tools/verify_v14_proposal.py` with Python 3.9+ to verify the V14
public review source and PDF, archived review copies, cited source pins and
four independent coarse TZ wire/HMAC known answers. Include the recorded Git
history when cloning. The checks cover document identity and wire fixtures.

Run `python3 tools/verify_v14.py` from the repository root with Python 3.9+ to
also check the immutable V14 import hashes, both separate PPS-phase populations,
complete opportunity accounting, diagnostic deltas and frozen RC1
tables/examples/HMACs. The replaced proposal pair resolves through hash-checked
Git history at the exact revision recorded in the new edition manifest; include
that history when cloning. `tools/check_v14_document.py` checks that frozen
proposal alone. Unchanged imported files are always checked in place.
The [V14 collection](../evidence/v14/2026-10-12/README.md) documents its scope and
optional figure reproduction using `tools/derive_v14_figures.py`.

Run `python3 tools/verify_evidence.py` from the repository root with Python 3.9+
to verify imported evidence hashes and recompute the seven separate PLL capture
error summaries from included CSV samples. It uses only the standard library
and never accesses hardware or private archives. It does not qualify calibration,
physical output, native state decisions, or the original extraction process.

The frozen v12 model has [separate reproduction instructions](../evidence/v12/model/README.md).

Run `python3 tools/verify_research.py` to verify the October 15–16 paper/export
hashes, USB delivery and tracking populations, and hypothetical viability model
outputs. See the [research collection](../evidence/research/2026-10-16/README.md)
for its reproducible subset and excluded private raw captures.

The latest [PToB Viability preprint](../papers/ptob-viability-preprint.pdf)
is approved for public draft review; its
[publication receipt](../papers/editions/viability-2026-10-30-publication.json)
records approval while preserving the preparation checkpoint.
Run `python3 tools/verify_viability_paper.py` to check the 30 October viability
source/PDF edition, two-page expansion limit, pinned public references and
claim/summary correspondence. Add `--replay` to run the supporting public
numerical verifiers, including holdover prefix replay; allow several minutes.
The original imported viability pair is checked through its recorded public
Git revision, with the immutable import hashes preserved. These are document,
data and numerical checks, not physical calibration or firmware acceptance.

Run `python3 tools/verify_stability.py` to check the selected October 16 stability
summary hashes and aggregate accounting. The
[collection](../evidence/stability/2026-10-16/README.md) separates controller
recovery, upstream loss, MCU faults and USB nonresponse. Private raw logs are
excluded; this check does not repeat their physical extraction.

## BLE reception and correction delivery

Run the offline check on one continuous train with a stable boot,
parent and capture epoch. Keep the input logs in ignored local storage.
See the [diagnostic ring layouts](../docs/t096/diagnostics.md).

```sh
python3 tools/ble_delivery.py rx.jsonl --tx tx.jsonl --channels 22 36
python3 tools/test_ble_delivery.py
```

Use the default 16 Hz for a GM or ordinary relay. Add `--hz 32` for a
diversity relay. Use JSON lines with a common monotonic host time `t` in seconds. For RX,
`rows` contains only changed four-byte slots from consecutive `diag 030a`
snapshots, each an array of four byte values. Discard the first snapshot.
For TX, `tx.hex` is the complete 64-byte `diag 030b` response as hex.
Include the first TX snapshot as a baseline. Split logs at every train
change, including changes between status polls. Capture frequently enough
to avoid ring overwrite. The tool checks available scope fields, unwraps
RX events using nominal cadence, and pairs unique low event bytes and
channels within 700 ms. Host timestamps do not measure radio latency.

Delivery counts cover all channels. Missing snapshots and unrecognized
carrier layouts cannot establish an absent correction. A reference is
counted when either of the next two observed consecutive transmissions
names the original event. These are physical trace observations only.
They cannot establish authentication, receiver acceptance or clock accuracy.

The optional channel range selects the periodicity analysis only. The tool
uses the first half of observed events to select the 16 ms interval with the
most losses on a 0.8 ms grid, then reports misses and denominators inside
and outside that interval on the second half. Compare the 102.4 ms candidate
with the nearby control periods. A phase pattern can have aliases and does
not identify a transmitter. A null result means a missing population or no
training losses.

## Check a W12 or N30 P1 display map offline

Use Python 3.11+ with trusted local commissioning evidence. Run the synthetic
tests without any private inputs. For a real bundle, supply the original
owner-only enrollment file and the predecessor's installation receipt.
Add the new installation receipt to check the completed update as well.

```sh
python3.11 -B tools/test_p1_map.py
python3.11 -B tools/check_p1_map.py --bundle "$bundle" --registry "$registry" \
  --enrollment "$enrollment" --predecessor "$previous_receipt" --installed "$new_receipt"
```

The check reconstructs all six configuration sectors in memory, including
every alias, and compares their digest with the manifest and recorded flash
readbacks. It supports generation one in the first banks, with the device
alias as its name and clockwise rotation on N30. Other layouts need their
own reconstruction. This check reads local files only. It cannot establish
current device state, authorize installation or qualify timing.
