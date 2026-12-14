# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""Recompute the draft tables from the selected observations with a C11 compiler."""
import csv
import json
import math
import statistics
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
FW = HERE.parents[1] / "firmware/t096"


def read(name, run):
    with (HERE / "data" / (name + ".csv")).open() as f:
        return [[int(x) for x in row[1:]] for row in csv.reader(f) if row[0] == run]


def gates(run):
    rows = read("gates", run)
    output = {}
    closed = []
    for page in (275, 300):
        start, stop = sorted(r[1:] for r in rows if r[0] == page)
        if start[0] != 0 or stop[0] != 1 or start[1:3] != stop[1:3]:
            raise ValueError("Changed policy or missing endpoint")
        span, live, control, falls, trial_falls, skip = [
            b - a for a, b in zip(start[3:], stop[3:])]
        if skip or not 0 <= live <= span or not 0 <= control <= span:
            raise ValueError("Incomplete window")
        closed.append(span - live)
        output[page] = [span, start[1], round(100 * live / span, 4), falls,
                        start[2], round(100 * control / span, 4), trial_falls]
    if run == "C" and closed[0] != closed[1]:
        raise ValueError("Inconsistent live closure in C")
    output["live_closed_us_by_page"] = closed
    return output


def replay(run, exe):
    rows = read("observations", run)
    payload = "".join(f"{x} {y} {z}\n" for x, y, z in rows)
    lines = subprocess.check_output([exe], input=payload, text=True).splitlines()
    maps = set()
    early, late = {}, {}
    for line in lines:
        kind, key, *rest = line.split()
        if kind == "M":
            maps.add(key)
            continue
        t, error = map(int, rest)
        for lo, hi, values in [(230000, 260000, early), (285000, 315000, late)]:
            if lo <= t < hi:
                if key in values or key not in maps:
                    raise ValueError("Ambiguous commit")
                values[key] = error
    ids = sorted(early.keys() & late.keys())
    delta = [abs(late[i]) - abs(early[i]) for i in ids]

    def rms(values):
        return round(math.sqrt(statistics.mean(x*x for x in values)), 2)

    return dict(records=len(rows), continuous=len(maps), both=len(ids),
                early_only=len(early)-len(ids), late_only=len(late)-len(ids),
                neither=len(maps - early.keys() - late.keys()),
                all_rms=[rms(v.values()) for v in (early, late)],
                paired_rms=[rms([v[i] for i in ids]) for v in (early, late)],
                paired_max=[max(abs(v[i]) for i in ids) for v in (early, late)],
                median_change_in_absolute_error=statistics.median(delta),
                improved=sum(x < 0 for x in delta), tied=delta.count(0),
                worsened=sum(x > 0 for x in delta))


if __name__ == "__main__":
    link = "-Wl,-dead_strip" if sys.platform == "darwin" else "-Wl,--gc-sections"
    with tempfile.TemporaryDirectory() as tmp:
        binary = Path(tmp) / "replay"
        subprocess.run(["cc", "-O2", "-std=c11", "-ffunction-sections", link,
                        "-I", FW / "include", HERE / "replay.c",
                        FW / "src/rc_boundary.c", "-o", binary], check=True)
        print(json.dumps({r: dict(gates=gates(r), phase=replay(r, binary))
                          for r in "ABC"}, indent=2))
