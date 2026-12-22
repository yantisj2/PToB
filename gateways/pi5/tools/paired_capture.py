#!/usr/bin/env python3
"""Analyse a saved Raspberry Pi BLE/Ethernet comparison offline. Jonathan Yantis. MIT."""

import argparse
import csv
import hashlib
import json
import math
import os
from pathlib import Path
import re
from statistics import fmean, median
import sys

from pps_capture import statistics, timestamp

NS = 1_000_000_000
PTP_SAMPLE = re.compile(
    r'ptp4l\[([0-9.]+)\]: master offset\s+(-?\d+) s(\d+)\s+freq\s+([+-]?\d+)\s+path delay\s+(-?\d+)')
PHASE_FIELDS = ('run_second', 'utc_ms', 'gpio_nominal_utc_second', 'local_pps_disciplined', 'ptp_peer_verified',
                'ptob_minus_gps_phc_ns', 'phc_read_bracket_ns', 'ptp_receive_offset_ns',
                'peer_mean_delay_ns', 'ptob_gpio_phase_ns', 'gps_gpio_phase_ns',
                'mhat_fit_rms_ns', 'mhat_drift_ppb', 'chrony_tracking_rms_ns', 'admitted_source_age_s')


def numeric(value):
    if isinstance(value, bool):
        return None
    try:
        n = float(value)
    except (ValueError, TypeError, OverflowError):
        return None
    return n if math.isfinite(n) else None


def summarize(values):
    values = [v for value in values if (v := numeric(value)) is not None]
    result = statistics(values)
    if values:
        absolute = sorted(map(abs, values))
        center = result['mean_ns']
        result.update(median_ns=median(values), p95_abs_ns=absolute[math.ceil(.95*len(values))-1],
                      centered_rms_ns=math.sqrt(fmean((v-center)**2 for v in values)),
                      min_ns=min(values), max_ns=max(values))
    return result


