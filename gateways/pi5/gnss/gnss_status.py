"""Read the bound GPIO PPS and GPS-selected chrony state. MIT."""

import csv
from pathlib import Path
import re
import subprocess
import time

from pps_capture import timestamp

MAX_GPPS_SAMPLE_AGE_S = 8  # Two four-second report periods, including filter timestamp age.
MAX_NMEA_SAMPLE_AGE_S = 3

def pps_device():
    dev = Path('/dev/pps-gnss').resolve(strict=True)
    base = Path('/sys/class/pps') / dev.name
    if not re.fullmatch(r'ptob-gnss-pps\.-?[0-9]+', (base / 'name').read_text().strip()):
        raise ValueError('wrong GNSS PPS device')
    return base


def chrony_reason(report):
    rows = list(csv.reader(report.splitlines()))
    tracking = [row for row in rows if len(row) == 14]
    if (len(tracking) != 1 or tracking[0][0] != '47505053' or
            tracking[0][2] != '1' or tracking[0][-1] != 'Normal'):
        return 'chrony is not tracking GPPS with normal leap status'
    sources = {row[2]: row for row in rows if len(row) == 10 and row[0] == '#'}
    # Reach is an eight-poll history. LastRx is the age of the most recent
    # accepted observation, which can still be fresh after an empty poll.
    def recent(row, max_age):
        return row and 0 < int(row[5], 8) <= 0o377 and 0 <= int(row[6]) <= max_age

    pps = sources.get('GPPS')
    if not recent(pps, MAX_GPPS_SAMPLE_AGE_S) or pps[1] != '*':
        return 'chrony lacks a fresh selected GPPS sample'
    if not recent(sources.get('NMEA'), MAX_NMEA_SAMPLE_AGE_S):
        return 'chrony lacks fresh GNSS UTC seconds'
    return None


class GnssStatus:
    def __init__(self):
        self.device = None
        self.checked_at = float('-inf')
        self.chrony_reason = 'chrony unavailable'

    def reason(self):
        try:
            base = pps_device()
            previous = self.device
            self.device = (base.name, str(base.resolve()))
            if previous != self.device:
                self.checked_at = float('-inf')
            edge, seq = timestamp((base / 'assert').read_text().strip())
            if not seq or not 0 <= time.time_ns() - edge < 1_750_000_000:
                return 'GNSS kernel PPS assertion missing or stale'
        except (OSError, ValueError, ArithmeticError):
            self.device = None
            return 'GNSS kernel PPS unavailable'

        now = time.clock_gettime(time.CLOCK_BOOTTIME)
        if now - self.checked_at >= 1:
            self.checked_at = now
            try:
                report = subprocess.check_output(
                    ['/usr/bin/chronyc', '-n', '-c', '-m', 'sources', 'tracking'],
                    text=True, timeout=0.45, stderr=subprocess.DEVNULL)
                self.chrony_reason = chrony_reason(report)
            except (OSError, subprocess.SubprocessError, ValueError):
                self.chrony_reason = 'chrony status unavailable'
        return self.chrony_reason
