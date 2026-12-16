#!/usr/bin/env python3
"""Capture a bounded GPIO PPS window on the standalone GNSS Pi. MIT."""

import argparse
from datetime import datetime, timezone
import hashlib
import json
import os
from pathlib import Path
import time

from gnss_status import GnssStatus, pps_device
from pps_capture import analyse


def boottime():
    return time.clock_gettime(time.CLOCK_BOOTTIME)


def capture(seconds):
    start = boottime()
    record = dict(schema=1, source='Hacker Gadgets UART UTC and GPIO6 PPS',
                  start_boottime_s=start, requested_seconds=seconds, poll_s=0.05,
                  observer_source_sha256=hashlib.sha256(Path(__file__).read_bytes()).hexdigest(),
                  edges=[], status=[], errors=[])
    next_status = start
    last = None
    status = GnssStatus()
    try:
        assertion = pps_device() / 'assert'
        while (now := boottime()) < start + seconds:
            value = assertion.read_text().strip()
            if value != last:
                record['edges'].append(dict(boottime_s=boottime(), assertion=value, seed=last is None))
                last = value
            if now >= next_status:
                reason = status.reason()
                record['status'].append(dict(boottime_s=boottime(), eligible=reason is None,
                                             context=status.device, reason=reason))
                next_status += max(1, int(now - next_status) + 1)
            time.sleep(record['poll_s'])
    except (OSError, ValueError, KeyboardInterrupt) as error:
        record['error'] = str(error) or type(error).__name__
    record['end_boottime_s'] = boottime()
    return record


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--seconds', type=int, default=600)
    parser.add_argument('--out', type=Path, required=True)
    args = parser.parse_args()
    if not 1 <= args.seconds <= 3600:
        parser.error('choose a capture duration of 1–3600 seconds')
    os.umask(0o077)
    if args.out.exists():
        parser.error('choose a new output path')
    record = capture(args.seconds)
    result = dict(raw=record, analysis=analyse(record), attribution='Jonathan Yantis',
                  observation_license='CC BY 4.0', created_utc=datetime.now(timezone.utc).isoformat())
    with args.out.open('x') as file:
        json.dump(result, file, indent=2, allow_nan=False)
        file.write('\n')
    print(f'Wrote {args.out} with {result["analysis"]["all_new_edge_phase"]["n"]} new assertions')
    return bool(record.get('error'))


if __name__ == '__main__':
    raise SystemExit(main())
