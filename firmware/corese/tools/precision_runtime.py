# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""Apply CoreSE's shadow witness and volatile mesh trust to the pinned receiver."""
import hashlib
import json
import subprocess
from pathlib import Path

APP = Path(__file__).resolve().parents[1]


def precision(root, *, p1_timing=False):
    root = Path(root)
    manifest = json.loads((APP / 'tools/precision_sources.json').read_text())
    # Apply only the reviewed codec delta to the historical receiver.
    contract = (APP.parent / 'w12/contracts/current_wire_v1.json').read_bytes()
    if hashlib.sha256(contract).hexdigest() != manifest['receiver']['codec_manifest_sha256']:
        raise ValueError('CoreSE receiver codec manifest changed')
    codecs = json.loads(contract)
    for name, digest in codecs['source_files'].items():
        target = root / 'firmware/w12' / name
        if hashlib.sha256(target.read_bytes()).hexdigest() != codecs['base_source_files'][name]:
            raise ValueError('Unexpected receiver codec baseline: ' + name)
        data = (APP.parent / 'w12' / name).read_bytes()
        if hashlib.sha256(data).hexdigest() != digest:
            raise ValueError('Selected receiver codec changed: ' + name)
        target.write_bytes(data)

    for name, record in manifest['files'].items():
        data = subprocess.check_output(['git', '-C', str(APP.parents[1]), 'show', manifest['commit'] + ':' + name])
        if hashlib.sha256(data).hexdigest() != record['sha256']:
            raise ValueError('Selected precision dependency changed: ' + name)
        data = data.replace(b'clock.thermal={};', b'').replace(b'clock.thermal.beta!=0||', b'')
        (root / name).write_bytes(data)

    def edit(name, old, new):
        path = root / 'firmware/w12/main' / name
        source = path.read_text()
        if source.count(old) != 1:
            raise ValueError('CoreSE receiver anchor changed: ' + old[:100])
        path.write_text(source.replace(old, new))

    # Restore only the authenticated withdrawal receive path and terminal
    # rebind fence. Keep the baseline admission timing and no relay owner.
    withdrawal = manifest['receiver']['rc7_withdrawal']
    donor = subprocess.check_output(['git', '-C', str(APP.parents[1]), 'show',
                                     withdrawal + ':firmware/w12/main/native_g1.cpp'], text=True)
    start = donor.index("#ifdef V12_R2_RX_SHADOW\n    if(row.length==190 && row.bytes[4]=='R' && row.bytes[5]=='W'){")
    packet = '    rc7_packet p{};'
    stop = donor.index(packet, start)
    edit('native_g1.cpp', 'extern "C" {\n}\nnamespace v12 {',
         'extern "C" {\n#include "rc7_withdrawal_trial.h"\n}\nnamespace v12 {')
    edit('native_g1.cpp', packet, donor[start:stop] + packet)
    edit('rc7_client.hpp', '  rc7_receiver receiver{};',
         '  rc7_path terminal_path{};\n  rc7_receiver receiver{};')
    bind = '  bool bind(const rc7_control& c,uint64_t now,uint64_t actual20){'
    edit('rc7_client.hpp', bind, bind + '\n    if(rc7_path_same(&terminal_path,&c.path))return false;')

    edit('native_r2.hpp', '#include <cstdint>',
         '#include <cstdint>\n#include "holdover_view.hpp"\n#include "rc7_path_snapshot.hpp"')
    edit('native_r2.hpp', 'struct R2Status {', '''struct R2Status {
#ifdef PTOB_CORESE
  corese::HoldoverView corese_holdover{};
  rc7_path corese_path{};
#endif''')
    edit('native_r2.hpp', 'AdvStart,Connect};', 'AdvStart,Connect,Address};')
    # Share the standby owner and the rate-only handoff without adopting the
    # watch power lifecycle or disabling the depth-three/four receive matcher.
    for name in ('native_r2.hpp', 'g1_corrected_clock.hpp'):
        path = root / 'firmware/w12/main' / name
        path.write_text(path.read_text().replace('#ifdef PTOB_TWATCH', '#if defined(PTOB_TWATCH) || defined(PTOB_CORESE)'))
    edit('g1_corrected_clock.hpp', '#include "g1_clock_prediction.hpp"',
         '#include "g1_clock_prediction.hpp"\n#include "shadow_holdover.hpp"')
    edit('g1_corrected_clock.hpp', '    quality_add(o.local,causal,causal_available);',
         '    if(corese::shadow::pair_sink)corese::shadow::pair_sink(o.local,remote,available,o.channel,quality_generation_);\n'
         '    quality_add(o.local,causal,causal_available);')

    native = root / 'firmware/w12/main/native_g1.cpp'
    source = native.read_text()
    owner, lifecycle = source.split('bool r2_init(', 1)
    # The standby PA shares controller procedure ownership with the primary PA.
    # Its cancellation fence must also run inside the asynchronous cleanup.
    prefix, cleanup = lifecycle.split('void r2_host_cleanup()', 1)
    cleanup, suffix = cleanup.split('bool reset_aux_quiet()', 1)
    watch_or_corese = '#if defined(PTOB_TWATCH) || defined(PTOB_CORESE)'
    owner = owner.replace('#ifdef PTOB_TWATCH', watch_or_corese)
    owner = owner.replace('bool watch_parent_release_pending=false;\nuint32_t watch_recovery_generation=0,watch_recovery_errors=0;',
                          '#ifdef PTOB_TWATCH\nbool watch_parent_release_pending=false;\n'
                          'uint32_t watch_recovery_generation=0,watch_recovery_errors=0;\n#endif')
    suffix = suffix.replace('#ifdef PTOB_TWATCH\n  if(watch_radio_recovery.unretired_periodic)',
                            watch_or_corese + '\n  if(watch_radio_recovery.unretired_periodic)')
    suffix = suffix.replace('#ifdef PTOB_TWATCH\n    watch_fault_current=false;',
                            watch_or_corese + '\n    watch_fault_current=false;')
    native.write_text(owner + 'bool r2_init(' + prefix + 'void r2_host_cleanup()' +
                      cleanup.replace('#ifdef PTOB_TWATCH', watch_or_corese) +
                      'bool reset_aux_quiet()' + suffix)

    # Remove superseded direct timing from both callbacks and both consumers.
    for name, gate, current, end, replacement in (
        ('native_g1.cpp', '(p.data_length!=158&&p.data_length!=190)', 'p.data_length!=190',
         '  }else if(row.length==190){', '  if(row.length==190){'),
        ('watch_standby_native.inc', '(p.data_length==158||p.data_length==190)', 'p.data_length==190',
         '  r2_relay_packet p{};', '  r2_relay_packet p{};'),
    ):
        edit(name, gate, current)
        source = (root / 'firmware/w12/main' / name).read_text()
        start = source.index('  if(row.length==158){')
        stop = source.index(end, start) + len(end)
        edit(name, source[start:stop], replacement)

    source = (root / 'firmware/w12/main/native_g1.cpp').read_text()
    edit('native_g1.cpp', source[source.index('void renew_permission('):source.index('unsigned periodic_poll(')], '')

    # Every decode and retry is bound to the actively discovered context.
    for name in ('native_g1.cpp', 'rc9_client_native.inc', 'watch_standby_native.inc'):
        path = root / 'firmware/w12/main' / name
        path.write_text(path.read_text().replace('provision.group', 'corese_group'))
    edit('native_g1.cpp', '#include "r2_bench_enrollment.h"', '''#include "r2_bench_enrollment.h"
r2_group_config corese_group=[](){auto group=provision.group;group.id=0;return group;}();''')
    edit('native_g1.cpp', '!r2_group_valid(&corese_group)', '!corese::trusted_key(provision.group)')
    edit('native_g1.cpp', 'own_address=canonical(id);',
         'own_address.type=BLE_ADDR_RANDOM;esp_fill_random(own_address.val,6);own_address.val[5]|=0xc0;')
    edit('native_g1.cpp', '#include "g1_corrected_clock.hpp"', '''#include "g1_corrected_clock.hpp"
#include "mesh_discovery.hpp"
#include "mesh_owner.hpp"
#include "status_scan.hpp"
#include "esp_heap_caps.h"
#include <new>''')
    edit('native_g1.cpp', 'G1CorrectedClock corrected_clock;', '''G1CorrectedClock corrected_clock;
corese::ShadowHoldover* corese_shadow=nullptr;
void corese_pair(uint64_t local,uint64_t remote,uint64_t available,uint8_t channel,uint32_t generation){
  corese_shadow->pair(local,remote,available,channel,generation);
}''')
    edit('native_g1.cpp', 'void begin_close(uint64_t now){if(closing)return;closing=true;',
         'void begin_close(uint64_t now){if(closing)return;closing=true;\n if(corese_shadow)corese_shadow->clear();')
    edit('native_g1.cpp', 'void changed_scope(uint64_t now,G1Reason reason,bool preserve_clock,G1ParentReason parent_reason){',
         'void changed_scope(uint64_t now,G1Reason reason,bool preserve_clock,G1ParentReason parent_reason){\n'
         ' if(corese_shadow)corese_shadow->clear();\n corese::owner::source_lost(now);')
    edit('native_g1.cpp', 'void observe_group(const Discovery& d){',
         '#include "mesh_discovery.inc"\nvoid observe_group(const Discovery& d){\n corese_select_mesh(d);')
    edit('native_g1.cpp', '    if(d.sid==14){\n      gm7_packet control{};', '''
    corese::owner::advertisement(d.bytes,d.length,d.sid,d.address.val,{anchor.root,anchor.boot,anchor.source_epoch},
      corese_group,d.at,now,protected_parent&&!gm_control_scan.observed(d.at));
    if(d.sid==14){
      corese_select_mesh(d);
      gm7_packet control{};''')
    edit('native_g1.cpp', 'GmControlScan gm_control_scan;', 'corese::StatusScan gm_control_scan;')
    path = root / 'firmware/w12/main/native_g1.cpp'
    path.write_text(path.read_text().replace('gm_control_scan.clear()', 'gm_control_scan.reset()'))
    edit('native_g1.cpp', 'p.window=scout?8:32;',
         'p.window=scout?8:32;\n  if(gm_control_scan.allows(now)&&!scout)p.itvl=p.window=80;')
    edit('native_g1.cpp', '    control_tick>=gm_control_capture20?(control_tick-gm_control_capture20)/20:UINT64_MAX,control_utc);',
         '    control_tick>=gm_control_capture20?(control_tick-gm_control_capture20)/20:UINT64_MAX,control_utc);\n'
         '  corese::owner::scan_state(control_scan,gm_control_scan.deadline(),gm_control_scan.windows(),control_now,\n'
         '    gm_control_scan.primary_windows(),gm_control_scan.status_windows(),gm_control_scan.guard_refused(),gm_control_scan.pa_phase());')
    edit('native_g1.cpp', 'inc(join_accepts);inc(diagnostic.peer(r.sender).accepts);',
         'corese::owner::capabilities(r.sender,r.sender_boot,r.capabilities,row.at,peer.exchange.until);\n'
         '    inc(join_accepts);inc(diagnostic.peer(r.sender).accepts);')
    edit('native_g1.cpp', '  portENTER_CRITICAL(&mux);\n  snap.mode=mode;', '''  corese_shadow->tick(corrected_clock.prediction(),tick,following_now&&corrected_valid&&
    corrected_clock.frequency_trained(tick)&&relative_quality.rms_ns<1000&&!fault&&!closing&&mode==R2Mode::Client,
    relative_quality.rate_guard_ppb);
  portENTER_CRITICAL(&mux);
  snap.corese_holdover=corese_shadow->view(tick);
  snap.mode=mode;''')
    edit('native_g1.cpp', '  rc7_path_snapshot::encode(snap.rc7_path_hex,rc_bound()?&rc_client.receiver.path:nullptr);',
         '  snap.corese_path=rc_bound()?rc_client.receiver.path:rc7_path{};\n'
         '  rc7_path_snapshot::encode(snap.rc7_path_hex,rc_bound()?&rc_client.receiver.path:nullptr);')
    edit('native_g1.cpp', '  if(!result.rc7_bound)rc7_path_snapshot::clear(result.rc7_path_hex);',
         '  if(!result.rc7_bound){result.corese_path={};rc7_path_snapshot::clear(result.rc7_path_hex);}')
    edit('native_g1.cpp', 'bool r2_init(uint64_t boot,const uint8_t factory[6]){', '''bool r2_init(uint64_t boot,const uint8_t factory[6]){
 if(!corese_shadow){
  void* memory=heap_caps_malloc(sizeof(corese::ShadowHoldover),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
  if(!memory)return false;
  corese_shadow=new(memory)corese::ShadowHoldover;
 }
 corese::shadow::pair_sink=corese_pair;''')
    edit('native_g1.cpp', '  portEXIT_CRITICAL(&mux);const auto now=micros();', '''  portEXIT_CRITICAL(&mux);const auto now=micros();
  const auto elapsed=now>=result.follower_snapshot_us?now-result.follower_snapshot_us:UINT64_MAX;
  auto& h=result.corese_holdover;
  h.witness_age_us=elapsed<=UINT64_MAX-h.witness_age_us?h.witness_age_us+elapsed:UINT64_MAX;
  if(!result.requested||result.fault||h.witness_age_us>=5000000){h.ready=false;h.p95_ns=h.p99_ns=h.max_ns=UINT64_MAX;}''')

    if p1_timing:
        # Keep the functional anchor separate from the qualified publication.
        edit('native_g1.cpp', 'snap.g1_corrected_until_us=corrected_clock.until();',
             'snap.g1_corrected_until_us=corrected_clock.qualified_until(rc_client);')
        edit('native_g1.cpp', 'bool selection_protected(uint64_t now){',
             '''bool selection_protected(uint64_t now){
  if(parent_selection.protected_parent(now))return true;''')
        edit('native_g1.cpp', 'bool admission_due(uint64_t now,bool renewal_map){',
             '''bool admission_due(uint64_t now,bool renewal_map){
  if(parent_selection.protected_parent(now)&&rc_bound())return now>=rc_client.renew_at;''')
        edit('native_g1.cpp', 'now=micros();parent_selection.locked(lock_protected(now),now);',
             '''now=micros();
  if(current_parent_time(now)){
    auto until=std::min(corrected_clock.qualified_until(rc_client),anchor.deadline());
    if(rc_bound())until=std::min(until,rc_client.lease_until);
    if(until>now)parent_selection.correction(joined_peer,until);
  }
  parent_selection.locked(lock_protected(now),now);''')
    return manifest
