#!/usr/bin/env python3
"""Decode two N30 diagnostic frames from the same boot. Offline only."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
import json
from pathlib import Path
import re

REASONS = (
    "selected bank verification", "no clock bracket", "four-projection check",
    "channel selection", "unexpected estimate", "event time", "packet decode",
    "publication number", "missing snapshot", "snapshot route", "snapshot origin",
    "snapshot time", "snapshot age", "snapshot grant", "standby publication",
    "queued publication expired", "withdrawn publication", "no current map",
    "tick order", "local original age", "cumulative forwarding age",
    "before signed grant", "signed grant expired", "timing suspended",
)
MAX_COUNTER = (1 << 32) - 1


def snapshot(path):
    frame = json.loads(path.read_text())
    begin = frame["begin"]
    identity = tuple(begin[k] for k in ("factory", "source", "build", "session"))
    if not all(identity):
        raise ValueError("Incomplete device, source, build or boot identity")
    status = frame["rows"]["W12_R2_STATUS"]
    hex_counts = status["tx_refusals"]
    if not re.fullmatch(r"[0-9a-fA-F]{192}", hex_counts):
        raise ValueError("Expected 24 eight-digit refusal counters")
    bins = [int(hex_counts[i:i+8], 16) for i in range(0, len(hex_counts), 8)]
    tx = [int(n) for n in status["tx4"].split("/")]
    if len(tx) != 4 or any(n < 0 or n > MAX_COUNTER for n in tx):
        raise ValueError("Malformed tx4 counters")
    if max(bins + tx) == MAX_COUNTER:
        raise ValueError("Counter saturation prevents exact interval accounting")
    if sum(bins) != tx[1]:
        raise ValueError("Refusal counters do not reconcile with tx4")
    return identity, int(begin["request_us"]), tx + bins


def compare(before, after):
    old_id, start, old = snapshot(before)
    new_id, end, new = snapshot(after)
    if old_id != new_id or end <= start:
        raise ValueError("Expected ordered samples from the same device, image and boot")
    delta = [b - a for a, b in zip(old, new)]
    if min(delta) < 0:
        raise ValueError("A counter decreased within the interval")
    return {
        "elapsed_us": end - start, "usable": delta[0], "refused": delta[1],
        "reasons": dict(zip(REASONS, delta[4:])),
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("before", type=Path)
    parser.add_argument("after", type=Path)
    args = parser.parse_args()
    try:
        stats = compare(args.before, args.after)
    except (OSError, KeyError, TypeError, ValueError) as error:
        parser.exit(1, f"{error}\n")
    print(json.dumps(stats, indent=2))


if __name__ == "__main__":
    main()
