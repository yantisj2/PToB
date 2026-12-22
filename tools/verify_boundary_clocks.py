#!/usr/bin/env python3
"""Recompute the four boundary-clock tables from the published selections."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import csv
import hashlib
import json
import math
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PAPER = ROOT / "papers/ptob-boundary-clocks.tex"
V14 = ROOT / "evidence/v14/2026-10-12"
AGE = ROOT / "papers/ble-correction-age"


def require(test, message):
    if not test:
        raise ValueError(message)


def read_csv(path):
    with path.open(newline="") as stream:
        return list(csv.DictReader(stream))


def rms(values):
    return math.sqrt(math.fsum(x*x for x in values) / len(values))


def percent(x, n, places=2):
    return f"{100*x/n:.{places}f}" + r"\%"


def phase_tables():
    samples = read_csv(V14 / "pps-sanitized.csv")
    summary = json.loads((V14 / "summary.json").read_text())
    nominal = math.ceil(summary["duration_s"])
    usable = [s for s in samples if s["reference_valid"] == s["map_available"] == "1"]
    causal = [s for s in samples if s["map_available"] == "1"]
    errors = [int(s["phase_ns"]) for s in usable]
    require((nominal, len(samples), len(causal), len(errors)) == (602, 504, 501, 436),
            "Pulse accounting changed")
    gaps = [float(s["gap_before_s"]) for s in samples[1:]]
    require(sum(g > 1.5 for g in gaps) == 13 and round(max(gaps), 3) == 59.017, "Gaps")
    require(round(rms(errors), 3) == 62.504, "RMS")
    require(round(rms([int(s["phase_ns"]) for s in causal]) / 1e6, 3) == 3.929, "All causal RMS")
    for band in (50, 100, 150, 200):
        count = sum(abs(x) <= band for x in errors)
        yield band, count, percent(count, len(errors)), percent(count, nominal)
    for low in range(0, 501, 125):
        high = low + 125 if low < 500 else math.inf
        rows = [s for s in samples if low <= float(s["update_age_ms"]) < high]
        values = [int(s["phase_ns"]) for s in rows if s["reference_valid"] == s["map_available"] == "1"]
        invalid = sum(s["reference_valid"] == "0" for s in rows)
        expired = sum(s["reason"] == "EXPIRED" for s in rows)
        require(len(values)+invalid+expired == len(rows), "Age classification")
        label = "$[%s,%s)$" % (low, high if low < 500 else r"\infty")
        yield label, len(rows), len(values), invalid, expired, f"{rms(values):.2f}" if values else "---"


def chain_table():
    data = json.loads((ROOT / "evidence/ble-relays/2026-12-04/observations.json").read_text())
    runs = data["four_board_comparisons"]
    require(len(runs) == 6, "Chain attempt count")
    for run in runs:
        name = run["run"].removeprefix("Acquire")
        polls = run["polls"]
        left, right = run["RC3"], run["RC4"]
        if polls is None:
            reason = {"Setup assertion before measurement": "Setup",
                      "Corrected RC3 ingress did not qualify within acquisition window": "Acquisition"}
            require(left is right is None, "Incomplete attempt must have null results")
            yield name, "---", "---", "---", "---", "---", reason[run["outcome"]]
            continue
        require(left["passed_comparison"] == right["passed_comparison"], "Different comparison flags")
        yield (name, f"{run['fully_attested_polls']}/{polls}",
               f"{left['valid_ble_polls']}/{polls}", left["expiries"],
               f"{right['valid_ble_polls']}/{polls}", right["expiries"],
               "Pass" if left["passed_comparison"] else "Fail")


def eligibility_table():
    windows = read_csv(AGE / "data/pps/windows.csv")
    runs = json.loads((AGE / "endpoints.json").read_text())["runs"]
    require(len(windows) == len(runs) == 5, "Window count")
    for w, r in zip(windows, runs):
        require(w["run"] == r["run"] and r["pulses"] == 180, "Window identity or coverage")
        pairs = sum(c["n"] for k, c in r["cells"].items() if "/" not in k)
        require(pairs == r["inputs"] - 48 - r["truncated"], "Decision denominator")
        yield (w["run"], r["inputs"], percent(int(w["shadow275_us"]), int(w["other_span_us"]), 1),
               percent(int(w["live300_us"]), int(w["live_span_us"]), 1), w["live_falls"],
               pairs, r["cells"]["3"]["n"])
    for key, span, expected in [("live300_us", "live_span_us", 65.32),
                                ("shadow275_us", "other_span_us", 34.50)]:
        require(round(100*sum(int(w[key]) for w in windows)/sum(int(w[span]) for w in windows), 2)
                == expected, key)


def main():
    edition = json.loads((ROOT / "papers/editions/boundary-clocks-2026-12-22.json").read_text())
    for name, digest in edition["files"].items():
        require(hashlib.sha256((ROOT / name).read_bytes()).hexdigest() == digest, name)
    text = PAPER.read_text()
    require((V14 / "phase-availability-inline.tex").read_text() in text, "Figure transcription")
    rows = [*phase_tables(), *chain_table(), *eligibility_table()]
    for values in rows:
        line = " & ".join(map(str, values)) + r" \\"
        require(text.splitlines().count(line) == 1, "Missing or repeated row: " + line)
    print(f"PASS edition hashes, archived figure and {len(rows)} rows in four tables")
    print("Checks published selections only. No raw extraction, hardware or output qualification.")


if __name__ == "__main__":
    main()
