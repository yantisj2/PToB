# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""Reproduce the five-way estimator comparison and the transport denominators."""
import csv
import json
import math
import statistics
import subprocess
import sys
import tempfile
from collections import Counter
from pathlib import Path

from score import FW, HERE, HZ, read, score

DATA = HERE.parent / "data/pps"


def delivery():
    total = Counter()
    with (DATA / "delivery.csv").open() as f:
        for row in csv.DictReader(f):
            counts = Counter({k: int(v) for k, v in row.items() if k not in ("run", "tx_stream_sha256")})
            if counts["tx"] != sum(counts[k] for k in ("good", "crc", "no_done", "unknown_rx")):
                raise ValueError("Radio denominator mismatch")
            if counts["good"] != sum(counts[k] for k in
                    ("ref_received", "no_ref", "ref_lost", "unclear_refs", "unknown_ref_rx")):
                raise ValueError("Follow-up denominator mismatch")
            total.update(counts)
    return total


def compare(exe, meta):
    path = DATA / (meta["run"] + ".csv")
    stream = "".join(read(path, 1))
    with path.open() as f:
        waits = sorted((int(r["tick"]) - int(r["rx_tick"])) / 16000
                       for r in csv.DictReader(f) if r["type"] == "U")
    end = int(meta["end_tick"])

    def replay(mode):
        output = subprocess.check_output([exe, str(end), str(mode)], input=stream, text=True)
        return [line.split() for line in output.splitlines()]

    baseline = exe.parent / (meta["run"] + ".csv")
    score(path, 1, baseline)
    with baseline.open() as f:
        original = list(csv.DictReader(f))
    zero, delayed = replay(1), replay(0)
    if len(original) != len(zero) or len(zero) != len(delayed):
        raise ValueError("Different candidate counts")
    checked = 0
    counts, loss = Counter(), Counter()
    ready = 0
    kept = []
    for ref, z, row in zip(original, zero, delayed):
        if row[:3] != z[:3] or z[:3] != [ref[k] for k in ("tick", "missed_before", "age_us")]:
            raise ValueError("Input mismatch")
        if int(z[0]) + HZ < end:
            if (z[3] != "ok" or z[0] != z[9] or z[2] != z[10] or z[8] != z[12] or
                    abs(int(z[7])) != int(ref["skip_ns"]) or abs(int(z[12])) != int(ref["apply_ns"])):
                raise ValueError("Zero-delay replay mismatch")
            checked += 1
        if row[3] != "ok":
            counts[row[3]] += 1
            continue
        pulse, nxt, intervening, skip, prompt, *values = map(int, row[4:])
        first, last = values[0], values[-4]
        if not (int(row[0]) <= first < last < pulse <= first + HZ and (not nxt or nxt > last)):
            raise ValueError("Invalid delayed timing")
        if values[-2] >= 300000:
            counts["prior_stale"] += 1
        elif first < ready:
            counts["overlap"] += 1
        else:
            ready = last + HZ
            counts["retained"] += 1
            loss[row[1]] += 1
            kept.append((intervening, skip, prompt, *values[3::4]))
    return dict(window=meta["run"], checked=checked, screen=counts, loss=loss,
                median_wait_ms=statistics.median(waits),
                p95_wait_ms=waits[math.ceil(.95*len(waits))-1]), kept


def contrast(rows, shift=0):
    direct = [abs(r[-1]-shift) - abs(r[3]-shift) for r in rows]
    return dict(n=len(rows), median_ns=statistics.median(direct),
                p95_abs_change_ns=sorted(map(abs, direct))[math.ceil(.95*len(rows))-1],
                better=sum(d < 0 for d in direct), ties=direct.count(0),
                worse=sum(d > 0 for d in direct))


def main():
    windows, pooled = [], []
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "delay"
        link = "-Wl,-dead_strip" if sys.platform == "darwin" else "-Wl,--gc-sections"
        subprocess.run(["cc", "-std=c11", "-O2", "-ffunction-sections", link,
                        "-I", FW/"include", HERE/"delay.c", FW/"src/rc_boundary.c",
                        "-o", exe], check=True)
        with (DATA / "windows.csv").open() as f:
            for meta in csv.DictReader(f):
                info, kept = compare(exe, meta)
                info["last_minus_first"] = contrast(kept)
                windows.append(info)
                pooled.extend(kept)
    return dict(delivery=delivery(), windows=windows,
                pooled={str(s): contrast(pooled, s) for s in (0, -100, 100)},
                no_intervening=contrast([r for r in pooled if r[0] == 0]))


if __name__ == "__main__":
    print(json.dumps(main(), indent=2))
