# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""Synthetic clock fixture. Never use fixture output as hardware evidence."""
import csv
import tempfile
from pathlib import Path
from score import HEADER, score, read


def check(root, hz):
    path = root / "trial.csv"
    rows = []
    for i in range(160):
        rx = 16_000_000 + i*1_000_000
        ns = rx*125//2 + (400 if i == 60 else 0)
        rows.append(("U", rx+1_100_000, rx, ns, 200000, 1))
    for i in range(12*hz):
        tick = 16_000_160 + i*16_000_000//hz
        lost = i == 8*hz
        rows.append(("X" if lost else "R", tick, 0, 0 if lost else tick*125//2, 0, 0))
    with path.open("w") as f:
        csv.writer(f).writerows([HEADER] + sorted(rows, key=lambda r: r[1]))
    result = score(path, hz, root/"scores.csv")["groups"]["band2_loss1"]
    assert result["attempts"] == 112 and 0 < result["complete"] < 112
    with (root/"scores.csv").open() as f:
        scored = list(csv.DictReader(f))
    assert any(r["delta_ns"] and int(r["delta_ns"]) > 0 for r in scored)
    assert any(r["delta_ns"] == "0" for r in scored)
    assert all(not r["delta_ns"] for r in scored if int(r["missing"]))
    with path.open("a") as f:
        f.write("R,1,0,99,0,0\n")
    try:
        list(read(path, hz))
    except ValueError:
        return
    raise AssertionError("Reordered input accepted")


for rate in (100, 1):
    with tempfile.TemporaryDirectory() as tmp:
        check(Path(tmp), rate)
print("PASS synthetic dense and PPS scoring, missing reference, ordering")

import json
from prepare import prepare

with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    capture, ages, edges, output = [root / p for p in ("pairs", "ages", "edges", "output")]
    rows = [[i, i, 16000000+i*1000000, 1000000000+i*62500000,
             17100000+i*1000000] for i in range(60)]
    page = dict(boot="test", source="test", missed=0, schema=3, result=0,
                capturing=True, records=rows)
    capture.write_text(json.dumps(page))
    ages.write_text("boot,seq,tick,parent_age_us,missed_before,scope_valid\n" +
                    "".join(f"test,{r[1]},{r[4]},200000,0,1\n" for r in rows))
    edges.write_text("boot,type,tick,time_ns\n" +
                     "".join(f"test,R,{i*16000000},{i*1000000000}\n" for i in range(1,7)))
    prepare(capture, ages, edges, output, 1)
    assert len(list(read(output, 1))) == 66
    page["missed"] = 1
    capture.write_text(json.dumps(page))
    try:
        prepare(capture, ages, edges, root/"bad", 1)
    except ValueError:
        pass
    else:
        raise AssertionError("Accepted a lost trace")
print("PASS synthetic cursor association and loss rejection")
