"""Offline tests for the PIO shadow tools. Synthetic data only; no hardware.

Copyright (c) 2026 Jonathan Yantis. MIT.
"""
import io
import json
import math
from pathlib import Path
import random
import struct
import sys
import tempfile
import unittest

from gateways.pi5.pio import analyse,capture,chrony_sock,live,mapping,program,shadow,stability

RAW0=5_000_000_000_000
RT_OFFSET=1_790_000_000_000_000_000
SECOND=1_000_000_000


def synthetic(seconds=120,marker_ns=500_000_000,pio_ppm=-49.0,rt_ppm=7.0,put_ns=10_000,get_ns=20_000,fraction=0.6,
              skip=(),drop=(),jitter=lambda k:0,irq=lambda k:5000,latency=lambda i:0,
              direct=False,direct_ns=1200,direct_fraction=0.45,garbage=(),slow=()):
    """Reader-format lines from exact affine clocks, plus the truth they encode."""
    rate=0.2*(1+pio_ppm*1e-6)
    def rt(raw):return raw+RT_OFFSET+int((raw-RAW0)*rt_ppm*1e-6)
    def sample(raw):
        tick=max(0,math.ceil(((raw-RAW0)*rate-1)/8));return (program.MASK-tick-1)&program.MASK,tick
    records=[];truth=dict(pulses=[],marks=[]);last_x=program.MASK;sequence=700
    first=rt(RAW0)//SECOND+1;end=RAW0+seconds*SECOND
    for k in range(seconds+2):
        target=(first+k)*SECOND+jitter(k);raw=RAW0+(target-RT_OFFSET-RAW0)/(1+rt_ppm*1e-6)
        if raw>=end-10_000_000 or k in skip:continue
        x,tick=sample(raw);sequence+=1;stamp=target+irq(k)
        truth['pulses'].append(dict(k=k,raw=raw,rt=target,tick=tick,kernel=stamp))
        records.append((raw+3_000_000,dict(t='edge',x=x,raw_ns=int(raw)+3_000_000)))
        records.append((raw+3_010_000,dict(t='kpps',raw_ns=int(raw)+3_010_000,seed=False,
                                          **{'assert':'%d.%09d#%d'%(stamp//SECOND,stamp%SECOND,sequence)})))
    index=0;t=RAW0+100_000_000
    while t<end-50_000_000:
        if direct:
            # Direct marker each period; one firmware marker in ten, 5 ms later.
            x,tick=sample(t+direct_fraction*direct_ns);token=program.token_for(last_x)
            shown=0x12345678 if index in garbage else x
            truth.setdefault('direct',[]).append(dict(index=index,tick=tick,raw=RAW0+(8*tick+1)/rate))
            records.append((t,dict(t='mark',via='direct',x=shown,token=token,rt0=rt(t-25),raw0=t,rawp=t+direct_ns,rtp=rt(t+direct_ns+25),
                                   raw1=t+direct_ns,rt1=rt(t+direct_ns+25),popped=index not in slow,direct_x=0 if index in slow else shown)))
            last_x=x
            if index%10!=9:index+=1;t+=marker_ns;continue
            base_t=t+5_000_000
        else:base_t=t
        put=put_ns+latency(index);x,tick=sample(base_t+fraction*put);raw0=base_t;rawp=base_t+put;raw1=rawp+get_ns
        token=program.token_for(last_x)
        if index in drop:
            records.append((raw0,dict(t='miss',token=token,rt0=rt(raw0-25),raw0=raw0,rawp=rawp,rtp=rt(rawp+25),raw_timeout=raw0+200_000_000)))
        else:
            truth['marks'].append(dict(index=index,tick=tick,raw=RAW0+(8*tick+1)/rate))
            records.append((raw0,dict(t='mark',**({'via':'mailbox'} if direct else {}),x=x,token=token,rt0=rt(raw0-25),raw0=raw0,rawp=rawp,rtp=rt(rawp+25),raw1=raw1,rt1=rt(raw1+25))))
            last_x=x
        index+=1;t+=marker_ns
    records.sort(key=lambda item:item[0])
    start=dict(t='start',schema=1,sm_pps=0,sm_query=1,origin=0,enable_raw0_ns=RAW0-5000,enable_raw1_ns=RAW0+5000,
               start_rt_ns=rt(RAW0),clock_hz_nominal=200_000_000,tick_cycles=8,gpio=16,planned_seconds=seconds,marker_ms=marker_ns//1_000_000)
    x_end,_=sample(end);edges=len(truth['pulses'])
    finish=dict(t='end',rc=0,signal=0,stopped_raw_ns=end,terminal_valid=True,terminal_x_pps=x_end,terminal_x_query=x_end,
                terminal_y_pps=(program.MASK-edges)&program.MASK,edges=edges,marks=len(truth['marks']),misses=len(drop),
                orphans=0,floods=0,kpps=edges)
    seed=dict(t='kpps',raw_ns=RAW0+20_000,seed=True,**{'assert':'%d.%09d#%d'%(first-1,5300,700)})
    lines=[json.dumps(r) for r in [start,seed]+[r for _,r in records]+[finish]]
    return lines,truth


class ProgramTest(unittest.TestCase):
    def test_both_machines_tick_every_eight_cycles_on_every_branch(self):
        pin=lambda cycle:cycle>=31 and (cycle-31)%1000<17
        for start,options in ((program.PPS_START,dict(pin=pin)),(program.QUERY_START,dict(tx={c:0 for c in range(5,4000,71)}))):
            result=program.simulate(start,4000,**options)
            self.assertEqual(result['ticks'],list(range(0,4000,8)))
            self.assertEqual(len(result['fifo']),len(result['events']))
            for (value,_),event in zip(result['fifo'],result['events']):
                self.assertEqual(program.event_cycle(program.tick(value)),event)

    def test_schedule_and_event_formula_hold_across_the_counter_wrap(self):
        # X starts three ticks from zero, so the label wraps inside the run.
        pin=lambda cycle:(cycle%400)>=200
        result=program.simulate(program.PPS_START,2400,pin=pin,x=3)
        self.assertEqual(result['ticks'],list(range(0,2400,8)))
        self.assertGreater(len(result['fifo']),3)
        for (value,_),event in zip(result['fifo'],result['events']):
            label=(3-value-1)&program.MASK   # ticks since this run's own start value
            self.assertEqual(8*label+1,event)
        self.assertEqual(result['y'],(program.MASK-len(result['events']))&program.MASK)

    def test_token_equal_to_x_is_consumed_but_unanswered(self):
        # At cycle 9 the query machine pulls with X two below its start value.
        collide=program.simulate(program.QUERY_START,64,tx={5:(program.MASK-2)&program.MASK})
        self.assertEqual(len(collide['unanswered']),1)
        self.assertEqual(collide['fifo'],[])
        safe=program.simulate(program.QUERY_START,64,tx={5:program.token_for(program.MASK)})
        self.assertEqual(len(safe['fifo']),1)
        self.assertEqual(safe['unanswered'],[])

    def test_token_is_half_a_counter_range_from_the_last_x(self):
        for x in (0,1,0x7fffffff,0x80000000,program.MASK):
            self.assertEqual((program.token_for(x)-x)&program.MASK,0x80000000)


class UnwrapTest(unittest.TestCase):
    def test_labels_extend_across_many_wraps(self):
        unwrap=program.Unwrap(0);rate=1+49e-6
        for i in range(1,2400):                      # 1200 s: about seven wraps
            raw=i*500_000_000;true=int(raw/program.TICK_NS/rate)
            self.assertEqual(unwrap.extend((program.MASK-true-1)&program.MASK,raw,anchor=True),true)

    def test_late_edge_is_placed_at_newest_tick_not_after_receipt(self):
        unwrap=program.Unwrap(0);true=10_000_000
        x=(program.MASK-true-1)&program.MASK
        self.assertEqual(unwrap.extend(x,true*program.TICK_NS+30_000_000,latency_ns=1_000_000_000),true)
        with self.assertRaises(program.Discontinuity):
            unwrap.extend(x,true*program.TICK_NS+5_000_000_000,latency_ns=1_000_000_000)

    def test_gap_beyond_the_ambiguity_margin_is_refused(self):
        unwrap=program.Unwrap(0)
        with self.assertRaises(program.Discontinuity):
            unwrap.extend(123,50_000*SECOND,anchor=True)
        value=unwrap.rebase(123,50_000*SECOND)
        self.assertEqual(program.tick(123),value&program.MASK)


class CaptureTest(unittest.TestCase):
    def test_wraps_missing_pulse_and_unanswered_marker_are_counted_not_repaired(self):
        lines,truth=synthetic(seconds=400,skip={100},drop={7})
        loaded=capture.load(lines)
        self.assertEqual([e['tick'] for e in loaded['edges']],[p['tick'] for p in truth['pulses']])
        self.assertGreater(loaded['edges'][-1]['tick'],2*program.WRAP_TICKS)
        self.assertEqual([m['tick'] for m in loaded['marks']],[m['tick'] for m in truth['marks']])
        self.assertEqual(len(loaded['misses']),1)
        self.assertEqual(loaded['counts']['paired'],len(truth['pulses']))
        self.assertEqual(loaded['counts']['segments'],1)
        report,rows=analyse.analyse(lines)
        self.assertEqual(report['counts']['missing_slots'],1)
        self.assertEqual(sum(r['slots']==2 for r in rows),1)
        self.assertEqual(report['counts']['misses'],1)
        self.assertTrue(report['capture_quality_pass'])

    def test_partial_final_line_and_kernel_sequence_gap_are_issues(self):
        lines,_=synthetic(seconds=40)
        lines=[l for l in lines if '#710"' not in l][:-1]+['{"t":"edge","x":12']
        report,_=analyse.analyse(lines)
        self.assertEqual(report['issues']['malformed_line'],1)
        self.assertEqual(report['issues']['kernel_sequence_gap'],1)
        self.assertEqual(report['issues']['no_end_record'],1)
        self.assertFalse(report['capture_quality_pass'])
        self.assertFalse(report['terminal']['available'])

    def test_edges_read_after_a_reader_stall_are_not_placed(self):
        lines,_=synthetic(seconds=20)
        records=[json.loads(l) for l in lines]
        late=dict(t='edge',x=records[-2]['x'] if 'x' in records[-2] else 1,raw_ns=records[-1]['stopped_raw_ns']+200*SECOND)
        loaded=capture.load(lines[:-1]+[json.dumps(late),lines[-1]])
        self.assertEqual(loaded['counts']['unplaced_edges'],1)
        self.assertIsNone(loaded['edges'][-1]['cycle'])

    def test_kernel_assertion_is_parsed_as_exact_integers(self):
        self.assertEqual(capture.assert_ns('1793680601.000000123#456'),(1793680601000000123,456))
        for bad in ('1793680601.123#4','x.000000001#1','1.000000001'):
            with self.assertRaises(ValueError):capture.assert_ns(bad)


class MappingTest(unittest.TestCase):
    def test_estimate_carries_the_bracket_asymmetry_and_truth_stays_inside_the_bracket(self):
        lines,truth=synthetic(seconds=120,fraction=0.6,put_ns=10_000)
        report,rows=analyse.analyse(lines)
        errors=[r['centred_phase_ns'] for r in rows if r['centred_phase_ns'] is not None]
        self.assertEqual(len(errors),len(truth['pulses']))
        # Event at 60% of a 10 us bracket: the midpoint estimate is 1 us early.
        self.assertAlmostEqual(sum(errors)/len(errors),-1000,delta=60)
        self.assertLess(max(errors)-min(errors),120)
        self.assertTrue(all(abs(e)<=r['half_bracket_ns'] for e,r in zip(errors,rows)))
        self.assertAlmostEqual(report['markers']['pio_rate_ppm']['mean_ns'],49.0,delta=0.05)

    def test_wide_bracket_is_a_separate_population_with_its_own_bias(self):
        lines,_=synthetic(seconds=60,fraction=0.6,put_ns=10_000,get_ns=20_000)
        report,_=analyse.analyse(lines,bracket='wide')
        # Midpoint of a 30 us bracket is 15 us; the event was at 6 us, so mapped edges read 9 us late.
        self.assertAlmostEqual(report['phases']['all']['centred_phase_ns']['mean_ns'],9000,delta=60)
        self.assertEqual(report['markers']['half_bracket_used']['mean_ns'],15_000)

    def test_causal_estimate_uses_only_earlier_markers_and_waits_for_warmup(self):
        lines,_=synthetic(seconds=60)
        loaded=capture.load(lines);marks=loaded['marks'];edge=loaded['edges'][30]
        full=mapping.Map(marks);before=mapping.Map([m for m in marks if m['cycle']<edge['cycle']])
        self.assertEqual(full.at(edge['cycle'],causal=True),before.at(edge['cycle'],causal=True))
        self.assertIsNone(full.at(loaded['edges'][0]['cycle'],causal=True))
        self.assertIsNotNone(full.at(loaded['edges'][0]['cycle'],causal=False))

    def test_stale_markers_and_other_segments_give_no_estimate(self):
        lines,_=synthetic(seconds=60)
        loaded=capture.load(lines);marks=loaded['marks'][:40]
        far=marks[-1]['cycle']+10*200_000_000
        self.assertIsNone(mapping.Map(marks).at(far,causal=True))
        split=[dict(m,segment=0 if i<20 else 1) for i,m in enumerate(marks)]
        by=mapping.maps(split)
        self.assertEqual(sorted(by),[0,1])
        self.assertEqual(len(by[0].cycles),20)

    def test_random_bracket_noise_averages_but_does_not_remove_bias(self):
        rng=random.Random(4);noise=[rng.randrange(0,2000) for _ in range(2000)]
        lines,_=synthetic(seconds=300,fraction=0.6,latency=lambda i:noise[i])
        report,_=analyse.analyse(lines)
        phase=report['phases']['all']['centred_phase_ns']
        self.assertLess(phase['centered_sd_ns'],60)
        self.assertAlmostEqual(phase['mean_ns'],-1100,delta=100)


class DirectMarkerTest(unittest.TestCase):
    def test_direct_markers_are_preferred_and_carry_a_far_smaller_bracket(self):
        lines,truth=synthetic(seconds=120,direct=True)
        report,rows=analyse.analyse(lines)
        self.assertEqual(report['marker_source'],'direct')
        self.assertEqual(report['counts']['usable_direct_marks'],len(truth['direct']))
        phase=report['phases']['all']['centred_phase_ns']
        # Event at 45% of a 1.2 us bracket: the midpoint reads 60 ns late.
        self.assertAlmostEqual(phase['mean_ns'],60,delta=45)
        self.assertEqual(report['markers']['half_bracket_used']['mean_ns'],600)
        self.assertTrue(all(abs(r['centred_phase_ns'])<=r['half_bracket_ns'] for r in rows if r['centred_phase_ns'] is not None))
        self.assertTrue(report['capture_quality_pass'])

    def test_marker_kinds_are_never_mixed_and_firmware_only_is_a_separate_population(self):
        lines,_=synthetic(seconds=120,direct=True)
        firmware,_=analyse.analyse(lines,markers='mailbox')
        self.assertEqual(firmware['marker_source'],'mailbox')
        self.assertEqual(firmware['markers']['half_bracket_used']['mean_ns'],5000)
        self.assertAlmostEqual(firmware['phases']['all']['centred_phase_ns']['mean_ns'],-1000,delta=80)
        loaded=capture.load(lines)
        self.assertEqual({m['via'] for m in mapping.select(loaded['marks'],'direct')},{'direct'})
        self.assertEqual(len(mapping.select(loaded['marks'],'mailbox'))+len(mapping.select(loaded['marks'],'direct')),len(loaded['marks']))

    def test_cross_check_locates_the_firmware_event_inside_its_request(self):
        lines,_=synthetic(seconds=200,direct=True,fraction=0.3)
        check=analyse.analyse(lines)[0]['markers']['firmware_cross_check']
        self.assertGreaterEqual(check['event_permille_of_put_bracket']['n'],15)
        # Truth is 30%; the direct midpoint is 60 ns late, 0.6% of the 10 us request.
        self.assertAlmostEqual(check['event_permille_of_put_bracket']['mean_ns'],306,delta=8)

    def test_garbage_direct_read_is_rejected_without_breaking_the_segment(self):
        lines,truth=synthetic(seconds=60,direct=True,garbage={20})
        loaded=capture.load(lines)
        self.assertEqual(loaded['counts']['direct_rejected'],1)
        self.assertEqual(loaded['counts']['segments'],1)
        self.assertEqual(loaded['counts']['direct_marks'],len(truth['direct'])-1)
        self.assertEqual([e['tick'] for e in loaded['edges']],[p['tick'] for p in truth['pulses']])
        report,_=analyse.analyse(lines)
        self.assertEqual(report['issues']['direct_mark_rejected'],1)
        self.assertFalse(report['capture_quality_pass'])

    def test_late_direct_reply_keeps_its_label_but_is_not_mapped(self):
        lines,truth=synthetic(seconds=60,direct=True,slow={15,16})
        report,_=analyse.analyse(lines)
        self.assertEqual(report['counts']['direct_late'],2)
        self.assertEqual(report['counts']['usable_direct_marks'],len(truth['direct'])-2)
        self.assertEqual(report['issues']['direct_reply_late'],2)
        self.assertTrue(report['capture_quality_pass'])

    def test_feed_switches_to_direct_markers_and_says_so(self):
        lines,_=synthetic(seconds=60,direct=True)
        sent=[];feed=chrony_sock.Feed(sent.append);made=[r for r in (feed.line(l) for l in lines) if r]
        self.assertEqual(feed.via,'direct')
        self.assertTrue(made and all(m['markers']=='direct' and m['half_bracket_ns']==600 for m in made))
        self.assertTrue(all(m['via']=='direct' for m in feed.marks))

    def test_captures_without_a_marker_kind_are_firmware_markers(self):
        lines,_=synthetic(seconds=40)
        report,_=analyse.analyse(lines)
        self.assertEqual(report['marker_source'],'mailbox')
        self.assertEqual(report['counts']['usable_direct_marks'],0)
        self.assertEqual(report['markers']['direct_bracket'],dict(n=0))

    def test_fifo_window_comes_from_the_kernel_resource_list_or_is_refused(self):
        listing='1f000d0000-1f000dbfff : 1f000d0000.gpio gpio@d0000\n  1f00178000-1f0017801f : 1f00178000.pio pio@178000\n'
        original=live.read
        try:
            live.read=lambda path:listing
            self.assertEqual(live.fifo_window(),0x1f00178000)
            for bad in ('1f000d0000-1f000dbfff : 1f000d0000.gpio gpio@d0000','1f00178000-1f00178fff : 1f00178000.pio pio@178000',listing*2):
                live.read=lambda path,bad=bad:bad
                with self.assertRaises(ValueError):live.fifo_window()
        finally:live.read=original


class StabilityTest(unittest.TestCase):
    def test_white_phase_noise_matches_theory(self):
        rng=random.Random(1);sigma=40.0;phase=[rng.gauss(0,sigma) for _ in range(20000)]
        rows=stability.allan(phase,[1,4,16])
        for row in rows:
            self.assertAlmostEqual(row['adev'],math.sqrt(3)*sigma/(row['tau_s']*SECOND),delta=0.04*math.sqrt(3)*sigma/(row['tau_s']*SECOND))
        first=stability.modified(phase,[1])[0]
        self.assertAlmostEqual(first['mdev'],rows[0]['adev'],delta=1e-12)
        self.assertAlmostEqual(first['tdev_ns'],sigma,delta=2)

    def test_constant_rate_offset_has_zero_deviation(self):
        phase=[-49_000*i for i in range(500)]
        self.assertTrue(all(row['adev']==0 for row in stability.allan(phase)))

    def test_missing_pulses_reduce_the_count_and_are_never_interpolated(self):
        phase=[float(i%7) for i in range(200)];gapped=list(phase);gapped[50]=None
        complete=stability.allan(phase,[1])[0];holed=stability.allan(gapped,[1])[0]
        self.assertEqual(complete['n'],198);self.assertEqual(holed['n'],195)
        self.assertEqual(stability.modified(gapped,[2])[0]['n'],stability.modified(phase,[2])[0]['n']-6)
        self.assertEqual(stability.mtie(gapped,[1])[0]['n'],stability.mtie(phase,[1])[0]['n']-2)

    def test_mtie_is_the_largest_excursion_in_any_window(self):
        phase=[0]*50+[100]+[0]*50+[10*i for i in range(20)]
        rows={r['tau_s']:r['mtie_ns'] for r in stability.mtie(phase,[1,2,8])}
        self.assertEqual(rows,{1:100,2:100,8:100})
        self.assertEqual(stability.mtie([0,5,20,45,80,125],[2])[0]['mtie_ns'],80)

    def test_summary_keeps_every_tail_with_strict_exceedance(self):
        result=stability.summary([0]*98+[1000,-5001])
        self.assertEqual(result['n'],100)
        self.assertEqual(result['centered_abs_over_ns']['5000'],0)   # centred value is 4960.99
        self.assertEqual(result['centered_abs_over_ns']['1000'],2)
        self.assertEqual(stability.summary([]),dict(n=0))

    def test_blocks_skip_incomplete_windows(self):
        result=stability.blocks([1.0,3.0]*60+[None]+[2.0]*59,size=60)
        self.assertEqual(result['blocks'],2)
        self.assertEqual(result['sd_median_ns'],1.0)


class ChronyTest(unittest.TestCase):
    def test_sample_layout_and_sign_match_chrony_sock(self):
        datagram=chrony_sock.pack(1_793_680_601_000_000_123,-123)
        seconds,micros,offset,pulse,leap,pad,magic=struct.unpack(chrony_sock.FORMAT,datagram)
        if struct.calcsize('@l')==8:self.assertEqual(len(datagram),40)
        self.assertEqual((seconds,micros,pulse,leap,pad,magic),(1_793_680_601,0,0,0,0,0x534f434b))
        self.assertAlmostEqual(offset,-123e-9,delta=1e-15)   # clock ahead of the pulse: true minus system is negative

    def test_feed_sends_causal_full_samples_after_warmup(self):
        lines,truth=synthetic(seconds=60,jitter=lambda k:(-30,0,30)[k%3])
        sent=[];feed=chrony_sock.Feed(sent.append);results=[feed.line(l) for l in lines]
        made=[r for r in results if r]
        self.assertEqual(feed.counts['sent'],len(sent));self.assertEqual(len(made),len(sent))
        self.assertGreater(feed.counts['warmup'],0)
        self.assertEqual(feed.counts['sent']+feed.counts['warmup'],len(truth['pulses']))
        rows=analyse.analyse(lines)[1];causal=[r['causal_phase_ns'] for r in rows if r['causal_phase_ns'] is not None]
        self.assertEqual([m['phase_ns'] for m in made],causal)
        for datagram,row in zip(sent,made):
            fields=struct.unpack(chrony_sock.FORMAT,datagram)
            self.assertEqual(fields[3],0)                           # never the pulse form
            self.assertAlmostEqual(fields[2],-row['phase_ns']*1e-9,delta=1e-12)
            self.assertLess(abs(fields[0]*SECOND+fields[1]*1000-row['system_ns']),1000)

    def test_coarse_phase_is_withheld_and_send_errors_are_counted(self):
        lines,_=synthetic(seconds=40,jitter=lambda k:200_000_000)
        feed=chrony_sock.Feed(lambda d:None)
        for l in lines:feed.line(l)
        self.assertEqual(feed.counts['sent'],0);self.assertGreater(feed.counts['coarse'],0)
        def refuse(datagram):raise OSError('no socket')
        feed=chrony_sock.Feed(refuse)
        for l in synthetic(seconds=40)[0]:feed.line(l)
        self.assertEqual(feed.counts['sent'],0);self.assertGreater(feed.counts['send_errors'],0)

    def test_live_parser_keeps_no_growing_lists(self):
        feed=chrony_sock.Feed(lambda d:None,keep=32)
        for l in synthetic(seconds=120)[0]:feed.line(l)
        self.assertEqual(len(feed.marks),32)
        self.assertEqual(feed.parser.out['edges'],[]);self.assertEqual(feed.parser.out['marks'],[])


class ReportTest(unittest.TestCase):
    def test_denominators_match_within_a_population_and_csv_marks_unknowns_blank(self):
        lines,_=synthetic(seconds=90,irq=lambda k:5000+(k*37)%900)
        report,rows=analyse.analyse(lines)
        phases=report['phases']['all']
        self.assertEqual({phases[k]['n'] for k in ('kernel_phase_ns','causal_phase_ns','centred_phase_ns','kernel_minus_pio_ns')},{phases['n']})
        self.assertAlmostEqual(phases['kernel_minus_pio_ns']['mean_ns'],5000+450+1000,delta=120)
        self.assertEqual(report['terminal']['edges_lost_in_fifo'],0)
        self.assertEqual(len(report['hourly']),1)
        self.assertGreaterEqual(len(report['stability']['pio']['allan']),4)
        json.dumps(report,allow_nan=False)
        stream=io.StringIO();analyse.write_csv(rows,stream);table=stream.getvalue().splitlines()
        self.assertEqual(table[0].split(','),list(analyse.COLUMNS))
        self.assertEqual(len(table),len(rows)+1)
        self.assertEqual(table[1].split(',')[analyse.COLUMNS.index('pio_period_error_ns')],'')

    def test_status_lines_define_a_separate_eligible_population(self):
        lines,_=synthetic(seconds=60)
        status=[json.dumps(dict(t='status',raw_ns=RAW0+i*SECOND,eligible=i<30,cohort='a' if i<45 else 'b')) for i in range(60)]
        report,rows=analyse.analyse(lines[:-1]+status+lines[-1:])
        self.assertEqual(report['counts']['status_samples'],60)
        self.assertEqual(report['counts']['cohort_changes'],1)
        self.assertLess(report['periods']['eligible']['n'],report['periods']['all']['n'])
        self.assertGreater(report['periods']['eligible']['n'],20)

    def test_interval_across_withdrawn_pulses_is_a_gap_in_both_series(self):
        lines,_=synthetic(seconds=200,skip=set(range(60,130)))
        report,rows=analyse.analyse(lines)
        self.assertEqual(report['counts']['missing_slots'],70)
        gap=[r for r in rows if r['slots']==71]
        self.assertEqual(len(gap),1)
        self.assertIsNone(gap[0]['kernel_period_error_ns']);self.assertIsNone(gap[0]['pio_period_error_ns'])
        self.assertTrue(all(abs(r['kernel_period_error_ns'])<1000 for r in rows if r['kernel_period_error_ns'] is not None))
        self.assertEqual(report['periods']['all']['n'],sum(r['slots']==1 for r in rows))
        self.assertEqual(report['counts']['segments'],1)

    def test_fifo_loss_fails_the_quality_gate(self):
        lines,_=synthetic(seconds=30)
        end=json.loads(lines[-1]);end['terminal_y_pps']-=2
        report,_=analyse.analyse(lines[:-1]+[json.dumps(end)])
        self.assertEqual(report['terminal']['edges_lost_in_fifo'],2)
        self.assertFalse(report['capture_quality_pass'])


class RunnerTest(unittest.TestCase):
    def run_child(self,script,**options):
        with tempfile.TemporaryDirectory() as folder:
            path=Path(folder)/'capture.jsonl'
            counts=live.run_reader([sys.executable,'-c',script],path,**options)
            return counts,path.read_bytes(),path.with_suffix('.stderr').read_bytes()

    def test_lines_are_teed_with_status_and_a_partial_tail_is_kept(self):
        script="import sys,time\nfor i in range(3):\n print('{\"t\":\"orphan\",\"n\":%d}'%i,flush=True);time.sleep(0.3)\nsys.stdout.write('{\"t\":\"edge\"');sys.stderr.write('note')"
        counts,data,err=self.run_child(script,status=lambda:dict(t='status',eligible=True),status_period_s=0.2)
        lines=data.decode().splitlines()
        self.assertEqual([l for l in lines if 'orphan' in l],['{"t":"orphan","n":%d}'%i for i in range(3)])
        self.assertEqual(lines[-1],'{"t":"edge"')
        self.assertGreaterEqual(counts['status'],2)
        self.assertEqual(counts['lines'],len(lines));self.assertEqual(counts['bytes'],len(data))
        import hashlib
        self.assertEqual(counts['sha256'],hashlib.sha256(data).hexdigest())
        self.assertEqual((counts['returncode'],err),(0,b'note'))

    def test_feed_failure_never_interrupts_the_capture(self):
        class Broken:
            counts={}
            def line(self,text):raise RuntimeError('feed bug')
        counts,data,_=self.run_child("print('a');print('b')",feed=Broken())
        self.assertEqual(counts['feed_errors'],2);self.assertEqual(data,b'a\nb\n')

    def test_stop_is_forwarded_once_and_output_until_exit_is_kept(self):
        script="import signal,time\nsignal.signal(signal.SIGTERM,lambda *a:(print('end',flush=True),exit(0)))\nprint('start',flush=True)\ntime.sleep(30)"
        seen=[]
        def stop():seen.append(1);return len(seen)>3
        counts,data,_=self.run_child(script,stop=stop)
        self.assertTrue(counts['forwarded_stop']);self.assertEqual(data,b'start\nend\n')

    def test_existing_capture_file_is_never_overwritten(self):
        with tempfile.TemporaryDirectory() as folder:
            path=Path(folder)/'capture.jsonl';path.write_text('kept')
            with self.assertRaises(FileExistsError):live.run_reader([sys.executable,'-c','print(1)'],path)
            self.assertEqual(path.read_text(),'kept')


class PayloadTest(unittest.TestCase):
    def test_concatenated_target_source_defines_the_entry_points_without_imports_of_this_package(self):
        source=shadow.payload();scope={'__name__':'__main__','PARAMS':{}}
        self.assertNotIn('gateways.pi5',source)
        exec(compile(source,'<payload>','exec'),scope)
        for name in ('main','run_detached','Feed','Map','Parser','Unwrap'):self.assertIn(name,scope)
        with self.assertRaises(ValueError):scope['main'](dict(action='status',name='../etc'))
        with self.assertRaises(ValueError):scope['main'](dict(action='pilot',name='a',seconds=901))

    def test_reader_words_match_the_modelled_program(self):
        text=(Path(shadow.HERE)/'reader.c').read_text().split('static const uint16_t code[22]={',1)[1].split('};',1)[0]
        import re
        self.assertEqual(tuple(int(v,16) for v in re.findall(r'0x[0-9a-f]+',text)),program.WORDS)

    def test_reports_are_confined_to_unused_ignored_artifacts(self):
        with self.assertRaises(ValueError):shadow.new_file(Path(shadow.ROOT)/'gateways/pi5/pio/report.json')
        with self.assertRaises(ValueError):shadow.new_file(Path(shadow.ROOT)/'artifacts/no-such-directory/report.json')


if __name__=='__main__':unittest.main()
