#!/usr/bin/env python3
"""Verify the selected RP1 PIO evidence offline. Copyright (c) 2026 Jonathan Yantis. MIT.

Checks file identity and row counts, replays every capture through the tracked
analyser and compares the result with the stored report and per-pulse table,
then recomputes the chrony block table and the manifest's stated results.
Opens no hardware and needs only the Python standard library.

usage: python3 evidence/pi5/2026-11-21-pio/verify.py [--results]
"""
import csv,hashlib,io,json,math,sys
from pathlib import Path

BASE=Path(__file__).resolve().parent;ROOT=BASE.parents[2]
sys.path.insert(0,str(ROOT))
from gateways.pi5.pio.analyse import analyse,write_csv

BLOCK=120
BLOCK_COLUMNS=('start_s','chronyd_runs','tracking_rows','other_source_rows','offset_peak_ns','offset_sd_ns','freq_span_ppm',
               'processing_phase_first_s','processing_phase_last_s','missed_pulses','five_second_updates')


def require(value,message):
    if not value:raise SystemExit('FAIL: '+message)


def digest(path):return hashlib.sha256(path.read_bytes()).hexdigest()


def table(name):
    with (BASE/name).open(newline='') as f:return list(csv.DictReader(f))


def same(a,b):
    """Equal structure; numbers within 1e-9 relative so float formatting cannot fail a check."""
    if isinstance(a,dict):return isinstance(b,dict) and a.keys()==b.keys() and all(same(a[k],b[k]) for k in a)
    if isinstance(a,list):return isinstance(b,list) and len(a)==len(b) and all(same(x,y) for x,y in zip(a,b))
    if isinstance(a,bool) or not isinstance(a,(int,float)) or not isinstance(b,(int,float)):return a==b
    return abs(a-b)<=1e-9*max(abs(a),abs(b),1.0)


def load():
    tracking=[(int(r['elapsed_s']),int(r['chronyd_run']),r['source'],float(r['freq_ppm']),float(r['offset_s'])*1e9) for r in table('chrony/tracking.csv')]
    processing=[(float(r['elapsed_s']),float(r['phase_s'])) for r in table('chrony/processing.csv')]
    pulses=[(float(r['elapsed_s']),int(r['sequence'])) for r in table('chrony/kernel-pps.csv')]
    return tracking,processing,pulses


def describe(data,start,end):
    tracking,processing,pulses=data
    rows=[r for r in tracking if start<=r[0]<end];phase=[p for t,p in processing if start<=t<end]
    seen=[(t,q) for t,q in pulses if start<=t<end];offsets=[r[4] for r in rows]
    if not rows:return None
    mean=math.fsum(offsets)/len(offsets)
    # A pulse is missed when the kernel timestamp advances by more than one second;
    # counted only while the observer was recording both neighbours.
    missed=sum(round(b[0]-a[0])-1 for a,b in zip(seen,seen[1:]) if b[0]-a[0]<30) if len(seen)>1 else None
    return dict(chronyd_runs='-'.join(str(x) for x in sorted({r[1] for r in rows})),tracking_rows=len(rows),
        other_source_rows=sum(r[2]!='PTOB' for r in rows),offset_peak_ns=round(max(abs(o) for o in offsets),1),
        offset_sd_ns=round(math.sqrt(math.fsum((o-mean)**2 for o in offsets)/len(offsets)),1),
        freq_span_ppm=round(max(r[3] for r in rows)-min(r[3] for r in rows),3),
        processing_phase_first_s=phase[0] if phase else None,processing_phase_last_s=phase[-1] if phase else None,missed_pulses=missed,
        # at poll 2 an update normally follows the last by 4 s; 8 s is a missed pulse
        five_second_updates=sum(b[0]-a[0]==5 for a,b in zip(rows,rows[1:])))


def blocks(data):
    out=io.StringIO(newline='');w=csv.writer(out,lineterminator='\n');w.writerow(BLOCK_COLUMNS)
    for start in range(0,data[0][-1][0]+1,BLOCK):
        d=describe(data,start,start+BLOCK)
        if d:w.writerow([start]+['' if d[c] is None else d[c] for c in BLOCK_COLUMNS[1:]])
    return out.getvalue()


