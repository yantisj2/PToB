"""Replay a PIO shadow capture into populations, tails and stability tables.

Copyright (c) 2026 Jonathan Yantis. MIT. Offline; opens no hardware.

Three series describe the same pulses and must not be pooled:
  pio     edge times on the free-running RP1 clock (no host clock involved);
  kernel  Linux GPIO interrupt timestamps on the disciplined system clock;
  mapped  PIO edges carried to the system clock through marker brackets.
None is an independent reference. PIO periods include the RP1 oscillator and
the pulse source; kernel and mapped phases include chrony's own slewing.
"""
import bisect
import csv

if globals().get('__package__'):
    from .capture import load
    from .mapping import Map,maps,phase_ns,select,source,SECOND
    from .program import CYCLE_NS,MASK
    from .stability import allan,blocks,modified,mtie,summary

SLOT_TOLERANCE_NS=1_000_000   # +/-1000 ppm per nominal second
STATUS_NS=1_500_000_000


def pulses(capture,bracket='put',markers='auto',**options):
    """One row per PIO edge, in capture order, with every derived quantity or None."""
    via=source(capture['marks'],markers)
    segment_maps=maps(select(capture['marks'],via),bracket='put' if via=='direct' else bracket,**options)
    status=capture['status'];times=[s['raw_ns'] for s in status]
    start=capture['start']['enable_raw0_ns'] if capture['start'] else 0
    rows=[];previous=None;previous_kernel=None
    for edge in capture['edges']:
        row=dict(index=edge['index'],elapsed_s=(edge['raw_ns']-start)/1e9,segment=edge['segment'],late=edge['late'],
                 cycle=edge['cycle'],slots=None,pio_period_error_ns=None,anomaly=False,kernel_sequence=None,
                 kernel_phase_ns=None,kernel_period_error_ns=None,causal_phase_ns=None,centred_phase_ns=None,
                 kernel_minus_pio_ns=None,half_bracket_ns=None,rate_ppm=None,system_second=None,eligible=None)
        if status:
            i=bisect.bisect_left(times,edge['raw_ns'])
            near=[status[j] for j in (i-1,i) if 0<=j<len(status) and abs(times[j]-edge['raw_ns'])<=STATUS_NS]
            row['eligible']=bool(near) and all(s.get('eligible') for s in near)
        estimate=None
        if edge['cycle'] is not None:
            if previous is not None and previous['segment']==edge['segment']:
                period=(edge['cycle']-previous['cycle'])*CYCLE_NS;slots=round(period/SECOND)
                if slots>=1 and abs(period-slots*SECOND)<=slots*SLOT_TOLERANCE_NS:
                    row['slots']=slots
                    if slots==1:row['pio_period_error_ns']=period-SECOND
                else:row['anomaly']=True
            previous=edge
            mapping=segment_maps.get(edge['segment'])
            if mapping:
                causal=mapping.at(edge['cycle'],causal=True);estimate=mapping.at(edge['cycle'],causal=False)
                if causal:row['causal_phase_ns']=phase_ns(causal['rt_reference'],causal['rt_delta'])
                if estimate:
                    row.update(centred_phase_ns=phase_ns(estimate['rt_reference'],estimate['rt_delta']),
                               half_bracket_ns=estimate['half_bracket_ns'],rate_ppm=estimate['rate_ppm'],
                               system_second=(estimate['rt_reference']+round(estimate['rt_delta'])+SECOND//2)//SECOND)
        kernel=edge['kernel']
        if kernel:
            row.update(kernel_sequence=kernel['sequence'],kernel_phase_ns=phase_ns(kernel['ns'],0))
            # The kernel sequence counts assertions, not seconds: after a
            # withdrawn pulse train the next assertion is consecutive but not
            # one second later, and that interval is a gap, not a period.
            if previous_kernel and kernel['sequence']==previous_kernel['sequence']+1:
                interval=kernel['ns']-previous_kernel['ns']
                if abs(interval-SECOND)<=SLOT_TOLERANCE_NS:row['kernel_period_error_ns']=interval-SECOND
            if estimate:row['kernel_minus_pio_ns']=(kernel['ns']-estimate['rt_reference'])-estimate['rt_delta']
            previous_kernel=kernel
        rows.append(row)
    return rows


def pio_series(rows):
    """PIO edge time minus its nominal second count; None separates unknown spans."""
    series=[];base=None;count=0
    for row in rows:
        if row['cycle'] is None:continue
        if row['slots'] is None or base is None:
            if series:series.append(None)
            base=row['cycle'];count=0
        else:
            series.extend([None]*(row['slots']-1));count+=row['slots']
        series.append((row['cycle']-base)*CYCLE_NS-count*SECOND)
    return series


def second_series(pairs):
    """Phase indexed by whole system second; unseen seconds are None."""
    known=dict(pairs)
    if not known:return []
    first=min(known);return [known.get(first+i) for i in range(max(known)-first+1)]


def terminal(capture):
    end=capture['end']
    if not end:return dict(available=False)
    counted=(MASK-end['terminal_y_pps'])&MASK if end['terminal_valid'] else None
    return dict(available=True,rc=end['rc'],signal=end['signal'],valid=end['terminal_valid'],
                counters_equal=end['terminal_valid'] and end['terminal_x_pps']==end['terminal_x_query'],
                pio_sampled_edges=counted,reader_edges=end['edges'],
                edges_lost_in_fifo=None if counted is None else counted-end['edges'])


def hourly(rows):
    table={}
    for row in rows:table.setdefault(int(row['elapsed_s']//3600),[]).append(row)
    out=[]
    for hour in sorted(table):
        group=table[hour];periods=[r['pio_period_error_ns'] for r in group]
        phases=[r['centred_phase_ns'] for r in group if r['centred_phase_ns'] is not None]
        kernel=[r['kernel_period_error_ns'] for r in group if r['kernel_period_error_ns'] is not None]
        rates=[r['rate_ppm'] for r in group if r['rate_ppm'] is not None]
        out.append(dict(hour=hour,edges=len(group),missing_slots=sum(r['slots']-1 for r in group if r['slots']),
                        pio_period_60s_sd_median_ns=blocks(periods).get('sd_median_ns'),
                        kernel_period_sd_ns=summary(kernel).get('centered_sd_ns'),
                        mapped_phase_sd_ns=summary(phases).get('centered_sd_ns'),
                        pio_rate_ppm_mean=sum(rates)/len(rates) if rates else None))
    return out


def population(rows,keys):
    """Summaries over the rows where every named quantity exists, so denominators match."""
    common=[r for r in rows if all(r[k] is not None for k in keys)]
    return dict(n=len(common),**{k:summary([r[k] for r in common]) for k in keys})


def cross_check(marks):
    """Where the firmware marker's event falls inside its own request, judged by direct markers."""
    direct=select(marks,'direct');firmware=select(marks,'mailbox');offsets=[];fractions=[]
    for segment in {m['segment'] for m in firmware}:
        group=[m for m in direct if m['segment']==segment]
        if len(group)<8:continue
        reference=Map(group)
        for m in (m for m in firmware if m['segment']==segment):
            estimate=reference.at(m['cycle'],causal=False)
            if estimate is None:continue
            offset=(estimate['raw_reference']-m['raw0'])+estimate['raw_delta']
            offsets.append(offset);fractions.append(1000*offset/(m['rawp']-m['raw0']))
    return dict(event_after_request_start=summary(offsets,thresholds=()),
                event_permille_of_put_bracket=summary(fractions,thresholds=()))


def analyse(lines,bracket='put',markers='auto',**options):
    capture=load(lines);rows=pulses(capture,bracket=bracket,markers=markers,**options);marks=capture['marks']
    direct=select(marks,'direct');firmware=select(marks,'mailbox');via=source(marks,markers)
    kinds={}
    for item in capture['issues']:kinds[item['kind']]=kinds.get(item['kind'],0)+1
    placed=[r for r in rows if r['cycle'] is not None]
    status=capture['status'];cohorts=[s.get('cohort') for s in status]
    pio_phase=pio_series(rows)
    kernel_phase=second_series(((k['ns']+SECOND//2)//SECOND,phase_ns(k['ns'],0)) for k in capture['kernel'] if not k['seed'])
    mapped_phase=second_series((r['system_second'],r['centred_phase_ns']) for r in rows if r['system_second'] is not None)
    period_keys=('pio_period_error_ns','kernel_period_error_ns')
    phase_keys=('kernel_phase_ns','causal_phase_ns','centred_phase_ns','kernel_minus_pio_ns')
    report=dict(schema=1,marker_source=via,bracket='direct' if via=='direct' else bracket,mapping_options=options,
        direct_probe=capture['direct_probe'],
        duration_s=((capture['end']['stopped_raw_ns']-capture['start']['enable_raw0_ns'])/1e9
                    if capture['start'] and capture['end'] else None),
        counts=dict(capture['counts'],edges=len(rows),placed_edges=len(placed),
                    one_second_periods=sum(r['slots']==1 for r in rows),
                    missing_slots=sum(r['slots']-1 for r in rows if r['slots']),
                    anomalous_periods=sum(r['anomaly'] for r in rows),
                    mapped_causal=sum(r['causal_phase_ns'] is not None for r in rows),
                    mapped_centred=sum(r['centred_phase_ns'] is not None for r in rows),
                    marks=len(marks),firmware_marks=len(firmware),usable_direct_marks=len(direct),
                    misses=len(capture['misses']),orphans=len(capture['orphans']),
                    status_samples=len(status),status_eligible=sum(bool(s.get('eligible')) for s in status),
                    cohort_changes=sum(a!=b for a,b in zip(cohorts,cohorts[1:]))),
        issues=kinds,reader_errors=capture['errors'],terminal=terminal(capture),
        periods=dict(all=population(rows,period_keys),
                     pio_all=summary([r['pio_period_error_ns'] for r in rows if r['pio_period_error_ns'] is not None]),
                     pio_60s_blocks=blocks([r['pio_period_error_ns'] for r in rows]),
                     kernel_60s_blocks=blocks([r['kernel_period_error_ns'] for r in rows])),
        phases=dict(all=population(rows,phase_keys)),
        markers=dict(direct_bracket=summary([m['raw1']-m['raw0'] for m in direct],thresholds=(1500,2000,5000)),
                     put_bracket=summary([m['rawp']-m['raw0'] for m in firmware],thresholds=(20000,50000,100000)),
                     wide_bracket=summary([m['raw1']-m['raw0'] for m in firmware],thresholds=(20000,50000,100000)),
                     firmware_cross_check=cross_check(marks),
                     half_bracket_used=summary([r['half_bracket_ns'] for r in rows if r['half_bracket_ns'] is not None],thresholds=()),
                     pio_rate_ppm=summary([r['rate_ppm'] for r in rows if r['rate_ppm'] is not None],thresholds=())),
        stability=dict(pio=dict(allan=allan(pio_phase),modified=modified(pio_phase)),
                       kernel=dict(allan=allan(kernel_phase),modified=modified(kernel_phase),mtie=mtie(kernel_phase)),
                       mapped=dict(allan=allan(mapped_phase),modified=modified(mapped_phase),mtie=mtie(mapped_phase))),
        hourly=hourly(rows),
        limits=['PIO, kernel and mapped series observe one physical input through different paths; none is an independent reference.',
                'PIO periods are relative to the uncalibrated RP1 clock and include that oscillator and the pulse source.',
                'Kernel and mapped phases are relative to the system clock that the same pulses discipline.',
                'Mapped phase can be biased by up to the reported half bracket; marker path asymmetry is unknown.',
                'Whole-run spreads include slow oscillator wander; block and Allan figures separate short-term scatter.',
                'Repeated seconds are correlated observations, not independent trials. No UTC or output accuracy is established.'])
    if status:
        eligible=[r for r in rows if r['eligible']]
        report['periods']['eligible']=population(eligible,period_keys);report['phases']['eligible']=population(eligible,phase_keys)
    end=capture['end']
    report['capture_quality_pass']=bool(capture['start'] and end and end['rc']==0 and report['terminal']['counters_equal']
        and report['terminal']['edges_lost_in_fifo']==0 and not capture['errors'] and not capture['counts']['unplaced_edges']
        and capture['counts']['segments']==1 and not capture['counts']['malformed']
        and not capture['counts']['direct_rejected'])
    return report,rows


COLUMNS=('index','elapsed_s','segment','late','slots','anomaly','eligible','pio_period_error_ns','kernel_sequence',
         'kernel_phase_ns','kernel_period_error_ns','causal_phase_ns','centred_phase_ns','kernel_minus_pio_ns',
         'half_bracket_ns','rate_ppm')


def write_csv(rows,stream):
    """Per-pulse table for plotting; blank cells are unknown, not zero."""
    writer=csv.writer(stream);writer.writerow(COLUMNS)
    for row in rows:writer.writerow(['' if row[c] is None else row[c] for c in COLUMNS])
