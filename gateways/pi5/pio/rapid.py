"""Summarize a rapid trial from immutable files. No device access.

Copyright (c) 2026 Jonathan Yantis. MIT.
"""
import argparse
from collections import Counter
import hashlib
import json
import math
import os
from pathlib import Path
from statistics import median, stdev, mean
from .analyse import analyse,write_csv
from .capture import assert_ns
from .diagnostics import NS
from .monitor import Run
from .packets import Pairs
from .trace import health_reason


def stats(values):
    values=sorted(x for x in values if x is not None)
    if not values:
        return {'n':0}
    p=math.ceil(.95*len(values))-1
    return dict(n=len(values),minimum=values[0],median=median(values),p95=values[p],
                maximum=values[-1],mean=mean(values),sd=stdev(values) if len(values)>1 else None,
                abs_p95=sorted(map(abs,values))[p],abs_max=max(map(abs,values)))


def records(path):
    with path.open() as f:
        return [json.loads(line) for line in f if line.endswith('\n')]


def observer_check(rows,side,name,source_hash,receipt):
    """Reconcile a paired stream with its own receipt, independent of PPS."""
    counts=Counter(r['t'] for r in rows)
    stamped=sum(bool(r.get('rx_ns')) for r in rows if r['t']=='sync')
    if stamped:
        counts['rx']=stamped
    return dict(identity=bool(rows and rows[0]['t']=='hello' and rows[0].get('target')==side
                              and rows[0].get('run')==name and rows[0].get('source_sha256')==source_hash),
                complete=bool(rows and rows[-1]['t']=='bye' and counts['bye']==counts['hello']==1),
                ordered=all(b['raw_ns']>=a['raw_ns'] for a,b in zip(rows,rows[1:])),
                counts_match=bool(receipt and dict(counts)==receipt.get('stream')))


def packets(rows):
    pairs=Pairs()
    samples=[]
    for r in rows:
        p=pairs.feed(r)
        if p:
            samples.append(p)
    pairs.expire(rows[-1]['raw_ns'],True)
    return dict(counts=dict(pairs.count),unmatched=pairs.unmatched,
                rx_minus_origin_ns=stats(p['rx_minus_origin_ns'] for p in samples),
                corrections_nonzero=sum(bool(p['correction_scaled_ns']) for p in samples),
                distinct_ports=len({p['source'] for p in samples}),
                socket_drops=sum(r.get('packet_stats',[0,0])[1] for r in rows))


def reception(rows):
    """Receive evidence on one Pi's raw clock. Never infer peer TX from silence."""
    first=rows[0]['raw_ns']
    withdrawn=absent=present=sync=timed=received=stamped=0
    previous=last=None
    gaps=[]
    for row in rows:
        raw=row['raw_ns']
        if row['t']=='health':
            if not row['server']['running']:
                withdrawn+=1
                if 'ptp_multicast' in row:
                    if row['ptp_multicast']:
                        present+=1
                    else:
                        absent+=1
                # Only count frames between consecutive off samples. Drop
                # intervals with a stale supervisor or a missed heartbeat.
                if (previous and not previous['server']['running']
                        and 0<raw-previous['raw_ns']<=1.5*NS
                        and all(0<=s['server']['age']<=3 for s in (previous,row))):
                    sync+=received
                    timed+=stamped
            previous=row
            received=stamped=0
        elif row['t']=='health_error':
            previous=None
        elif row['t']=='sync':
            if previous:
                received+=1
                stamped+=int(bool(row.get('rx_ns')))
            if last and raw-last['raw_ns']>NS//2:
                gaps.append(dict(at_s=(last['raw_ns']-first)/NS,seconds=(raw-last['raw_ns'])/NS,
                                 before=last['seq'],after=row['seq']))
            last=row
    return dict(independent_rx=rows[0].get('independent_rx',False),
                before=rows[0].get('multicast_before'),active=rows[0].get('ptp_multicast'),
                after=rows[-1].get('multicast_after'),withdrawn_samples=withdrawn,
                member_while_withdrawn=present,absent_while_withdrawn=absent,
                sync_between_off_samples=sync,stamped_between_off_samples=timed,
                interior_sync_gaps_over_500ms=gaps)


