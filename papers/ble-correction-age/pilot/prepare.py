# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""Join one raw holdover cursor stream to reviewed per-event and reference exports."""
import argparse
import csv
import json
from pathlib import Path
from score import HEADER, read


def prepare(pairs, metadata, reference, output, hz):
    events = []
    context = None
    last = None
    with open(metadata) as f:
        records = list(csv.DictReader(f))
    with open(pairs) as f:
        for line in f:
            page = json.loads(line)
            scope = page["source"], page["boot"]
            if context is None:
                context = scope
            if (scope != context or page["schema"] != 3 or page["result"] or
                    page["missed"] or not page["capturing"]):
                raise ValueError("Discontinuous capture")
            for entry in page["records"]:
                _, seq, rx, ns, tick = entry[:5]
                if last is not None and seq != last + 1:
                    raise ValueError("Pair gap")
                last = seq
                row = records[len(events)]
                if (row["boot"] != scope[1] or int(row["seq"]) != seq or
                        int(row["tick"]) != tick or row["scope_valid"] != "1"):
                    raise ValueError("Missing or ambiguous age association")
                events.append(("U", tick, rx, ns, int(row["parent_age_us"]),
                               int(row["missed_before"])))
    if len(events) != len(records) or len(events) <= 48:
        raise ValueError("Unmatched rows or no decisions")
    with open(reference) as f:
        refs = []
        for row in csv.DictReader(f):
            if row["boot"] != context[1] or row["type"] not in ("X", "R"):
                raise ValueError("Wrong reference stream")
            refs.append((row["type"], int(row["tick"]), 0, int(row["time_ns"]), 0, 0))
    if not refs or refs[0][1] > events[48][1] or refs[-1][1] < events[-1][1]:
        raise ValueError("Reference schedule does not bracket scored inputs")
    events.extend(refs)
    with Path(output).open("x", newline="") as f:
        csv.writer(f).writerows([HEADER] + sorted(events, key=lambda e: e[1]))
    list(read(output, hz))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("pairs", "metadata", "reference", "output"):
        parser.add_argument(name)
    parser.add_argument("--hz", type=int, required=True, choices=(100, 1))
    prepare(**vars(parser.parse_args()))
