# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""Score one prevalidated continuous segment. No serial or device access."""
import argparse
import csv
import json
import statistics
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent
FW = HERE.parents[2] / "firmware/t096"
HEADER = "type,tick,rx_tick,time_ns,parent_age_us,missed_before".split(",")
HZ = 16_000_000


def read(path, rate):
    previous = edge = rx_last = 0
    with open(path) as f:
        reader = csv.reader(f)
        if next(reader, []) != HEADER:
            raise ValueError("Wrong schema")
        for row in reader:
            kind, *fields = row
            tick, rx, ns, age, burst = map(int, fields)
            valid = (previous < tick < 2**63 and 0 <= ns < 2**64 and
                     0 <= age < 2**32-1 and 0 <= burst < 2**32)
            if kind == "U":
                valid &= rx_last < rx <= tick and ns > 0
                rx_last = rx
            elif kind in ("R", "X"):
                valid &= rx == age == burst == 0 and (kind == "R") == (ns > 0)
                if edge:
                    valid &= abs((tick-edge)*rate - HZ) <= HZ // 100
                edge = tick
            else:
                valid = False
            if not valid:
                raise ValueError(f"Invalid record or missing scheduled row at {reader.line_num}")
            previous = tick
            yield " ".join(row) + "\n"
    if not edge:
        raise ValueError("No reference schedule")


def score(path, hz, output):
    payload = "".join(read(path, hz))
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "fork"
        link = "-Wl,-dead_strip" if sys.platform == "darwin" else "-Wl,--gc-sections"
        subprocess.run(["cc", "-std=c11", "-O2", "-ffunction-sections", link,
                        "-I", FW/"include", HERE/"fork.c", FW/"src/rc_boundary.c",
                        "-o", exe], check=True)
        lines = subprocess.check_output([exe], input=payload, text=True).splitlines()
    if not lines:
        raise ValueError("Insufficient data after warm-up")
    groups = {}
    with open(output, "x", newline="") as f:
        writer = csv.writer(f)
        writer.writerow("tick age_us missed_before seen missing invalid apply_ns skip_ns delta_ns".split())
        for line in lines:
            tick, age, burst, seen, missing, invalid, a, b = map(int, line.split())
            band = sum(age >= v for v in (225000, 250000, 275000, 300000))
            key = f"band{band}_loss{min(burst, 2)}"
            g = groups.setdefault(key, dict(attempts=0, apply_cross=0, skip_cross=0, deltas=[]))
            g["attempts"] += 1
            bad = invalid or missing or seen != hz
            writer.writerow([tick, age, burst, seen, missing, invalid] +
                            ([""]*3 if bad else [a, b, a-b]))
            if not bad:
                g["deltas"].append(a-b)
                g["apply_cross"] += int(a >= 1000)
                g["skip_cross"] += int(b >= 1000)
    for g in groups.values():
        values = g.pop("deltas")
        g.update(complete=len(values), median_ns=statistics.median(values) if values else None)
    return dict(reference_hz=hz, groups=groups)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture")
    parser.add_argument("output")
    parser.add_argument("--hz", required=True, type=int, choices=(1, 100))
    args = parser.parse_args()
    print(json.dumps(score(args.capture, args.hz, args.output), indent=2, sort_keys=True))
