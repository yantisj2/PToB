"""Decode boot-scoped RC7 events without inferring service across missing records.

Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
Input is JSON lines [host_start_s, host_end_s, kind, payload]. 'cursor' holds
the last sequence before capture, 'event' the USB events response. Times in
the analysis are device uptime. Set the limit for the observed path explicitly.
"""
import argparse
import json
import time
from pathlib import Path

GAP = ('window queued aborted no_done no_address bad_crc malformed overflow '
       'capture decode parent followup original fit_wait pair map_refused '
       'permission scope timestamp_age freshness source_expired nonmonotonic '
       'publication').split()


def record(console, output, seconds, *, clock=time.monotonic):
    """Drain an already verified, exclusively owned console. One reader per port.

    This read-only helper does not select a parent, enter maintenance or
    acquire locks. The caller owns those operations and the output file.
    """
    if not 0 < seconds <= 86400:
        raise ValueError('expected a bounded capture duration')
    start = clock()
    first = console.query('events 00000000')
    cursor = first['last']
    scope = first['source'], first['boot']

    def emit(at, tag, payload):
        output.write(json.dumps([at, clock(), tag, payload]) + '\n')
        output.flush()

    emit(start, 'cursor', cursor)
    while True:
        at = clock()
        if at > start + seconds + 15:
            raise TimeoutError('timing journal did not drain')
        q = console.query(f'events {cursor:08x}')
        if (q['source'], q['boot']) != scope or q['exhausted']:
            raise ValueError('changed source, boot or exhausted journal')
        if q['found']:
            if q['sequence'] != cursor + 1 + q['missed']:
                raise ValueError('inconsistent event cursor')
            emit(at, 'event', q)
            cursor = q['sequence']
        if cursor == q['last']:
            if at >= start + seconds:
                emit(at, 'end', q)
                return
            if not q['found']:
                time.sleep(0.02)


def blockers(bits, limit):
    """Conditions visible at the reporting edge, without assigning precedence."""
    if not bits & 0x80000000:
        return ['unavailable']
    causes = []
    age = bits & 0xffffff
    if not bits & (1 << 27):
        causes.append('sync')
    if not bits & (1 << 28):
        causes.append('fit')
    if bits & (1 << 26):
        causes.append('empty_or_changed_parent')
    if age == 0xffffff:
        causes.append('no_stamp')
    else:
        if not bits & (1 << 24):
            causes.append('pll')
        if not bits & (1 << 29):
            causes.append('source')
        if age >= limit:
            causes.append('age')
    if not bits & (1 << 25):
        causes.append('window')
    return causes or ['unresolved']


def decode(q, limit):
    kind, flags, peer = q['kind'], q['result'], int(q['peer'], 16)
    detail, a, b = q['detail'], q['a'], q['b']
    if kind == 28:
        return dict(type='gate', locked=bool(detail & 8), relay=bool(b & (1 << 30)),
                    age_us=None if b & 0xffffff == 0xffffff else b & 0xffffff,
                    blockers=[] if detail & 8 else blockers(b, limit))
    if kind == 19:
        return dict(type='expiry', number=detail, since_discipline_us=a,
                    observations=[name for i, name in enumerate(GAP) if b & (1 << i)]
                    if b & (1 << 23) else None)
    if kind == 20:
        return dict(type='recovery', number=detail, discipline_gap_us=a)
    if kind == 30:
        return dict(type='snapshot', transition=flags, field=detail, value=peer, a=a, b=b)
    if kind == 43:
        if not flags & 4:
            return dict(type='unpaired', count=flags & 3, publication=detail,
                        parent_boot=q['peer'], train=a, epoch=b)
        original, lag = a >> 16, a & 65535
        rms = (flags >> 4) & 1023
        inherited = peer & 0xffffffff
        # Follow-up delay already contains original processing. Never add it twice.
        return dict(type='pair', count=flags & 3, event=flags >> 14, publication=peer >> 32,
                    followup=b, committed=bool(flags & 8), rms_ns=rms if rms < 1023 else None,
                    inherited_us=inherited, followup_us=detail,
                    original_queue_us=original if original < 65535 else None,
                    followup_queue_us=lag if lag < 65535 else None,
                    estimated_age_us=inherited + detail + lag if lag < 65535 else None)
    if kind == 44:
        fenced = bool(b & 32)
        mapped = not fenced and a != 0xffffffff
        return dict(type='tx', count=flags & 3, tick=peer, publication=detail,
                    event=b >> 16, age_us=a if mapped else None,
                    fenced=fenced,
                    active=bool(flags & 4), fresh=(flags >> 3) & 3,
                    established=bool(flags & 32), pll=bool(flags & 64) if mapped else None,
                    source_live=bool(flags & 128) if mapped else None,
                    fresh_stamp=bool(flags & 256) if mapped else None,
                    retained=bool(b & 1), phase=bool(b & 2))
    if kind == 45:
        return dict(type='usable', usable=bool(flags), age_us=a if a != 0xffffffff else None,
                    window=list(peer.to_bytes(8, 'little')), total=detail & 4095,
                    count=(detail >> 12) & 15, cursor=detail >> 16,
                    synced=bool(b & 1), fit=bool(b & 2), empty_or_changed=bool(b & 4),
                    hold_expired=bool(b & 8), permission=bool(b & 16),
                    tracking=bool(b & 32), pll=bool(b & 64))
    return None


def timeline(lines, limit):
    scope = cursor = locked = loss = None
    for line in lines:
        start, end, kind, q = json.loads(line)
        if kind == 'cursor':
            if cursor is not None:
                raise ValueError('multiple sessions')
            cursor = q
            continue
        if kind not in ('event', 'end'):
            continue
        key = q['source'], q['boot']
        if scope is not None and key != scope:
            raise ValueError('boot or source changed')
        scope = key
        if q['exhausted'] or cursor is None:
            raise ValueError('exhausted journal or missing initial cursor')
        if kind == 'end':
            if cursor != q['last']:
                raise ValueError('undrained tail')
            continue
        missed = q['sequence'] - cursor - 1
        if missed < 0 or missed != q['missed']:
            raise ValueError('cursor discontinuity')
        cursor = q['sequence']
        stamp = dict(ms=q['ms'], sequence=cursor, boot=key[1], source=key[0])
        if missed:
            yield dict(stamp, type='gap', missed=missed)
            locked = loss = None
        d = decode(q, limit)
        if d is None:
            continue
        if d['type'] == 'gate':
            if locked is True and not d['locked']:
                loss = q['ms']
                d['fall'] = True
            if d['locked'] and loss is not None:
                d['loss_ms'] = q['ms'] - loss
                loss = None
            locked = d['locked']
        yield dict(stamp, **d)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture', type=Path)
    parser.add_argument('--limit-us', required=True, type=int, choices=(250000, 300000, 375000))
    args = parser.parse_args()
    with args.capture.open() as stream:
        for row in timeline(stream, args.limit_us):
            print(json.dumps(row, separators=(',', ':')))
