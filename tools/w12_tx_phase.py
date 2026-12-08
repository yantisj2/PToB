#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright (c) 2026 Jonathan Yantis
"""Trace W12 periodic TX on the controller clock from an offline USB console log.

Pass the authenticated parent and child phases observed for this train. An
optional T096 radio-audit JSONL file corroborates individual transmitted
packets. Its lines may be audit rows or records with the row under "data".
Controller-clock readings and inferred targets are estimates.
"""
import argparse
from collections import Counter, defaultdict
import json
from pathlib import Path
from statistics import median

HALF_SLOT_TICKS = 6_250  # 312.5 us on the 20 MHz GPTimer
FRAME = 200
FRAME_TICKS = FRAME * HALF_SLOT_TICKS
CLOCK_MODULUS = 1 << 28


def packet(row):
    sender, boot = row['publisher'].split('/')
    root, root_boot, root_epoch = row['root'].split('/')
    return (sender, boot, root, root_boot, int(root_epoch), int(row['epoch']),
            int(row['train']), int(row['pub']), int(row['event']), int(row['ch']))


def capture_key(key):
    _, boot, _, root_boot, root_epoch, peer_epoch, train, pub, event, channel = key
    return boot, root_boot, root_epoch, peer_epoch, train, pub, event, channel


def radio_keys(path, receiver=None):
    result = set()
    if path is None:
        if receiver is not None:
            raise ValueError('Selecting a receiver requires a radio audit')
        return result
    with path.open() as stream:
        for line in stream:
            entry = json.loads(line)
            row = entry.get('data', entry)
            if receiver is not None and row.get('unit', entry.get('unit')) != receiver:
                continue
            if (row.get('kind') == 2 and row.get('found')
                    and row.get('reference') == 'RAW_ADDRESS_UNCALIBRATED'):
                fields = ('peer_boot', 'root_boot', 'root_epoch', 'peer_epoch',
                          'train', 'publication', 'event', 'channel')
                result.add(tuple(row[field] for field in fields))
    return result


def half_slot(tick, lo, hi, coarse, fine):
    # Recover a nearby controller half-slot using integer arithmetic. Apply
    # the controller's 28-bit wrap before reducing to the 200-half-slot frame.
    if not (0 < lo <= hi <= lo + 400 and 0 <= coarse < CLOCK_MODULUS and 0 <= fine <= 624):
        raise ValueError('Invalid Bluetooth clock bracket')
    doubled = 2 * tick - lo - hi + 20 * fine
    count = (doubled + HALF_SLOT_TICKS) // (2 * HALF_SLOT_TICKS)
    return ((coarse + count) % CLOCK_MODULUS) % FRAME


def wrap_ticks(value):
    return (value + FRAME_TICKS // 2) % FRAME_TICKS - FRAME_TICKS // 2


def observations(log):
    estimates, endpoints = {}, {}
    with log.open('rb') as stream:
        for line in stream:
            if not line.startswith(b'W12_V12_LOG '):
                continue
            _, sep, body = line.partition(b' record=W12_G1_TX_')
            if not sep or not body.startswith((b'EST ', b'PATH ')):
                continue
            tag, *fields = body.decode('ascii').split()
            row = dict(field.split('=', 1) for field in fields if '=' in field)
            key = packet(row)
            bucket = estimates if tag == 'EST' else endpoints
            if key in bucket and bucket[key] != row:
                raise ValueError('Conflicting records for one selected packet')
            bucket[key] = row
    return estimates, endpoints


def analyze(log, radio, parent_phase, phase, boot=None, train=None, receiver=None):
    estimates, endpoints = observations(log)
    received = radio_keys(radio, receiver)
    result = defaultdict(list)
    for key, row in estimates.items():
        if (boot is not None and key[1] != boot) or (train is not None and key[6] != train):
            continue
        endpoint = endpoints.get(key)
        if endpoint is None:
            continue
        if any(row[k] != endpoint[k] for k in ('tick20', 'tx_ns')):
            raise ValueError('Endpoint and clock records disagree')
        tick, original = int(row['tick20']), int(row['original20'])
        address = int(endpoint['address20'])
        if (row['reference'] != 'PROGRAMMED_HALF_SLOT_MEAN4' or row['actual'] != '0'
                or not 0 < original <= tick <= address):
            raise ValueError('Unexpected TX reference or tick order')
        lo, hi = map(int, row['anchor20'].split('/'))
        coarse, fine = map(int, row['bt'].split('/'))
        parent_delta = (address - original) % FRAME_TICKS
        desired = (phase - parent_phase) % 4 * (FRAME_TICKS // 4)
        # Evaluate the scheduled start nearest this event delivering ADDRESS
        # at the desired parent-relative phase. Preserve the endpoint offset.
        shift = wrap_ticks(desired - parent_delta)
        current = half_slot(tick, lo, hi, coarse, fine)
        target = half_slot(tick + shift, lo, hi, coarse, fine)
        error = wrap_ticks(parent_delta - desired)
        result[key[:7]].append((current, target, error, capture_key(key) in received))
    if len(result) > 1:
        raise ValueError('Multiple train scopes. Select the boot and train for the observed phases.')
    trains = []
    for scope, rows in result.items():
        programmed, target, error, matched = zip(*rows)
        # Center circular errors on one observation before taking their median.
        center = error[0]
        angle = median(center + wrap_ticks(value - center) for value in error)
        trains.append({
            'publisher': scope[0],
            'boot': scope[1],
            'root': scope[2],
            'root_boot': scope[3],
            'root_epoch': scope[4],
            'epoch': scope[5],
            'train': scope[6],
            'paired_records': len(rows),
            'matching_rf_packets': sum(matched) if radio is not None else None,
            'programmed_half_slots': dict(Counter(programmed)),
            'nearest_requested_half_slots': dict(Counter(target)),
            'estimated_phase_error_ms': wrap_ticks(angle) / 20000,
        })
    return {
        'audit_receiver': receiver,
        'estimate_records_in_log': len(estimates),
        'endpoint_records_in_log': len(endpoints),
        'parent_phase': parent_phase,
        'phase': phase,
        'trains': trains,
    }


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('console', type=Path)
    parser.add_argument('--radio-audit', type=Path)
    parser.add_argument('--receiver', help='Count only ADDRESS captures from this unit in the audit')
    parser.add_argument('--parent-phase', required=True, type=int, choices=range(4))
    parser.add_argument('--phase', required=True, type=int, choices=range(4))
    parser.add_argument('--boot', help='publisher boot for a multi-train capture')
    parser.add_argument('--train', type=int, help='train for the selected boot')
    args = parser.parse_args()
    report = analyze(args.console, args.radio_audit, args.parent_phase, args.phase, args.boot, args.train, args.receiver)
    print(json.dumps(report, indent=2))