def gpio_gaps(rows):
    """Bind an adjacent sequence interval and nearby fresh UART counter evidence.

    UART refresh lags GPIO. Keep every candidate in a window, never assume
    that a receiver counter labels a particular UTC second.
    """
    reports=[r for r in rows if r['t']=='health' and r.get('info',{}).get('receiver')]
    gpio=[r for r in rows if r['t']=='gpio' and not r['seed']]
    result=[]
    for a,b in zip(gpio,gpio[1:]):
        ns,seq=assert_ns(a['value'])
        end,next_seq=assert_ns(b['value'])
        if end-ns<1.5*NS and next_seq==seq+1:
            continue
        near=[r for r in reports if a['raw_ns']-NS<=r['raw_ns']<=b['raw_ns']+2*NS]
        matches=[]
        for x,y in zip(near,near[1:]):
            u,v=x['info']['receiver'],y['info']['receiver']
            if (u['boot']==v['boot'] and u['pps_emitted']==v['pps_emitted'] and
                    850<=v['uptime_ms']-u['uptime_ms']<=1150):
                matches.append(dict(count=v['pps_emitted'],uptime_ms=[u['uptime_ms'],v['uptime_ms']],
                    same_arm=u['pps_plan'][3]==v['pps_plan'][3],same_lead_age=u['pps_plan'][:2]==v['pps_plan'][:2],
                    revision_delta=v['pps_plan'][2]-u['pps_plan'][2],
                    rejection_delta=v['pps_rejected']-u['pps_rejected'],eligible=[x['info']['eligible'],y['info']['eligible']]))
        result.append(dict(at_s=(a['raw_ns']-rows[0]['raw_ns'])/NS,prior=a['value'],next=b['value'],
                           seconds=(end-ns)/NS,sequence_delta=next_seq-seq,
                           approx_missing=max(0,round((end-ns)/NS)-1),fresh_counter_stalls=matches))
    return result


def receiver_diagnostics(reports):
    """Count deltas only within a boot. A retained reason describes the
    last slot, never every slot skipped between two telemetry records."""
    missed=unknown=resets=observed_pairs=0
    events=[]
    ages=Counter()
    hold=Counter()
    held_rises=[]
    for a,b in zip(reports,reports[1:]):
        if (a['source'],a['boot'])!=(b['source'],b['boot']) or b['uptime_ms']<=a['uptime_ms']:
            resets+=1
            continue
        old,new=a.get('pps_loss'),b.get('pps_loss')
        if old and new:
            if old.get('hold') and new.get('hold'):
                latest=new['hold']
                changes={key:latest[key]-old['hold'][key] for key in ('entries','pulses','hard_stops')}
                if 'dip_pulses' in latest and 'dip_pulses' in old['hold']:
                    changes['dip_pulses']=latest['dip_pulses']-old['hold']['dip_pulses']
                if 'local_only_pulses' in latest and 'local_only_pulses' in old['hold']:
                    changes['local_only_pulses']=latest['local_only_pulses']-old['hold']['local_only_pulses']
                if min(changes.values())<0:
                    hold['excluded_intervals']+=1
                else:
                    hold['observed_pairs']+=1
                    hold.update(changes)
                    if changes['pulses']:
                        hold['missing_earlier_ages']+=changes['pulses']-1
                        held_rises.append(dict(uptime_ms=b['uptime_ms'],count=changes['pulses'],
                                               last_tick=latest['last_tick'],last_age_us=latest['last_age_us']))
            n=new['missed']-old['missed']
            if n<0:
                resets+=1
            else:
                observed_pairs+=1
            if n>0:
                missed+=n
                unknown+=n-1
                events.append(dict(uptime_ms=b['uptime_ms'],slots=n,latest_flags=new['last_flags'],
                                   latest_due_tick=new['last_due_tick'],revision=new['last_revision']))
        x,y=a.get('age_policy'),b.get('age_policy')
        if not x or not y or any((v['limit_us'],v['control_us'])!=(300000,250000) for v in (x,y)):
            continue
        delta={k:(y[k]-x[k])%2**32 for k in ('observed_us','live_us','control_live_us','skipped')}
        # A radio-owner reset also restarts the cumulative age counters.
        if (max(delta['live_us'],delta['control_live_us'])<=delta['observed_us']
                <=(b['uptime_ms']-a['uptime_ms']+250)*1000):
            ages.update(delta)
        else:
            ages['excluded_intervals']+=1
    return dict(reports=len(reports),loss_reports=sum(bool(r.get('pps_loss')) for r in reports),
                observed_pairs=observed_pairs,missed=missed if observed_pairs else None,
                missing_earlier_flags=unknown,events=events,resets=resets,policy_us=dict(ages),
                hold=dict(hold) if hold else None,held_rises=held_rises,
                max_poll_ms=stats(r['pps_trace'][6]/16000 for r in reports if r.get('pps_trace')))


