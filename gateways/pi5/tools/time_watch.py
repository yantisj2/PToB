#!/usr/bin/env python3
"""Record chrony time-source faults on the gateway. Copyright (c) 2026 Jonathan Yantis. MIT.

Read-only: polls chronyc and the chrony journal, never changes a clock or a
source. Writes one JSON line when the set of fault conditions changes (with the
full chronyc text, so the moment can be examined later) and a short heartbeat
otherwise. A condition is an observation to investigate, not a measurement of
accuracy.

usage: time_watch.py [--dir /var/lib/ptob-time-watch] [--interval 30]
       time_watch.py --report [--dir ...]     print events, newest last
"""
import argparse
import json
from pathlib import Path
import re
import subprocess
import time

QUERIES = {'sources': ['chronyc', '-c', '-n', 'sources'], 'ntpdata': ['chronyc', '-n', 'ntpdata'],
           'tracking': ['chronyc', '-c', '-n', 'tracking'], 'selectdata': ['chronyc', '-n', 'selectdata']}
JOURNAL = re.compile(r"System clock wrong|exceeds the allowed maximum|falseticker|Can't synchronise|"
                     r"System clock was stepped|Selected source|chronyd .* starting|chronyd exiting")
DISAGREE_S = 0.1          # an NTP source this far from the system clock
HEARTBEAT_S = 600
ROTATE_BYTES = 20_000_000


def command(argv, timeout=10):
    try:
        p = subprocess.run(argv, capture_output=True, text=True, timeout=timeout)
        return p.stdout if p.returncode == 0 else ''
    except (OSError, subprocess.TimeoutExpired):
        return ''


def parse_ntpdata(text):
    """One dict per NTP source from `chronyc ntpdata` blocks."""
    out = []
    for block in re.split(r'\n\s*\n', text.strip()):
        fields = dict((k.strip(), v.strip()) for k, v in (l.split(':', 1) for l in block.splitlines() if ':' in l))
        if 'Remote address' not in fields:
            continue
        number = lambda key: float(fields.get(key, '0').split()[0] or 0)
        offset = number('Offset')
        out.append(dict(address=fields['Remote address'].split()[0], stratum=int(number('Stratum')),
                        refid=fields.get('Reference ID', '').split()[0] if fields.get('Reference ID') else '',
                        reftime=fields.get('Reference time', ''), root_delay=number('Root delay'),
                        offset=offset, authenticated=fields.get('Authenticated') == 'Yes',
                        valid=int(number('Total valid RX'))))
    return out


def conditions(sources_csv, ntp):
    """Fault conditions from one poll. `ntp` is parse_ntpdata output."""
    found = {}
    rows = [l.split(',') for l in sources_csv.splitlines() if l.count(',') >= 9]
    reach = {r[2]: int(r[5], 8) for r in rows}
    selected = [r[2] for r in rows if r[1] == '*']
    if not rows:
        found['chrony_unreadable'] = 'chronyc returned no sources'
    elif selected != ['PTOB']:
        found['pps_not_selected'] = 'selected: %s' % (selected or 'none')
    live = [s for s in ntp if reach.get(s['address'], 0) and s['stratum'] > 0]
    # Unrelated servers do not share an upstream identity; one clock answering
    # for all of them does. Stratum 1 is skipped: its root delay is zero.
    groups = {}
    for s in live:
        if s['stratum'] >= 2 and s['root_delay'] > 0:
            groups.setdefault((s['stratum'], s['refid'], s['reftime'], s['root_delay']), []).append(s['address'])
    shared = [sorted(v) for v in groups.values() if len(v) >= 2]
    if shared:
        found['shared_identity'] = 'same stratum, reference and root delay: %s' % shared
    far = {s['address']: s['offset'] for s in live if abs(s['offset']) > DISAGREE_S}
    if far:
        found['source_disagrees'] = 'offset beyond %.1f s: %s' % (DISAGREE_S, far)
    authenticated = [s['address'] for s in live if s['authenticated']]
    if rows and len(authenticated) < 2:
        found['few_authenticated'] = '%d authenticated sources reachable' % len(authenticated)
    return found


def journal(cursor):
    text = command(['journalctl', '-u', 'chrony', '--no-pager', '-o', 'short-iso', '--cursor-file', str(cursor)])
    return [l for l in text.splitlines() if JOURNAL.search(l)]


def append(path, record):
    if path.exists() and path.stat().st_size > ROTATE_BYTES:
        path.replace(path.with_suffix('.jsonl.1'))
    with path.open('a') as f:
        f.write(json.dumps(record, separators=(',', ':')) + '\n')


def report(directory):
    for name in ('events.jsonl.1', 'events.jsonl'):
        p = directory / name
        for line in p.read_text().splitlines() if p.exists() else []:
            r = json.loads(line)
            if r['kind'] != 'heartbeat':
                print(r['utc'], r['kind'], json.dumps(r['conditions'] if 'conditions' in r else r['lines'], indent=1))
    last = directory / 'last.json'
    print('last poll:', last.read_text() if last.exists() else 'none')


def main():
    p = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    p.add_argument('--dir', type=Path, default=Path('/var/lib/ptob-time-watch'))
    p.add_argument('--interval', type=float, default=30)
    p.add_argument('--report', action='store_true')
    a = p.parse_args()
    if a.report:
        return report(a.dir)
    a.dir.mkdir(parents=True, exist_ok=True)
    events = a.dir / 'events.jsonl'
    previous = None
    heartbeat = 0
    while True:
        raw = {k: command(v) for k, v in QUERIES.items()}
        now = time.time()
        utc = time.strftime('%Y-%m-%dT%H:%M:%SZ', time.gmtime(now))
        found = conditions(raw['sources'], parse_ntpdata(raw['ntpdata']))
        lines = journal(a.dir / 'journal.cursor')
        if lines:
            append(events, dict(utc=utc, kind='journal', lines=lines))
        if previous is None or set(found) != set(previous):
            append(events, dict(utc=utc, kind='start' if previous is None else 'change', conditions=found, raw=raw))
            heartbeat = now
        elif now - heartbeat >= HEARTBEAT_S:
            append(events, dict(utc=utc, kind='heartbeat', conditions=found, tracking=raw['tracking'].strip()))
            heartbeat = now
        (a.dir / 'last.json').write_text(json.dumps(dict(utc=utc, conditions=found)))
        previous = found
        time.sleep(a.interval)


if __name__ == '__main__':
    main()
