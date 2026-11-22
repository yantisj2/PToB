#!/usr/bin/env python3
"""Reduce the private RP1 PIO pilot captures and chrony logs to the selected
public collection. Copyright (c) 2026 Jonathan Yantis. MIT.

Historical research code. It reads private inputs under ignored `artifacts/`
that are not published, so it documents the selection and de-identification
instead of being rerunnable from a clone. It opens no hardware.

usage: reduce.py PRIVATE_DIR OUT_DIR   (OUT_DIR is the collection directory)
"""
import csv,datetime,hashlib,json,math,re,sys
from pathlib import Path

ROOT=Path(__file__).resolve().parents[4]
sys.path.insert(0,str(ROOT))
from gateways.pi5.pio.analyse import analyse,write_csv

# public name -> (private capture, analysis options, description)
CAPTURES={
    'firmware-120s':('pilot-02.jsonl',dict(markers='mailbox'),'firmware markers, 120 s'),
    'firmware-900s':('pilot-03.jsonl',dict(markers='mailbox'),'firmware markers, 900 s, pulse source dropouts'),
    'direct-300s':('pilot-04.jsonl',dict(markers='direct'),'direct markers, 300 s'),
    'direct-90s-a':('onoff-01/a-d1.jsonl',dict(markers='direct'),'direct markers, 90 s, chrony calm'),
    'direct-90s-b':('onoff-01/a-d2.jsonl',dict(markers='direct'),'direct markers, 90 s, chrony burst begins'),
}
RAW_KEYS={'raw_ns','raw0','rawp','raw1','enable_raw0_ns','enable_raw1_ns','stopped_raw_ns'}
RT_KEYS={'rt0','rtp','rt1','start_rt_ns'}
SECOND=1_000_000_000
PRIVATE_CHRONY=['chrony-logs-01.json','onoff-01/pre-01.json']+['onoff-01/snap-%02d.json'%i for i in (1,2,3,4,5,6,7,10,11,12,13,14,15,21,30,31)]
# Options on the PPS refclock line for each chronyd process in the series.
# Run 0 was already running; each later run begins at a restart in the journal.
# chrony logs read back the next morning: raw tracking.log lines and NTP measurement rows around the clock steps
PRIVATE_LATER=['onoff-01/overnight-tracking-rotated.log','onoff-01/overnight-tracking.log']
PRIVATE_NTP='onoff-01/overnight-measurements.json'
RUN_OPTIONS=['poll 0 dpoll 0 prefer','poll 0 dpoll 0 prefer','poll 0 dpoll 0 prefer','poll 2 dpoll 0 prefer']