def gpio_edges(path, begin_ms, end_ms):
    edges = {}
    errors = []
    sequence_skips = 0
    previous = None
    for line in path.read_text().splitlines():
        row = json.loads(line)
        if 'error' in row:
            errors.append(row)
            continue
        tick, seq = timestamp(row['assertion'])
        if row.get('seed') or not begin_ms*1_000_000 <= tick < end_ms*1_000_000:
            continue
        slot = (tick+NS//2)//NS
        if slot in edges:
            errors.append({'reused_nominal_second': slot, 'sequence': seq})
            continue
        if previous is not None and seq > previous+1:
            sequence_skips += seq-previous-1
        if previous is not None and seq <= previous:
            errors.append({'sequence_not_advancing': seq, 'previous': previous})
        previous = seq
        edges[slot] = tick-slot*NS
    return edges, sequence_skips, errors


def native_ptp(path, begin_boot_s, seconds, offset_s):
    events = []
    for line in path.read_text().splitlines():
        match = PTP_SAMPLE.search(line)
        if not match:
            continue
        tick, offset, servo, freq, delay = match.groups()
        since_begin = float(tick)+offset_s-begin_boot_s
        if 0 <= since_begin < seconds:
            events.append((since_begin, int(offset), int(servo), int(freq), int(delay)))
    return events


def safe_span(rows):
    return max((b['boot_s']-a['boot_s'] for a,b in zip(rows,rows[1:])), default=0)


def window_changes(rows):
    values = [r.get('origin') for r in rows if r.get('origin') is not None]
    return sum(a!=b for a,b in zip(values,values[1:]))


def packet_counters(rows):
    counters = ('rx', 'authenticated', 'rejected', 'pps_emitted', 'pps_rejected')
    result = {}
    for key in counters:
        vals = [(row.get('receiver') or {}).get(key) for row in rows]
        values = [v for v in vals if type(v) is int]
        if values:
            result[key] = {'first':values[0], 'last':values[-1], 'observations':len(values),
                           'delta':values[-1]-values[0], 'reversals':sum(a>b for a,b in zip(values,values[1:]))}
    return result


def nominal_slots(begin_ms, end_ms):
    return max(0,(end_ms+999)//1000-(begin_ms+999)//1000)


def analyse(args):
    names = ('client', 'server', 'client_gpio', 'server_gpio', 'ptp_log')
    files = {k:getattr(args,k) for k in names}
    client, server = (json.loads(files[name].read_text()) for name in ('client','server'))
    if (client.get('role'),client.get('profile'),server.get('role'),server.get('profile')) != ('client','ble','server','gps'):
        raise ValueError('expected a PToB client and a GPS server')
    if client.get('run') != server.get('run') or client.get('mode') != 'L2/P2P' or server.get('mode') != 'L2/P2P':
        raise ValueError('run identities or transports do not match')

    restored = all(r.get('restore')=='verified' for r in (client,server))
    capture = dict(schema=1, run=client['run'], duration_requested_s=args.seconds, restored=restored,
                   source_files={name:{'filename':path.name,'sha256':hashlib.sha256(path.read_bytes()).hexdigest()}
                                 for name,path in files.items()},
                   observer_errors={p:r['error'] for p,r in (('ble',client),('gps',server)) if r.get('error')},
                   limits=['The PToB system and GPS Ethernet path use separate clock references.',
                           'The same-Pi comparison includes the BLE timing path, reference differences, Ethernet transfer, '
                           'and midpoint read uncertainty.',
                           'GPIO phase is relative to each local disciplined system clock.',
                           'The PTP servo offset and M-HAT model residual are internal estimates.',
                           'A clean steady-state run does not establish independent UTC accuracy, link asymmetry, '
                           'RF coverage, power, or failover.'])
    begin_ms=client.get('qualified_start_ms')
    begin_boot=client.get('qualified_start_boot_s')
    if begin_ms is None or begin_boot is None:
        capture.update(passed=False, failures=['Paired timing never acquired'], observations={})
        return capture, []

    elapsed=client['end_boottime_s']-begin_boot
    duration=min(elapsed,args.seconds)
    end_ms=begin_ms+round(duration*1000)
    server_last=server['samples'][-1] if server['samples'] else None
    if server_last is None:
        gps_end_ms=begin_ms
    else:
        tail_ms=round(1000*(server['end_boottime_s']-server_last['boot_s']))
        gps_end_ms=max(begin_ms,min(end_ms,server_last['t_ms']+tail_ms))
    expected_client_slots=nominal_slots(begin_ms,end_ms)
    expected_server_slots=nominal_slots(begin_ms,gps_end_ms)
    # The local CLOCK_BOOTTIME clock defines the fixed interval. Comparable GPS
    # observations are selected by their recorded UTC milliseconds.
    sampled=[r for r in client['samples'] if 0 <= r['boot_s']-begin_boot < args.seconds]
    gps=[r for r in server['samples'] if begin_ms <= r.get('t_ms',0) < end_ms]
    pps_ble,ble_skips,ble_errors=gpio_edges(files['client_gpio'],begin_ms,end_ms)
    pps_gps,gps_skips,gps_errors=gpio_edges(files['server_gpio'],begin_ms,gps_end_ms)
    native=native_ptp(files['ptp_log'],begin_boot,duration,args.ptp_monotonic_to_boottime_s)
    good=[r for r in sampled if r.get('window_eligible') and r.get('peer_verified') and r.get('local_pps_disciplined')]
    gps_good=[r for r in gps if r.get('source_guard_ready') and r.get('portState')=='MASTER' and r.get('local_pps_disciplined')]
    cross=[r for r in good if 0 <= r.get('bracket_ns',-1) <= 100_000 and numeric(r.get('residual_ns')) is not None]
    source_changes=window_changes(sampled)
    failures=[]
    if elapsed < args.seconds or not all(r.get('completed') for r in (client,server)):
        failures.append('Fixed window ended early or a bench worker failed')
    if not restored:
        failures.append('Normal clock ownership was not restored')
    if not sampled or len(good)!=len(sampled) or safe_span(sampled)>2:
        failures.append('PToB PPS or verified PTP unavailable at an observation')
    if not gps or len(gps_good)!=len(gps) or safe_span(gps)>2:
        failures.append('GPS PPS or guarded Ethernet serving unavailable at an observation')
    if (len(pps_ble)!=expected_client_slots or len(pps_gps)!=expected_server_slots
            or ble_skips or gps_skips or ble_errors or gps_errors):
        failures.append('GPIO PPS completeness check failed')
    if source_changes:
        failures.append('Authenticated BLE clock lineage changed')
    if len(cross)!=len(good):
        failures.append('A paired cross-timestamp is missing or fell outside the read bracket')
    # The 8 Hz Sync cadence can vary slightly. Preserve all native intervals and
    # fail on a whole second without a servo sample, rather than treating a
    # nominal packet count as a packet-loss measurement.
    native_intervals=[b[0]-a[0] for a,b in zip(native,native[1:])]
    if not native or any(t>1 for t in [native[0][0], *native_intervals, duration-native[-1][0]]):
        failures.append('Native PTP servo log has a gap exceeding one second')
    if any(row[2] not in (2,3) for row in native):
        failures.append('Native PTP servo left the locked state')

    row_csv=[]
    lookup={r['t_ms']:r for r in cross}
    for r in sampled:
        t_ms=r['t_ms']
        assertion=r.get('pps_assertion_ns')
        slot=(assertion+NS//2)//NS if type(assertion) is int else None
        accepted=t_ms in lookup
        chrony=numeric(r.get('chrony_rms_s'))
        row_csv.append(dict(run_second=r['boot_s']-begin_boot, utc_ms=t_ms, gpio_nominal_utc_second=slot,
            local_pps_disciplined=r.get('local_pps_disciplined'), ptp_peer_verified=r.get('peer_verified'),
            ptob_minus_gps_phc_ns=-r['residual_ns'] if accepted else None, phc_read_bracket_ns=r.get('bracket_ns'),
            ptp_receive_offset_ns=r.get('offsetFromMaster'), peer_mean_delay_ns=r.get('peerMeanPathDelay'),
            ptob_gpio_phase_ns=pps_ble.get(slot), gps_gpio_phase_ns=pps_gps.get(slot),
            mhat_fit_rms_ns=r.get('receiver_rms_ns'), mhat_drift_ppb=r.get('receiver_drift_ppb'),
            chrony_tracking_rms_ns=chrony*NS if chrony is not None else None, admitted_source_age_s=r.get('source_age_s')))
    minute_groups={}
    for row in row_csv:
        minute_groups.setdefault(int(row['run_second']//60), []).append(row['ptob_minus_gps_phc_ns'])

    capture.update(passed=not failures, failures=failures, qualified_start_utc_ms=begin_ms, observed_client_duration_s=elapsed,
        unrun_tail_s=max(0,args.seconds-elapsed),
        observations=dict(client_samples=len(sampled), client_eligible=len(good), client_max_sample_interval_s=safe_span(sampled),
                          server_samples=len(gps), server_eligible=len(gps_good), server_max_sample_interval_s=safe_span(gps),
                          client_acquisition_samples=sum(r['boot_s']<begin_boot for r in client['samples']),
                          source_changes=source_changes, client_gpio_observation_slots=expected_client_slots,
                          server_gpio_observation_slots=expected_server_slots,
                          server_observer_ended_early_s=(end_ms-gps_end_ms)/1000,
                          pps_missing_client=max(0,expected_client_slots-len(pps_ble)),
                          pps_missing_server=max(0,expected_server_slots-len(pps_gps)), client_observer_sequence_skips=ble_skips,
                          server_observer_sequence_skips=gps_skips, client_gpio_errors=ble_errors, server_gpio_errors=gps_errors,
                          ptp_native_samples=len(native), ptp_native_max_interval_s=max(native_intervals,default=None),
                          ptp_native_servo_states={str(s):sum(row[2]==s for row in native) for s in {row[2] for row in native}}),
        metrics=dict(ptob_minus_gps_phc=summarize([-r['residual_ns'] for r in cross]),
                     receiver_phc_read_bracket=summarize([r.get('bracket_ns') for r in cross]),
                     gps_system_to_phc_midpoint=summarize([r.get('residual_ns') for r in gps_good]),
                     gps_phc_read_bracket=summarize([r.get('bracket_ns') for r in gps_good]),
                     ptp_1hz_receive_offset=summarize([r.get('offsetFromMaster') for r in good]),
                     ptp_native_receive_offset=summarize([row[1] for row in native]),
                     ptp_1hz_peer_delay=summarize([r.get('peerMeanPathDelay') for r in good]),
                     ptob_gpio_phase=summarize(list(pps_ble.values())), gps_gpio_phase=summarize(list(pps_gps.values())),
                     mhat_fit_rms=summarize([r.get('receiver_rms_ns') for r in sampled]),
                     ptob_chrony_tracking_rms=summarize([row['chrony_tracking_rms_ns'] for row in row_csv])),
        minute_clock_difference=[dict(minute=i,**summarize(values)) for i,values in sorted(minute_groups.items())],
        mhat_counters=packet_counters(sampled))
    return capture, row_csv


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    for name in ('client','server','client-gpio','server-gpio','ptp-log','out','csv'):
        parser.add_argument('--'+name,type=Path,required=True)
    parser.add_argument('--seconds',type=int,default=1800)
    parser.add_argument('--ptp-monotonic-to-boottime-s',type=float,required=True,
                        help='Measured CLOCK_BOOTTIME minus CLOCK_MONOTONIC on the receiving Pi')
    args=parser.parse_args()
    if args.seconds<1 or not math.isfinite(args.ptp_monotonic_to_boottime_s):
        parser.error('choose a positive duration and finite measured clock offset')
    root=Path(__file__).resolve().parents[3]/'artifacts'
    if args.out.resolve()==args.csv.resolve() or any(p.exists() or not p.resolve().is_relative_to(root) for p in (args.out,args.csv)):
        parser.error('choose different new evidence paths under ignored artifacts/')
    result, rows=analyse(args)
    os.umask(0o077)
    args.out.parent.mkdir(parents=True,exist_ok=True)
    args.csv.parent.mkdir(parents=True,exist_ok=True)
    with args.out.open('x') as stream:
        json.dump(result,stream,indent=2,allow_nan=False)
        stream.write('\n')
    with args.csv.open('x') as stream:
        writer=csv.DictWriter(stream,fieldnames=PHASE_FIELDS)
        writer.writeheader()
        writer.writerows(rows)
    print(json.dumps({'passed':result['passed'],'failures':result['failures'],'observations':result['observations'],
                      'report':str(args.out)},indent=2))
    return not result['passed']


if __name__=='__main__':
    sys.exit(main())
