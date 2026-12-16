#!/usr/bin/env python3
"""Offline T096 BLE phase at captured GNSS edges. Copyright 2026 Jonathan Yantis. MIT."""
import argparse
from collections import Counter
import json
import math
from pathlib import Path
import re


def identity(value):
    return isinstance(value,str) and re.fullmatch('[a-f0-9]{16}', value) and int(value,16)


def summarize(rows, root, root_boot, start):
    """Use a fresh starting edge cursor and preserve the full observed denominator."""
    if not identity(root) or not identity(root_boot) or type(start) != int or start < 0:
        raise ValueError('Require the observed transmitting root, boot and initial cursor')
    cursor = high = start
    observer = None
    groups = {}
    projections = {}
    reject = Counter()
    records = polls = 0
    for row in rows:
        if not row.get('op','').startswith('shadow '):
            continue
        r = row.get('payload',row.get('r'))
        if not isinstance(r,dict) or r['schema'] != 2 or r['result'] != 0:
            raise ValueError('Bad shadow reply')
        binding = r['silicon'],r['boot'],r['source']
        if not all(identity(k) for k in binding[:2]) or binding[0]==root or not re.fullmatch('[0-9a-f]{64}',binding[2]):
            raise ValueError('Cannot use a self comparison or invalid observer')
        if observer is not None and observer != binding:
            raise ValueError('Observer changed')
        observer = binding
        polls += 1
        if type(r['edges']) != int or r['edges'] < high:
            raise ValueError('Edge counter regressed')
        high = r['edges']
        if r['found'] is False:
            continue
        seq = r['sequence']
        if r['found'] is not True or type(seq) != int or seq <= cursor or seq > high:
            raise ValueError('Unexpected cursor order')
        records += 1
        cursor = seq
        if r['enabled'] is not True:
            reject['disabled'] += 1
        elif r['reason'] != 0 or r['map_valid'] is not True:
            reject['invalid_map'] += 1
        elif r['input'] not in ('BLE','BLE_LOCAL_HOLD'):
            reject['other_input_or_hold'] += 1
        elif (r['root'],r['root_boot']) != (root,root_boot):
            reject['other_source'] += 1
        elif not all(r[k] is True for k in ('reference_seen','reference_pps','reference_fix')):
            reject['missing_reference'] += 1
        elif not identity(r['parent']) or not identity(r['parent_boot']) or not r['edge_epoch']:
            reject['incomplete_path'] += 1
        elif type(r['phase_ns']) != int or not -500000000 <= r['phase_ns'] < 500000000:
            reject['invalid_phase'] += 1
        else:
            key=tuple(r[k] for k in ('edge_epoch','root_epoch','parent','parent_boot','parent_epoch','train','applied_phase_correction_ns'))
            if r['input'] == 'BLE_LOCAL_HOLD':
                # A trained local estimate can be republished on each correction.
                # Keep every such record outside the live BLE population.
                reject['other_input_or_hold'] += 1
                projections.setdefault(key,[]).append(r)
            else:
                groups.setdefault(key,[]).append(r['phase_ns'])
    populations = []
    for k,a in groups.items():
        mag=sorted(map(abs,a))
        populations.append(dict(edge_epoch=k[0],root_epoch=k[1],parent=k[2],parent_boot=k[3],
                                parent_epoch=k[4],train=k[5],applied_phase_correction_ns=k[6],
                                n=len(a),mean_ns=sum(a)/len(a),rms_ns=math.sqrt(sum(x*x for x in a)/len(a)),
                                p95_abs_ns=mag[math.ceil(.95*len(a))-1],peak_abs_ns=mag[-1]))
    projected = []
    for k,rows in projections.items():
        phases = [r['phase_ns'] for r in rows]
        ages = [(r['edge_tick']-r['discipline_tick'])/16000 for r in rows
                if type(r.get('edge_tick')) is int and type(r.get('discipline_tick')) is int
                and 0 < r['discipline_tick'] <= r['edge_tick']]
        pairs = [(a,b) for a,b in zip(rows,rows[1:]) if b['sequence']==a['sequence']+1
                 and all(type(v.get('accepted')) is int for v in (a,b))]
        projected.append(dict(edge_epoch=k[0],root_epoch=k[1],parent=k[2],parent_boot=k[3],
                              parent_epoch=k[4],train=k[5],applied_phase_correction_ns=k[6],
                              n=len(rows),mean_ns=sum(phases)/len(rows),
                              peak_abs_ns=max(map(abs,phases)),
                              p95_abs_ns=sorted(map(abs,phases))[math.ceil(.95*len(phases))-1],
                              age_samples=len(ages),max_map_age_ms=max(ages,default=None),
                              adjacent_pairs=len(pairs),
                              advanced_pairs=sum(b['accepted']>a['accepted'] for a,b in pairs)))
    return dict(projected_ble_local_hold=projected,polls=polls,edges=high-start,records=records,unread_or_missing=high-start-records,
                rejected=dict(reject),accepted=records-sum(reject.values()),populations=populations,
                absolute_utc_error_ns=None)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('capture',type=Path)
    parser.add_argument('--root',required=True)
    parser.add_argument('--root-boot',required=True)
    parser.add_argument('--start',type=int,required=True)
    args = parser.parse_args()
    with args.capture.open() as f:
        print(json.dumps(summarize((json.loads(line) for line in f),args.root,args.root_boot,args.start),indent=2))
