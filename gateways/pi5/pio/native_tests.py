#!/usr/bin/env python3
"""Offline native reader checks against a virtual-time host model.

Copyright (c) 2026 Jonathan Yantis. MIT. No /dev/pio0, SSH, GPIO or clock is
opened. The model's latencies and rates are invented; passing shows the
reader's bookkeeping is right, not how a Raspberry Pi behaves.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import signal
import subprocess
import sys
import time

ROOT=Path(__file__).resolve().parents[3]
sys.path.insert(0,str(ROOT))
from gateways.pi5.pio import analyse,capture,chrony_sock,live,program

HERE=Path(__file__).resolve().parent


def main():
    p=argparse.ArgumentParser(description=__doc__);p.add_argument('--out',type=Path,required=True)
    # AddressSanitizer's own start-up deadlocks on some macOS releases before
    # main runs, so it is opt-in: --sanitizer address,undefined.
    p.add_argument('--sanitizer',default='undefined');a=p.parse_args();out=a.out.resolve()
    if not out.is_relative_to(ROOT/'artifacts'):raise ValueError('output must be ignored artifacts/')
    out.parent.mkdir(parents=True,exist_ok=True);out.mkdir(mode=0o700)
    cc=shutil.which('cc')
    if not cc:raise RuntimeError('public C compiler required')
    sources=[str(HERE/'reader.c'),str(HERE/'tests/fake_pio.c')];cases=[];commands={}
    def build(name,extra=()):
        cmd=[cc,'-std=c11','-Wall','-Wextra','-Werror','-O2','-DPTOB_PIO_FAKE','-I'+str(HERE/'tests'),*extra,*sources,'-o',str(out/name),'-lm']
        b=subprocess.run(cmd,capture_output=True,text=True,timeout=60);(out/(name+'.build.log')).write_text(b.stdout+b.stderr)
        if b.returncode:raise RuntimeError('native compile failed; see '+name+'.build.log')
        commands[name]=cmd;return str(out/name)
    reader=build('reader-model');checked=build('reader-model-sanitized',('-g','-fsanitize='+a.sanitizer,'-fno-sanitize-recover=all'))
    def run(name,seconds,binary=reader,marker=500,direct=False,gpio=None,**env):
        truth=out/(name+'.truth.jsonl')
        argv=[binary,str(seconds),str(marker),'/sys/model/assert']
        if direct or gpio is not None:
            argv.append('1f00178000' if direct else '-')
        if gpio is not None:
            argv.append(str(gpio))
        r=subprocess.run(argv,capture_output=True,text=True,timeout=120,
                         env=dict(os.environ,PTOB_FAKE_TRUTH=str(truth),**{k:str(v) for k,v in env.items()}))
        (out/(name+'.jsonl')).write_text(r.stdout);(out/(name+'.stderr')).write_text(r.stderr)
        facts=[json.loads(l) for l in truth.read_text().splitlines()] if truth.exists() else []
        return r,r.stdout.splitlines(),facts

    for argv in ([],['60','500'],['0','500','-'],['60','333','-'],['691201','500','-'],
                 ['60','500','-','zz'],['60','500','-','1f00178000','x'],['60','500','-','1f00178000','6']):
        r=subprocess.run([reader,*argv],capture_output=True,text=True,timeout=10)
        assert r.returncode==2 and not r.stdout and 'usage' in r.stderr,argv
    cases.append('invalid_arguments_refused_before_any_device_access')

    r,lines,_=run('gps_gpio6',10,gpio=6,PTOB_FAKE_JMP_GPIO=6)
    assert r.returncode==0 and not r.stderr,r.stderr
    assert json.loads(lines[0])['gpio']==6 and not json.loads(lines[0])['direct_requested']
    cases.append('gps_gpio6_capture_uses_the_reviewed_mailbox_input')

    for binary,label,seconds in ((reader,'two_wraps',400),(checked,'sanitized',90)):
        r,lines,facts=run(label,seconds,binary)
        assert r.returncode==0 and not r.stderr,r.stderr
        pulses=[f for f in facts if 'pulse' in f];marks=[f for f in facts if 'mark' in f]
        loaded=capture.load(lines)
        assert [e['tick'] for e in loaded['edges']]==[f['tick'] for f in pulses]
        assert [m['tick'] for m in loaded['marks']]==[f['tick'] for f in marks]
        assert all(m['raw0']<f['raw_ns']<m['rawp']<m['raw1'] for m,f in zip(loaded['marks'],marks))
        report,rows=analyse.analyse(lines)
        assert report['capture_quality_pass'] and not report['issues'],report['issues']
        assert report['terminal']['counters_equal'] and report['terminal']['edges_lost_in_fifo']==0
        assert report['counts']['paired']==len(pulses)==report['counts']['mapped_centred']
        errors=[row['centred_phase_ns']-f['rt_frac_ns'] for row,f in zip(rows,pulses)]
        # The model answers at 60% of each firmware call: midpoints are biased
        # early by a tenth of the call and truth stays inside the half bracket.
        assert all(abs(e)<=row['half_bracket_ns'] for e,row in zip(errors,rows))
        assert -1300<sum(errors)/len(errors)<-700,sum(errors)/len(errors)
        assert max(errors)-min(errors)<200
        periods=[row['pio_period_error_ns'] for row in rows[1:]]
        truth_periods=[(b['tick']-a['tick'])*program.TICK_NS-1_000_000_000 for a,b in zip(pulses,pulses[1:])]
        assert periods==truth_periods
        if seconds==400:
            assert loaded['edges'][-1]['tick']>2*program.WRAP_TICKS
            assert all(abs(row['kernel_minus_pio_ns']-(f['kernel_ns']-f['rt_ns']-f['rt_frac_ns'])+e)<2
                       for row,f,e in zip(rows,pulses,errors))
        cases.append(label+'_ticks_brackets_periods_and_mapping_match_model_truth')

    for binary,label,seconds in ((reader,'direct_two_wraps',400),(checked,'direct_sanitized',90)):
        r,lines,facts=run(label,seconds,binary,direct=True)
        assert r.returncode==0 and not r.stderr,r.stderr
        pulses=[f for f in facts if 'pulse' in f];stores=[f for f in facts if 'dmark' in f][2:]   # two probe stores first
        loaded=capture.load(lines);direct=[m for m in loaded['marks'] if m['via']=='direct']
        assert loaded['direct_probe'] and loaded['direct_probe'][0]['direct_ok']
        assert [m['tick'] for m in direct]==[f['tick'] for f in stores] and all(m['popped'] for m in direct)
        assert all(m['raw0']<f['raw_ns']<m['raw1'] for m,f in zip(direct,stores))
        assert len(loaded['marks'])-len(direct)==len(direct)//10
        report,rows=analyse.analyse(lines)
        assert report['marker_source']=='direct' and report['capture_quality_pass'] and not report['issues'],report['issues']
        errors=[row['centred_phase_ns']-f['rt_frac_ns'] for row,f in zip(rows,pulses)]
        assert all(abs(e)<=row['half_bracket_ns'] for e,row in zip(errors,rows)) and max(row['half_bracket_ns'] for row in rows)<600
        assert abs(sum(errors)/len(errors))<250,sum(errors)/len(errors)
        check=report['markers']['firmware_cross_check']['event_permille_of_put_bracket']
        # The model answers a firmware request at 60% of the call.
        assert check['n']>=len(direct)//10-2 and 580<check['mean_ns']<640,check
        if seconds==400:assert loaded['edges'][-1]['tick']>2*program.WRAP_TICKS
        cases.append(label+'_direct_markers_bracket_truth_within_one_register_round_trip')

    r,lines,facts=run('direct_unavailable',60,direct=True,PTOB_FAKE_NO_DIRECT=1)
    report,_=analyse.analyse(lines)
    assert r.returncode==0 and report['marker_source']=='mailbox' and report['counts']['usable_direct_marks']==0
    assert report['direct_probe'][0]['direct_ok'] is False and report['issues']=={'direct_markers_unavailable':1}
    assert report['counts']['firmware_marks']==120 and report['capture_quality_pass']
    cases.append('failed_probe_falls_back_to_firmware_markers_at_full_rate')

    r,lines,facts=run('direct_late',60,direct=True,PTOB_FAKE_SLOW_REPLY=9)
    report,_=analyse.analyse(lines);loaded=capture.load(lines)
    late=[m for m in loaded['marks'] if m['via']=='direct' and not m['popped']]
    assert r.returncode==0 and len(late)==1 and not late[0]['usable'] and json.loads(lines[-1])['direct_late']==1
    assert late[0]['tick']==[f for f in facts if 'dmark' in f][9]['tick'] and report['counts']['direct_late']==1
    assert report['capture_quality_pass'] and report['issues']=={'direct_reply_late':1}
    cases.append('reply_slower_than_the_load_is_fetched_flagged_and_left_out_of_the_map')

    r,lines,facts=run('dropped_mark',60,PTOB_FAKE_DROP_MARK=5)
    report,_=analyse.analyse(lines)
    assert r.returncode==0 and report['counts']['misses']==1 and report['counts']['orphans']==0
    assert report['counts']['marks']==sum('mark' in f and f['answered'] for f in facts) and report['capture_quality_pass']
    cases.append('unanswered_marker_recorded_and_capture_continues')

    r,lines,facts=run('late_mark',60,PTOB_FAKE_LATE_MARK=5)
    loaded=capture.load(lines);known={f['tick'] for f in facts if 'mark' in f}
    assert r.returncode==0 and len(loaded['misses'])==1 and len(loaded['orphans'])==1
    assert {m['tick'] for m in loaded['marks']}<=known and len(loaded['marks'])==len(known)-1
    assert program.tick(loaded['orphans'][0]['x'])==[f for f in facts if 'mark' in f][5]['tick']&program.MASK
    cases.append('late_reply_becomes_an_orphan_never_the_next_marker')

    r,lines,facts=run('skipped_pulse',60,PTOB_FAKE_SKIP_PULSE=30)
    report,rows=analyse.analyse(lines)
    assert r.returncode==0 and report['counts']['missing_slots']==1 and sum(row['slots']==2 for row in rows)==1
    assert report['counts']['one_second_periods']==len(rows)-2
    cases.append('missing_pulse_is_a_gap_not_a_period_sample')

    r,lines,facts=run('device_fault',60,PTOB_FAKE_FAIL_GET=40)
    report,_=analyse.analyse(lines);end=json.loads(lines[-1])
    assert r.returncode==1 and 'PIO reader' in r.stderr and end['t']=='end' and end['rc']==1 and not end['terminal_valid']
    assert report['reader_errors'] and not report['capture_quality_pass']
    assert dict(disabled=True) in facts and facts[-1]==dict(closed=True,enabled=False)
    cases.append('device_error_disables_machines_closes_device_and_reports')

    truth=out/'stopped.truth.jsonl'
    with (out/'stopped.jsonl').open('w') as stream:
        child=subprocess.Popen([reader,'691200','500','/sys/model/assert'],stdout=stream,stderr=subprocess.PIPE,
                               env=dict(os.environ,PTOB_FAKE_TRUTH=str(truth)))
        time.sleep(0.3);child.send_signal(signal.SIGTERM);_,err=child.communicate(timeout=20)
    lines=(out/'stopped.jsonl').read_text().splitlines();end=json.loads(lines[-1])
    assert child.returncode==0 and not err and end['signal']==signal.SIGTERM and end['terminal_valid']
    assert end['terminal_x_pps']==end['terminal_x_query'] and end['edges']==(program.MASK-end['terminal_y_pps'])&program.MASK
    assert analyse.analyse(lines)[0]['capture_quality_pass']
    cases.append('stop_signal_ends_with_complete_terminal_accounting')

    sent=[];feed=chrony_sock.Feed(sent.append)
    counts=live.run_reader([reader,'120','250','/sys/model/assert'],out/'runner.jsonl',feed=feed,
                           status=lambda:dict(t='status',raw_ns=0,eligible=True))
    data=(out/'runner.jsonl').read_bytes()
    assert counts['returncode']==0 and counts['sha256']==hashlib.sha256(data).hexdigest() and not counts['feed_errors']
    assert len(sent)==feed.counts['sent']>100 and feed.counts['send_errors']==0
    cases.append('runner_tees_the_reader_and_feeds_causal_samples')

    receipt=dict(status='PASS',hardware_access=False,cases=cases,sanitizer=a.sanitizer,compiler_commands=commands,
                 source_sha256={Path(s).name:hashlib.sha256(Path(s).read_bytes()).hexdigest() for s in sources},
                 model='virtual-time behavioural model with invented latency, rate and jitter; not a Raspberry Pi measurement')
    (out/'receipt.json').write_text(json.dumps(receipt,indent=2)+'\n');print(json.dumps(receipt))


if __name__=='__main__':main()
