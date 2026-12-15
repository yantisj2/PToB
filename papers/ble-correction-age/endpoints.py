# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""Reproduce PPS endpoint contrasts and count possible future delay trials."""
import csv
import json
import statistics
import tempfile
from pathlib import Path
from pilot.score import HZ, score

DATA = Path(__file__).resolve().parent / "data/pps"


def window(meta, tmp):
    name = meta["run"]
    end = int(meta["end_tick"])
    with (DATA / (name + ".csv")).open() as f:
        events = list(csv.DictReader(f))
    updates = [r for r in events if r["type"] == "U"]
    pulses = [r for r in events if r["type"] == "R"
              and end - 180 * HZ <= int(r["tick"]) < end]
    if len(pulses) != 180 or any(r["type"] == "X" for r in events):
        raise ValueError("Incomplete PPS window")
    raw = tmp / (name + ".csv")
    score(DATA / (name + ".csv"), 1, raw)
    with raw.open() as f:
        decisions = list(csv.DictReader(f))
    if len(decisions) != len(updates) - 48:
        raise ValueError("Replay count changed")
    cells = {}
    truncated = 0
    late = []
    for row in decisions:
        if int(row["tick"]) + HZ >= end:
            truncated += 1
            continue
        if not row["delta_ns"]:
            raise ValueError("Incomplete decision inside the scored interval")
        age = int(row["age_us"])
        band = sum(age >= v for v in (225000, 250000, 275000, 300000))
        if band == 3:
            late.append(age)
        loss = ["0", "1", "2+", "unknown"][int(row["missed_before"])]
        for key in (str(band), f"{band}/{loss}"):
            cells.setdefault(key, []).append(row)
    summary = {}
    for key, rows in sorted(cells.items()):
        summary[key] = dict(n=len(rows),
                            median_ns=statistics.median(int(r["delta_ns"]) for r in rows),
                            apply_cross=sum(int(r["apply_ns"]) >= 1000 for r in rows),
                            skip_cross=sum(int(r["skip_ns"]) >= 1000 for r in rows))
    # Scheduling feasibility only. No delayed measurement enters the results.
    opportunities = {}
    common = None
    for target in range(277500, 300000, 5000):
        slots = set()
        for r, nxt in zip(updates[48:], updates[49:]):
            when = int(r["rx_tick"]) + 16 * (target - int(r["parent_age_us"]))
            if int(r["tick"]) <= when < int(nxt["tick"]) and when + HZ < end:
                slots.add(int(r["tick"]))
        opportunities[target] = len(slots)
        common = slots if common is None else common & slots
    # Entire earliest-to-latest one-second horizons must be disjoint.
    ready = 0
    spaced = 0
    for r in updates:
        if int(r["tick"]) in common:
            origin = int(r["rx_tick"]) - 16 * int(r["parent_age_us"])
            if origin + 277500 * 16 >= ready:
                spaced += 1
                ready = origin + 297500 * 16 + HZ
    shifts = {}
    for shift in (-100, 100):
        shifted = tmp / f"{name}-{shift}.csv"
        out = tmp / f"{name}-{shift}-decisions.csv"
        with shifted.open("w", newline="") as f:
            writer = csv.DictWriter(f, fieldnames=events[0].keys())
            writer.writeheader()
            for r in events:
                writer.writerow(dict(r, time_ns=int(r["time_ns"]) + shift) if r["type"] == "R" else r)
        score(shifted, 1, out)
        with out.open() as f:
            vals = [int(r["delta_ns"]) for r in csv.DictReader(f)
                    if int(r["tick"]) + HZ < end and 275000 <= int(r["age_us"]) < 300000]
        shifts[shift] = statistics.median(vals) if vals else None
    return dict(run=name, inputs=len(updates), pulses=len(pulses), truncated=truncated,
                cells=summary, late_us=late, late_sensitivity_ns=shifts,
                nominal_opportunities=opportunities, spaced_common=spaced)


def analyze():
    with (DATA / "windows.csv").open() as f:
        meta = list(csv.DictReader(f))
    if [r["run"] for r in meta] != list("12345"):
        raise ValueError("Unexpected cohort")
    with tempfile.TemporaryDirectory() as tmp:
        runs = [window(m, Path(tmp)) for m in meta]
    def total(key):
        return sum(int(r[key]) for r in meta)
    gates = {limit: 100 * total(key) / total(span) for limit, key, span in (
        ("250", "shadow250_us", "live_span_us"), ("275", "shadow275_us", "other_span_us"),
        ("300", "live300_us", "live_span_us"))}
    return dict(gate_percent=gates, fit_checks=total("fit_checks"), runs=runs)


if __name__ == "__main__":
    print(json.dumps(analyze(), indent=2))
