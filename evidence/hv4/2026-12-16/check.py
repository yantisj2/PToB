"""Reproduce the published relative phase summaries. MIT © 2026 Jonathan Yantis."""
import csv
import hashlib
import math
from pathlib import Path
from statistics import median, mean


def summarize(label, values):
    if not values:
        print(label, "no observations")
        return
    n = len(values)
    errors = sorted(map(abs, values))
    rms = math.sqrt(mean(v*v for v in values))
    print(label, n, median(values), round(rms, 1),
          errors[math.ceil(.95*n)-1], errors[math.ceil(.99*n)-1], errors[-1])


path = Path(__file__).with_name("phase.csv")
if hashlib.sha256(path.read_bytes()).hexdigest() != "7a046d777ffd2cf60e06edb4a352303b34b22abe5f45713af3f130d17a91d77f":
    raise ValueError("Unexpected phase.csv digest")
with path.open(newline="") as stream:
    rows = list(csv.DictReader(stream))
if [int(row["second"]) for row in rows] != list(range(1800)):
    raise ValueError("Expected 1,800 scheduled seconds")
print("series count median RMS abs_P95 abs_P99 abs_max (ns)")
for start, length in [(0, 1800)] + [(s, 300) for s in range(0, 1800, 300)]:
    print("seconds", start, "through", start+length-1)
    window = rows[start:start+length]
    for key in ("ht1_1_ns", "ht1_2_ns"):
        summarize(key, [int(row[key]) for row in window if row[key]])
    pairs = [(int(r["ht1_1_ns"]), int(r["ht1_2_ns"])) for r in window
             if r["ht1_1_ns"] and r["ht1_2_ns"]]
    summarize("midpoint", [(x+y)/2 for x, y in pairs])
    summarize("difference", [x-y for x, y in pairs])


handoff = path.with_name("handoff.csv")
if hashlib.sha256(handoff.read_bytes()).hexdigest() != "3ba848a3f2f7e66e9d9dec854bb248efe206b722232280498993c6b9f08bf2a1":
    raise ValueError("Unexpected handoff.csv digest")
with handoff.open(newline="") as stream:
    trace = list(csv.DictReader(stream))
tc = [r for r in trace if r["unit"] == "TC-02" and int(r["relative_us"]) >= 0]
hv = [r for r in trace if r["unit"] == "HV4-1" and int(r["relative_us"]) >= 0]
print("TC-02 first serving sample (s)", next(int(r["relative_us"])/1e6 for r in tc if r["serving"] == "1"))
print("TC-02 maximum deadline misses", max(int(r["deadline_misses"]) for r in tc))
print("HV4 first return to HOT (s)", next(int(r["relative_us"])/1e6 for r in hv if r["hot"] == "1"))
print("HV4 publication counts after TX off", sorted({int(r["publications"]) for r in hv if r["serving"] == "0"}))