def results(data):
    m=json.loads((BASE/'manifest.json').read_text());captures={}
    for name in m['captures']:
        r=json.loads((BASE/'reports'/(name+'.json')).read_text());p=r['periods'];ph=r['phases']['all'];k=r['markers']
        get=lambda d,key:d.get(key) if d else None
        captures[name]=dict(marker_source=r['marker_source'],duration_s=round(r['duration_s'],3),edges=r['counts']['edges'],
            missing_slots=r['counts']['missing_slots'],quality_pass=r['capture_quality_pass'],
            pio_period_sd_ns=round(p['pio_all']['centered_sd_ns'],1),
            pio_60s_block_sd_median_ns=get(p['pio_60s_blocks'],'sd_median_ns') and round(p['pio_60s_blocks']['sd_median_ns'],1),
            kernel_60s_block_sd_median_ns=get(p['kernel_60s_blocks'],'sd_median_ns') and round(p['kernel_60s_blocks']['sd_median_ns'],1),
            pio_60s_blocks=p['pio_60s_blocks']['blocks'],
            common_phase_n=ph['n'],kernel_phase_sd_ns=round(ph['kernel_phase_ns']['centered_sd_ns'],1),
            mapped_phase_sd_ns=round(ph['centred_phase_ns']['centered_sd_ns'],1),
            kernel_minus_pio_mean_ns=round(ph['kernel_minus_pio_ns']['mean_ns'],1),
            direct_bracket_mean_ns=get(k['direct_bracket'],'mean_ns') and round(k['direct_bracket']['mean_ns'],1),
            firmware_put_bracket_mean_ns=get(k['put_bracket'],'mean_ns') and round(k['put_bracket']['mean_ns'],1),
            mapped_half_bracket_mean_ns=round(k['half_bracket_used']['mean_ns'],1))
    windows={w['name']:describe(data,w['start_s'],w['end_s']) for w in m['chrony_windows']}
    return dict(captures=captures,chrony_windows=windows)


def main():
    data=load()
    if '--blocks' in sys.argv:return sys.stdout.write(blocks(data))
    if '--results' in sys.argv:return print(json.dumps(results(data),indent=1))
    m=json.loads((BASE/'manifest.json').read_text())
    require(m['observation_license']=='CC BY 4.0' and m['code_license']=='MIT','licenses')
    require(m['status'].startswith('APPROVED_FOR_PUBLICATION') and not m['publication']['accuracy_qualified'],'public status without an accuracy claim')
    listed={e['file'] for e in m['files']}
    present={str(p.relative_to(BASE)) for p in BASE.rglob('*') if p.is_file() and '__pycache__' not in p.parts}-{'manifest.json'}
    require(listed==present,'manifest lists exactly the collection files: %s'%sorted(listed^present))
    for e in m['files']:
        require(digest(BASE/e['file'])==e['sha256'],e['file']+' identity')
        if 'rows' in e:require(len(table(e['file']))==e['rows'],e['file']+' rows')
    for name,c in m['captures'].items():
        lines=(BASE/'captures'/(name+'.jsonl')).read_text().splitlines();first=json.loads(lines[0])
        require(first['enable_raw0_ns']==10**9 and first['start_rt_ns']<1001*10**9,name+' clocks rebased')
        require(all(('"cohort":"cohort' in l) for l in lines if '"cohort"' in l),name+' cohort aliases')
        require(next(l for l in lines if '"kpps"' in l).split('#')[1].startswith('1"'),name+' pulse sequence rebased')
        report,rows=analyse(lines,rt_marks=c['rt_marks'],markers=c['markers'])
        stored=json.loads((BASE/'reports'/(name+'.json')).read_text())
        require(same(json.loads(json.dumps(report)),stored),name+' replay differs from the stored report; the analyser may have changed since '+m['analyser_revision_note'])
        out=io.StringIO(newline='');write_csv(rows,out)
        require(out.getvalue()==(BASE/'pulses'/(name+'.csv')).read_bytes().decode(),name+' per-pulse table')
        require(report['capture_quality_pass'] and report['counts']['edges']==c['edges'] and report['counts']['missing_slots']==c['missing_slots'],name+' denominators')
        require(report['terminal']['edges_lost_in_fifo']==0 and report['counts']['direct_rejected']==0,name+' no lost edge or rejected marker')
    require(blocks(data)==(BASE/'chrony/blocks.csv').read_text(),'chrony block table')
    require(same(results(data),m['results']),'stated results')
    tracking=data[0];require([r[0] for r in tracking]==sorted({r[0] for r in tracking}),'tracking order')
    print('PASS: %d files, %d captures replayed, %d chrony tracking rows, %d result windows'%(len(m['files']),len(m['captures']),len(tracking),len(m['chrony_windows'])))


main()