def health(rows,target):
    samples=[r for r in rows if r['t']=='health']
    seq=[assert_ns(r['value'])[1] for r in rows if r['t']=='gpio' and not r['seed']]
    return dict(complete=rows[-1]['t']=='bye',status=Counter(health_reason(r,target) for r in samples),
                health_errors=sum(r['t']=='health_error' for r in rows),
                gpio=len(seq),sequence_breaks=sum(y!=x+1 for x,y in zip(seq,seq[1:])),gpio_gaps=gpio_gaps(rows),
                reception=reception(rows),
                owner_sets=len({tuple(r['owners']) for r in samples}),
                server_generations=len({r['server']['generation'] for r in samples}),
                transfer_generations=len({r['transfer']['generation'] for r in samples}),
                guard=Counter(r['server']['reason'] for r in samples),
                temperature_C=stats(r['temp']/1000 for r in samples),
                offset_ns=stats((r['transfer'].get('capture') or {}).get('offset_ns') for r in samples),
                max_heartbeat_interval_s=max(((y['raw_ns']-x['raw_ns'])/NS for x,y in zip(samples,samples[1:])),default=None),
                carrier=Counter(r['carrier'] for r in samples),irq_cpu=Counter(r['irq_cpu'] for r in samples),
                l1=Counter(r['l1'] for r in samples),min_free=min((r['free'] for r in samples),default=None))


def mapping(samples):
    return {**{k:stats(s.get(k) for s in samples) for k in (
        'short_ns','wide_ns','raw_put_ns','raw_full_ns','direct_ns','host_ns',
        'direct_outside_ns','host_outside_ns')},
        'short_over_20us':sum(s.get('short_ns',0)>20000 for s in samples),
        'outside_direct':sum(s.get('direct_outside_ns',0)>0 for s in samples),
        'outside_host':sum(s.get('host_outside_ns',0)>0 for s in samples),
        'unavailable':Counter(s['reason'] for s in samples if s['reason'])}


