#!/usr/bin/env python3
"""RP1 PIO PPS shadow capture on the enrolled Pi, and offline replay.

Copyright (c) 2026 Jonathan Yantis. MIT. `analyse` opens no hardware.
Every other action operates the enrolled Pi and needs separately authorized
exact-device scope. Nothing here feeds or configures a clock: a SOCK feed is
sent only to a refclock the operator has already configured.
"""
import argparse
import base64
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import sys
import time

ROOT=Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT))
from gateways.pi5.pio.analyse import analyse,write_csv

HERE=Path(__file__).resolve().parent
MODULES=('program.py','capture.py','mapping.py','chrony_sock.py','live.py')
NAME=re.compile(r'[a-z0-9][a-z0-9-]{0,40}')


def payload():
    """The on-target source: the public modules concatenated in dependency order."""
    return '\n'.join((HERE/name).read_text() for name in MODULES)+'\n'


def new_file(path):
    path=path.resolve()
    if not path.is_relative_to(ROOT/'artifacts') or path.exists() or not path.parent.is_dir():
        raise ValueError('choose an unused path in an existing ignored artifacts/ directory')
    return path


def remote(args,params,timeout):
    spec=importlib.util.spec_from_file_location('pi5_remote',ROOT/'gateways/pi5/tools/remote.py')
    module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
    profile=json.loads(args.connection.expanduser().read_text())
    source=payload()+'print(json.dumps(main(PARAMS),allow_nan=False))\n'
    result=module.execute(profile,source,params,root=True,timeout=timeout,target=args.target)
    if result.get('source_sha256') not in (None,hashlib.sha256(source.encode()).hexdigest()):
        raise ValueError('executed source identity mismatch')
    return result,hashlib.sha256(source.encode()).hexdigest()


def replay(lines,args,out):
    report,rows=analyse(lines,bracket=args.bracket,markers=args.markers,rt_marks=args.rt_marks)
    result=dict(report,created_utc=time.strftime('%Y-%m-%dT%H:%M:%SZ',time.gmtime()),attribution='Jonathan Yantis',
                observation_license='CC BY 4.0',evidence_status='PRIVATE unreviewed observations; not UTC qualification',
                implementation={f.name:hashlib.sha256(f.read_bytes()).hexdigest() for f in sorted(HERE.glob('*.py'))+[HERE/'reader.c']})
    with out.open('x') as f:json.dump(result,f,indent=2,allow_nan=False);f.write('\n')
    if args.csv:
        with new_file(args.csv).open('x',newline='') as f:write_csv(rows,f)
    phases=report['phases']['all']
    print(json.dumps(dict(report=str(out),quality_pass=report['capture_quality_pass'],duration_s=report['duration_s'],
        marker_source=report['marker_source'],direct_probe_ok=[p.get('direct_ok') for p in report['direct_probe']],
        direct_bracket_mean_ns=report['markers']['direct_bracket'].get('mean_ns'),
        counts={k:report['counts'][k] for k in ('edges','one_second_periods','missing_slots','paired','mapped_centred','misses',
                                                 'usable_direct_marks','firmware_marks','direct_late','direct_rejected')},
        issues=report['issues'],pio_60s_block_sd_median_ns=report['periods']['pio_60s_blocks'].get('sd_median_ns'),
        kernel_60s_block_sd_median_ns=report['periods']['kernel_60s_blocks'].get('sd_median_ns'),
        common_phase_n=phases['n'],kernel_phase_sd_ns=phases['kernel_phase_ns'].get('centered_sd_ns'),
        mapped_phase_sd_ns=phases['centred_phase_ns'].get('centered_sd_ns'),
        mapped_half_bracket_ns=report['markers']['half_bracket_used'].get('mean_ns')),indent=2))


