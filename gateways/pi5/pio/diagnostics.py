"""Streaming shadow diagnostics. All times are observations, never clock controls.

Copyright (c) 2026 Jonathan Yantis. MIT.
"""
from collections import Counter
from .capture import Parser
from .program import CYCLE_NS

NS = 1_000_000_000


class Diagnostics:
    """Advance using source raw time (including heartbeats during silence)."""
    version = 'rapid-1'

    def __init__(self):
        self.parser = Parser(keep=False)
        self.count = Counter()
        self.start = self.last_edge = self.last_mark = None
        self.last = {}
        self.active = {}
        self.incidents = []
        self.now = 0
        self.done = False

    def flag(self, kind, bad):
        if bad and kind not in self.active:
            row = dict(kind=kind, opened=self.now, closed=None, samples=0)
            self.incidents.append(row)
            self.active[kind] = row
        if bad:
            self.active[kind]['samples'] += 1
        elif kind in self.active:
            self.active.pop(kind)['closed'] = self.now

    def advance(self, now):
        self.now = max(self.now, now)
        if self.done or self.start is None:
            return
        for name in ('edge', 'kpps', 'mark'):
            self.flag(name + ' overdue', self.now - self.last[name] >= 1_650_000_000)

    def feed(self, line):
        parsed = self.parser.feed(line)
        if not parsed:
            return
        k, r = parsed
        when = next((r[f] for f in ('raw_ns','raw1','raw_timeout','enable_raw1_ns','stopped_raw_ns') if f in r), self.now)
        self.advance(when)
        if k == 'kpps' and r['seed']:
            return parsed
        self.count[k] += 1
        if k == 'start':
            self.start = when
            self.last = dict.fromkeys(('edge','kpps','mark'), when)
        if k in self.last:
            self.last[k] = when
            self.flag(k + ' overdue', False)
        if k == 'edge':
            prev = self.last_edge
            if prev and prev['cycle'] is not None and r['cycle'] is not None and prev['segment'] == r['segment']:
                delta = (r['cycle'] - prev['cycle']) * CYCLE_NS
                self.count['missing'] += max(0, round(delta / NS)-1)
                self.flag('pulse interval', abs(delta-NS) > 1_000_000)
            self.last_edge = r
        elif k == 'mark':
            self.flag('marker timeout', False)
            if 'phc0' in r:
                a,p,b = (r['phc'+suffix] for suffix in '0p1')
                bad = any(v[3] for v in (a,p,b)) or not (
                    a[0] <= a[2] <= r['raw0'] <= r['rawp'] <= p[0] <= p[2] <= r['raw1'] <= b[0] <= b[2]
                    and 0 < a[1] <= p[1] <= b[1])
                self.flag('PHC read',bad)
                prev = self.last_mark
                step = not bad and prev is not None and abs(a[1]-prev[1]-(a[0]-prev[0])) > 1_000_000
                self.flag('PHC step candidate',step)
                self.last_mark = None if bad else b
                if not bad:
                    self.count['bracketed'] += 1
            self.flag('counter segment changed',r['segment'] != self.count['segment'])
            self.count['segment'] = r['segment']
        elif k == 'miss':
            self.flag('marker timeout', True)
        elif k == 'status':
            self.flag('ineligible',not r.get('eligible'))
        elif k == 'end':
            self.done = True
        return parsed

    def summary(self):
        return dict(schema=self.version, counts=dict(self.count), complete=self.done,
                    issues=self.parser.out['counts']['issues'], incidents=self.incidents)


def context(row, first, last):
    start, end = row['opened'] - 60*NS, row['closed']
    stop = last if end is None else end + 30*NS
    return dict(start=max(first,start), stop=min(last,stop), clipped_before=start<first,
                clipped_after=end is None or stop>last)