def summarize(folder,name,target,final=False):
    run=Run(folder,name,target)
    view=run.refresh()
    trace=run.trace
    sender=records(folder/(name+'.'+target+'.jsonl'))
    peer='gps' if target=='ble' else 'ble'
    other=records(folder/(name+'.'+peer+'.jsonl'))
    stream=[r for r in sender if r['t']=='line']
    full=''.join(r['line'] for r in stream).encode()
    capture=folder/(name+'.jsonl')
    verified=False
    if final:
        done=json.loads((folder/(name+'.done.json')).read_text())
        live=json.loads((folder/(name+'.'+target+'.live.json')).read_text())
        verified=(capture.read_bytes()==full and hashlib.sha256(full).hexdigest()==done['counts']['sha256'])
        if not verified:
            raise ValueError('capture SHA or live bytes differ')
    report,pulses=analyse(full.splitlines(),markers='mailbox')
    start=trace.d.start
    if start is None:
        raise ValueError('no reader start')
    def elapsed(raw):
        return (raw-start)/NS
    checks=report['counts']
    gpio=[(r['raw_ns'],*assert_ns(r['value'])) for r in sender if r['t']=='gpio' and not r['seed']]
    health_samples=[r for r in sender if r['t']=='health']
    def interval(begin,end):
        selected=[p for p in pulses if begin<=p['elapsed_s']<end]
        common=[b for b in view['bins'] if any(e['t']=='health' and begin<=elapsed(e['raw_ns'])<end for e in b['events'])]
        periods=[y[1]-x[1]-NS for x,y in zip(gpio,gpio[1:]) if begin<=elapsed(y[0])<end and y[2]==x[2]+1]
        return dict(begin=begin,end=end,edges=len(selected),period_ns=stats(p['pio_period_error_ns'] for p in selected),
                    kernel_ns=stats(periods),paired_kernel_ns=stats(p['kernel_period_error_ns'] for p in selected),
                    kernel_phase_ns=stats(p['kernel_phase_ns'] for p in selected),
                    cpu=stats(b.get('cpu') for b in common),temp=stats(b.get('temp') for b in common),
                    guard=Counter(health_reason(r,target) for r in health_samples if begin<=elapsed(r['raw_ns'])<end),
                    map=mapping([s for raw,s in trace.samples if begin<=elapsed(raw)<end]))
    windows=({'stock':(-120,0),'initial':(0,240),'idle1':(240,360),'viewer':(360,480),
              'idle2':(480,600),'check':(600,780)} if target=='gps' else {'mhat':(0,240)})
    plan=trace.d.parser.out['start']
    end=plan.get('planned_seconds',0)
    split=780 if target=='gps' else 240
    if end>split:
        windows['extension']=(split,end)
    raw_delay=[(r['raw_ns']-json.loads(r['line'])['phc1'][2])/1e6 for r in stream if '"phc1"' in r['line']]
    stats_out=dict(run=name,target=target,exploratory=True,verified=verified,elapsed_s=elapsed(trace.last),
                   capture_seconds=report['duration_s'],capture_pass=report['capture_quality_pass'],
                   planned_seconds=end,marker_ms=plan.get('marker_ms'),
                   counts=checks,terminal=report['terminal'],model=trace.p.version,
                   reader_counts=dict(trace.d.count),incidents=view['incidents'],
                   wrap_count=max((e['tick']//2**32 for e in trace.pulses if e.get('tick') is not None),default=None),
                   health={target:health(sender,target),peer:health(other,peer)},
                   packets_by_sender={target:packets(other),peer:packets(sender)},
                   intervals={k:interval(*v) for k,v in windows.items()},
                   mapping=mapping([s for _,s in trace.samples]),tail_delay_ms=stats(raw_delay),
                   period_ns=stats(p['pio_period_error_ns'] for p in pulses),
                   kernel_period_ns=stats(p['kernel_period_error_ns'] for p in pulses),
                   kernel_phase_ns=stats(p['kernel_phase_ns'] for p in pulses),
                   mapped_causal_phase_ns=stats(p['causal_phase_ns'] for p in pulses),
                   scope='Adjusted PHC, relative timing and passive delivery only. No independent output witness.')
    if final:
        program=folder/(name+'.observer.py')
        source_hash=hashlib.sha256(program.read_bytes()).hexdigest() if program.exists() else ''
        audits={}
        for side,observations in ((target,sender),(peer,other)):
            receipt=folder/(name+'.'+side+'.live.json')
            audits[side]=observer_check(observations,side,name,source_hash,
                                        json.loads(receipt.read_text()) if receipt.exists() else None)
        stats_out['closure']=dict(
            observers=audits,paired_complete=all(all(a.values()) for a in audits.values()),
            pio_released=done['pio_released'],unchanged=done['unchanged'],
            live_matches=live['diagnosis']['counts']==view['reader'] and
                         view['reader'].get('edge',0)==checks['edges'] and
                         view['reader'].get('missing',0)==checks['missing_slots'] and
                         view['reader'].get('mark',0)==checks['marks'],
            live_sha256=hashlib.sha256(full).hexdigest(),remote_sha256=done['counts']['sha256'])
    if target=='gps':
        requests=[v for b in view['bins'] for v in b.get('viewer',[])]
        stats_out['viewer']=dict(n=len(requests),ok=sum(bool(r['ok']) for r in requests),
                                  duration_ms=stats((r['end']-r['start'])/1e6 for r in requests if r['ok']),
                                  start_s=elapsed(requests[0]['start']) if requests else None,
                                  end_s=elapsed(requests[-1]['start']) if requests else None)
        stats_out['fixes']=Counter((r['fix'] or {}).get('mode','unknown') for r in health_samples)
    else:
        uart=[r['info']['receiver'] for r in health_samples if r['info'].get('receiver')]
        by_id={(r['boot'],r['pps_emitted']) for r in uart}
        usb=view['usb']
        uids={(r['boot'],r['emitted']) for r in usb}
        usb_raw=[r['r'] for r in records(folder/(name+'.usb.jsonl'))] if usb else []
        by_report={(r['source'],r['boot'],r['uptime_ms']):r for r in uart}
        overlap=[(r,by_report[k]) for r in usb_raw
                 if (k:=(r['source'],r['boot'],r['uptime_ms'])) in by_report]
        fields=('pps_emitted','pps_rejected','pps_plan','following','clock_valid','offer_valid')
        for field in ('pps_loss','pps_trace','age_policy'):
            if any(field in a or field in b for a,b in overlap):
                fields+=(field,)
        def series(seq):
            return dict(n=len(seq),start=seq[0] if seq else None,end=seq[-1] if seq else None,
                        increments=Counter(b-a for a,b in zip(seq,seq[1:])))
        stats_out['mhat']=dict(usb=series([x['emitted'] for x in usb]),
                exact_report_matches=len(overlap),
                field_mismatches={k:sum(a.get(k)!=b.get(k) for a,b in overlap) for k in fields},
                usb_uptime_ms=stats(b['up']-a['up'] for a,b in zip(usb,usb[1:])),
                uart=series([x['pps_emitted'] for x in uart]),
                boots=len({x['boot'] for x in uart+usb}),matched_counters=len(by_id & uids),
                usb_distinct=len(uids),uart_distinct=len(by_id),usb_only=len(uids-by_id),uart_only=len(by_id-uids),
                rejected=series([x['rejected'] for x in usb]),armed=Counter(x['armed'] for x in usb),
                cohort_count=len({r['info']['cohort'] for r in health_samples}),
                admissible=Counter(r['info']['eligible'] for r in health_samples))
        stats_out['receiver_diagnostics']=receiver_diagnostics(usb_raw)
    return stats_out,report,pulses


def main():
    os.umask(0o077)
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('folder',type=Path)
    cli.add_argument('name')
    cli.add_argument('--target',choices=('gps','ble'),required=True)
    cli.add_argument('--final',action='store_true',help='require remote digest and write new private outputs')
    args=cli.parse_args()
    out,report,pulses=summarize(args.folder,args.name,args.target,args.final)
    if args.final:
        for suffix,value in (('summary',out),('analysis',report)):
            with (args.folder/(args.name+'.'+suffix+'.json')).open('x') as f:
                json.dump(value,f,indent=2,allow_nan=False)
        csv=args.folder/(args.name+'.pulses.csv')
        with csv.open('x') as f:
            write_csv(pulses,f)
    for key,v in out['intervals'].items():
        print(key,'edges',v['edges'],'short p95',v['map']['short_ns'].get('p95'),
              'kernel abs p95',v['kernel_ns'].get('abs_p95'),'busy',round(v['cpu'].get('mean',0),3))
    print('closure',out.get('closure'),'delivered',out['packets_by_sender'][args.target]['counts'])
    print(out.get('mhat',out.get('viewer')))


if __name__=='__main__':
    main()