def main():
    os.umask(0o077)
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('action',choices=('pilot','start','status','fetch','stop','analyse'))
    p.add_argument('--name',help='new lowercase capture name; the target refuses to reuse one')
    p.add_argument('--seconds',type=int,help='fixed duration: pilot up to 900, start up to 691200')
    p.add_argument('--marker-ms',type=int,choices=(100,250,500,1000),default=500)
    p.add_argument('--l1',choices=('0','1'),help='required RP1 PCIe L1 state (BLE 0, GPS 1 by default)')
    p.add_argument('--chrony-sock',help='existing noselect chrony SOCK refclock path on the Pi; omit for capture only')
    p.add_argument('--capture',type=Path,help='analyse: saved reader JSON lines')
    p.add_argument('--observe-phc',action='store_true',help='sample the guarded eth0 PHC read-only around mailbox markers')
    p.add_argument('--markers',choices=('auto','direct','mailbox'),default='auto',
                   help='capture: direct FIFO markers with firmware fallback (auto/direct) or firmware only; analysis: which kind maps the edges')
    p.add_argument('--bracket',choices=('put','wide'),default='put',help='firmware marker bracket; report each as its own population')
    p.add_argument('--rt-marks',type=int,choices=(2,4,8,16),default=8,help='markers used to read CLOCK_REALTIME at an edge; fewer follow a slewing clock, more average read noise')
    p.add_argument('--csv',type=Path,help='analyse/pilot: also write a per-pulse table')
    p.add_argument('--target',choices=('ble','gps'),default='ble',help='enrolled Pi and PPS wiring profile')
    p.add_argument('--connection',type=Path,help='private SSH enrollment for the target')
    p.add_argument('--out',type=Path,help='new ignored artifacts/ path')
    args=p.parse_args()
    if args.action=='analyse':
        if not args.capture or not args.out:p.error('analyse needs --capture and --out')
        out=new_file(args.out)
        with args.capture.open() as lines:replay(lines,args,out)
        return
    if not args.name or not NAME.fullmatch(args.name):p.error('--name must be lowercase letters, digits and hyphens')
    if not args.out:p.error('--out is required')
    if args.connection is None:
        filename='pi5-gnss.json' if args.target=='gps' else 'pi5.json'
        args.connection=Path.home()/'.config/ptob'/filename
    out=new_file(args.out);params=dict(action=args.action,name=args.name,target=args.target)
    if args.action in ('pilot','start'):
        if not args.seconds:p.error('--seconds is required')
        if args.target=='gps':
            if args.markers=='direct' or args.chrony_sock:p.error('GPS capture uses mailbox markers and no chrony feed')
            args.markers='mailbox'
        params.update(seconds=args.seconds,marker_ms=args.marker_ms,l1=args.l1 or ('1' if args.target=='gps' else '0'),
                      chrony_sock=args.chrony_sock,observe_phc=args.observe_phc,
                      markers='mailbox' if args.markers=='mailbox' else 'direct',
                      reader_source=(HERE/'reader.c').read_text())
        if args.action=='start':params['modules']=payload()
        try:result,source_sha256=remote(args,params,timeout=args.seconds+90 if args.action=='pilot' else 120)
        except Exception as e:
            # Keep a refused or failed attempt; never retry under the same name.
            with out.open('x') as f:json.dump(dict(schema=1,action=args.action,name=args.name,remote_error=str(e)),f,indent=2);f.write('\n')
            raise
        receipt=dict(schema=1,action=args.action,name=args.name,executed_source_sha256=source_sha256,result=result)
        if args.action=='pilot':
            lines=result.pop('lines');capture=out.with_suffix('.jsonl')
            with new_file(capture).open('x') as f:f.write('\n'.join(lines)+'\n')
            with out.with_suffix('.receipt.json').open('x') as f:json.dump(receipt,f,indent=2);f.write('\n')
            replay(lines,args,out);return
        with out.open('x') as f:json.dump(receipt,f,indent=2);f.write('\n')
        print(json.dumps(dict(receipt=str(out),unit=result['unit'],launch_rc=result['launch']['rc'],
                              launch_error=result['launch']['err'][-500:]),indent=2));return
    if args.action in ('status','stop'):
        result,source_sha256=remote(args,params,timeout=120)
        with out.open('x') as f:json.dump(dict(schema=1,executed_source_sha256=source_sha256,result=result),f,indent=2);f.write('\n')
        done=result.get('done')
        print(json.dumps(dict(receipt=str(out),unit=result['unit'],size=result['size'],finished=done is not None,
                              counts=done and done['counts'],unchanged=done and done['unchanged'],
                              pio_released=done and done['pio_released']),indent=2));return
    # fetch: resumable; the capture is complete only when the target's digest matches.
    part=out.with_suffix(out.suffix+'.part');digest=hashlib.sha256()
    if part.exists():digest.update(part.read_bytes())
    with part.open('ab') as f:
        while True:
            result,_=remote(args,dict(params,offset=f.tell()),timeout=180)
            chunk=base64.b64decode(result['data'])
            if hashlib.sha256(chunk).hexdigest()!=result['chunk_sha256']:raise ValueError('chunk digest mismatch')
            f.write(chunk);digest.update(chunk)
            if f.tell()>=result['size']:break
    done=result['done'];complete=bool(done) and done['counts'].get('sha256')==digest.hexdigest()
    if complete:
        part.rename(out)
        with out.with_suffix('.done.json').open('x') as f:json.dump(done,f,indent=2);f.write('\n')
    print(json.dumps(dict(capture=str(out if complete else part),bytes=part.stat().st_size if not complete else out.stat().st_size,
                          complete=complete,finished_on_target=done is not None,unit=result['unit']),indent=2))


if __name__=='__main__':main()
