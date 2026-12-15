# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""Check the reviewed edition without accessing devices or private data."""
import hashlib
import json
from pathlib import Path
import subprocess
import sys

root = Path(__file__).resolve().parent
edition = json.loads((root / "edition.json").read_text())
for name, digest in edition["files"].items():
    if hashlib.sha256((root / name).read_bytes()).hexdigest() != digest:
        raise SystemExit("Changed file: " + name)
actual = json.loads(subprocess.check_output([sys.executable, root / "analyze.py"]))
if actual != json.loads((root / "results.json").read_text()):
    raise SystemExit("Numerical replay changed")
print("PASS edition hashes and gate / phase replay")
endpoints = json.loads(subprocess.check_output([sys.executable, "-B", root / "endpoints.py"]))
if endpoints != json.loads((root / "endpoints.json").read_text()):
    raise SystemExit("Paired PPS replay or follow-up feasibility counts changed")
print("PASS five PPS windows, decision cells, sensitivity and planning counts")
delay = json.loads(subprocess.check_output([sys.executable, "-B", root / "pilot/delay.py"]))
if delay != json.loads((root / "delay.json").read_text()):
    raise SystemExit("Radio denominators or controlled delay comparison changed")
print("PASS delivery counts, accepted delays, zero-delay controls and five-way replay")