def digest(path):return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def redact(lines):
    """Shift both host clocks by a constant, rebase the kernel pulse sequence
    and alias the cohort. Counter values, brackets and every interval remain."""
    records=[json.loads(l) for l in lines];start=records[0]
    assert start['t']=='start'
    raw_shift=start['enable_raw0_ns']-SECOND            # monotonic clock: start at one second
    rt_shift=(start['start_rt_ns']//SECOND-1000)*SECOND  # realtime: whole seconds, so the phase in the second is unchanged
    seed=next(r for r in records if r['t']=='kpps');sequence_shift=int(seed['assert'].split('#')[1])-1
    cohorts={};out=[]
    for r in records:
        r=dict(r)
        for k,v in r.items():
            if k in RAW_KEYS:r[k]=v-raw_shift
            elif k in RT_KEYS:r[k]=v-rt_shift
            elif k=='assert':
                m=re.fullmatch(r'(\d+)\.(\d{9})#(\d+)',v);assert m,v
                r[k]='%d.%s#%d'%(int(m[1])-rt_shift//SECOND,m[2],int(m[3])-sequence_shift)
            elif k=='cohort':r[k]=cohorts.setdefault(v,'cohort%02d'%(len(cohorts)+1))
            else:assert isinstance(v,(bool,str)) or v is None or abs(v)<2**33,('unexpected large field',k,v)
        out.append(json.dumps(r,separators=(',',':')))
    return out,int(start['start_rt_ns'])


def stamp(text,fmt):return datetime.datetime.strptime(text,fmt).replace(tzinfo=datetime.timezone.utc).timestamp()


def chrony(private,out,capture_starts,reports):
    tracking={};samples={};watch={};restarts=set()
    for name in PRIVATE_CHRONY:
        r=json.loads((private/name).read_text())
        for l in r['tracking']:
            if l.startswith('20'):tracking[l[:19]]=l.split()
        for l in r['refclocks']:
            f=l.split()
            if l.startswith('20') and len(f)>=8:samples[(f[0],f[1],f[3]=='-')]=f
        for l in r.get('watch') or []:
            w=json.loads(l);watch[w['rt']]=w
        for l in (r.get('journal') or '').splitlines():
            if 'chronyd version' in l and 'starting' in l:restarts.add(datetime.datetime.fromisoformat(l.split()[0]).timestamp())
    for name in PRIVATE_LATER:
        for l in (private/name).read_text().splitlines():
            if l.startswith('20') and len(l.split())>=14:tracking.setdefault(l[:19],l.split())
    for l in json.loads((private/PRIVATE_NTP).read_text())['refclocks']:
        f=l.split()
        if len(f)>=8:samples[(f[0],f[1],f[3]=='-')]=f
    keys=sorted(tracking);base=int(stamp(keys[0],'%Y-%m-%d %H:%M:%S'));restarts=sorted(restarts)
    run=lambda t:sum(t>=x for x in restarts)
    assert len(restarts)+1==len(RUN_OPTIONS)
    (out/'chrony').mkdir(exist_ok=True)
    with (out/'chrony/tracking.csv').open('w',newline='') as f:
        w=csv.writer(f);w.writerow(['elapsed_s','chronyd_run','source','freq_ppm','skew_ppm','offset_s','offset_sd_s','remaining_correction_s','root_dispersion_s','max_error_s'])
        for k in keys:
            x=tracking[k];t=int(stamp(k,'%Y-%m-%d %H:%M:%S'))
            w.writerow([t-base,run(t),'PTOB' if x[2]=='PTOB' else 'other',x[4],x[5],x[6],x[9],x[10],x[12],x[13]])
    with (out/'chrony/refclock.csv').open('w',newline='') as f:
        w=csv.writer(f);w.writerow(['elapsed_s','chronyd_run','kind','raw_offset_s','cooked_offset_s','dispersion_s'])
        for key in sorted(samples):
            x=samples[key];t=stamp(x[0]+' '+x[1],'%Y-%m-%d %H:%M:%S.%f')
            w.writerow(['%.6f'%(t-base),run(t),'filtered' if key[2] else 'sample','' if key[2] else x[6],x[7],x[8]])
    rows=[watch[k] for k in sorted(watch)]
    with (out/'chrony/processing.csv').open('w',newline='') as f:
        w=csv.writer(f);w.writerow(['elapsed_s','phase_s']);seen=set()
        for x in rows:
            if x['new'] and x['ref'] not in seen:
                seen.add(x['ref']);w.writerow(['%.3f'%(x['ref']/1e9-base),'%.3f'%(x['ref']%SECOND/1e9)])
    assert all(x['rt']>=base*SECOND for x in rows)
    pulses=sorted({(int(a.split('.')[0]),a.split('.')[1].split('#')[0],int(a.split('#')[1])) for a in (x['pps'] for x in rows) if a})
    with (out/'chrony/kernel-pps.csv').open('w',newline='') as f:
        w=csv.writer(f);w.writerow(['elapsed_s','sequence'])
        for s,n,q in pulses:w.writerow(['%d.%s'%(s-base,n),q-pulses[0][2]+1])
    servers={};ntp=json.loads((private/PRIVATE_NTP).read_text())['measurements']
    with (out/'chrony/ntp-samples.csv').open('w',newline='') as f:
        w=csv.writer(f);w.writerow(['elapsed_s','server','offset_s','peer_delay_s'])
        for l in ntp:
            x=l.split();w.writerow([int(stamp(x[0]+' '+x[1],'%Y-%m-%d %H:%M:%S'))-base,servers.setdefault(x[2],'server%02d'%(len(servers)+1)),x[11],x[12]])
    events=[(0.0,'series_start','chronyd run 0 already running; PPS refclock options: '+RUN_OPTIONS[0])]
    for i,t in enumerate(restarts,1):events.append((t-base,'chronyd_restart','run %d; PPS refclock options: %s'%(i,RUN_OPTIONS[i])))
    for name,start in capture_starts.items():
        t=start/1e9-base;d=reports[name]['duration_s']
        events+=[(t,'capture_start',name),(t+d,'capture_end',name)]
    with (out/'chrony/events.csv').open('w',newline='') as f:
        w=csv.writer(f);w.writerow(['elapsed_s','event','detail'])
        for t,e,d in sorted(events):w.writerow(['%.3f'%t,e,d])
    return dict(tracking_rows=len(keys),refclock_rows=len(samples),processing_rows=len(seen),kernel_pps_rows=len(pulses),ntp_sample_rows=len(ntp),observer_last_s=int(rows[-1]['rt']//SECOND-base),
                series_seconds=int(stamp(keys[-1],'%Y-%m-%d %H:%M:%S'))-base,chronyd_restarts=len(restarts))


def close(a,b,path=''):
    """Largest relative difference between two reports' numbers."""
    if isinstance(a,dict):
        assert isinstance(b,dict) and a.keys()==b.keys(),path;return max([close(a[k],b[k],path+'/'+str(k)) for k in a],default=0.0)
    if isinstance(a,list):
        assert isinstance(b,list) and len(a)==len(b),path;return max([close(x,y,path) for x,y in zip(a,b)],default=0.0)
    if isinstance(a,bool) or not isinstance(a,(int,float)):
        assert a==b,(path,a,b);return 0.0
    return abs(a-b)/max(abs(a),abs(b),1.0)


def main():
    private=Path(sys.argv[1]);out=Path(sys.argv[2]);inputs={};reports={};starts={};worst={}
    for d in ('captures','reports','pulses'):(out/d).mkdir(parents=True,exist_ok=True)
    for name,(source,options,_) in CAPTURES.items():
        original=(private/source).read_text().splitlines();inputs[source]=digest(private/source)
        lines,starts[name]=redact(original)
        (out/'captures'/(name+'.jsonl')).write_text('\n'.join(lines)+'\n')
        report,rows=analyse(lines,rt_marks=8,**options);before,_=analyse(original,rt_marks=8,**options)
        for probe in before['direct_probe']:probe['raw_ns']-=json.loads(original[0])['enable_raw0_ns']-SECOND   # the one shifted field a report carries
        worst[name]=close(before,report)
        assert worst[name]==0,name   # de-identification must not change the analysis
        reports[name]=report
        (out/'reports'/(name+'.json')).write_text(json.dumps(report,indent=1,allow_nan=False)+'\n')
        with (out/'pulses'/(name+'.csv')).open('w',newline='') as f:write_csv(rows,f)
    for name in PRIVATE_CHRONY+PRIVATE_LATER+[PRIVATE_NTP]:inputs[name]=digest(private/name)
    counts=chrony(private,out,starts,reports)
    print(json.dumps(dict(private_inputs=inputs,chrony=counts,redaction_max_relative_difference=worst),indent=1))


main()
