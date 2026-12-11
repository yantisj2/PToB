#!/usr/bin/env python3
"""Build offline N30 RC with public ESP-IDF and ignored local inputs; never opens USB.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import argparse,hashlib,importlib.util,json,os,re,shutil,subprocess,sys
from pathlib import Path
APP=Path(__file__).resolve().parents[1];REPO=APP.parents[1]
sys.path.insert(0,str(REPO/'registry'))
from registry import load as load_registry,header as registry_header
VERSION='0.2.96'
T096_LORA_FILES=['protocol/lora_passive.c','protocol/lora_passive.h','protocol/lora_passive_schedule.h','protocol/group_auth.h','protocol/time_zone.h','include/lora_passive_core.h','include/holdover.h','include/rc_boundary.h','include/precision_servo.h','src/lora_passive_core.c']
def sha(p):return hashlib.sha256(Path(p).read_bytes()).hexdigest()
def git(p,*args):return subprocess.check_output(['git','-C',str(p),*args],text=True).strip()
def dump(p,v):p.write_text(json.dumps(v,indent=2,sort_keys=True)+'\n')
def source_files():
 roots=[APP,REPO/'firmware/w12/main',REPO/'firmware/w12/legacy',REPO/'firmware/w12/tests/console_fakes']
 files={p for base in roots for p in base.rglob('*') if p.is_file() and '__pycache__' not in p.parts and p.suffix!='.pyc'}
 files|={REPO/'firmware/t096'/p for p in T096_LORA_FILES}
 files|={REPO/'registry/registry.py',REPO/'firmware/w12/tools/build.py',REPO/'firmware/w12/tests/rc7_provisional_path_test.cpp',REPO/'firmware/w12/tools/stack_budget.py',REPO/'firmware/w12/tools/framed_console.py',REPO/'firmware/w12/tools/status_budget_test.py'}
 return sorted(files)
def _check_iram_symbol(out,symbol):
 target=Path(out)/'target';compiled=json.loads((target/'compile_commands.json').read_text())
 command=next(x['command']for x in compiled if x['file'].endswith('/native_main.cpp'))
 compiler=Path(command.split()[0]);objdump=compiler.with_name(re.sub(r'(g\+\+|gcc)$','objdump',compiler.name))
 rows=[x.split()for x in subprocess.check_output([str(objdump),'-t',str(target/'ptob_n30.elf')],text=True).splitlines()if x.split()and x.split()[-1]==symbol]
 if len(rows)!=1 or len(rows[0])!=6 or rows[0][3]!='.iram0.text':raise ValueError('LoRa counter bracket must reside in IRAM; FLASH latency is unqualified')
 return {'symbol':symbol,'section':rows[0][3],'address':rows[0][0],'bytes':int(rows[0][4],16)}

def check_lora_native_section(out):return _check_iram_symbol(out,'n30_lora_counter_current')
def check_lora_map_section(out):return _check_iram_symbol(out,'n30_lora_counter_bracket')
def check_lora_softcatch_section(out):return _check_iram_symbol(out,'mcpwm_capture_channel_trigger_soft_catch')

def shared_path_builder():
 name='_n30_w12_path_builder'
 if name not in sys.modules:
  spec=importlib.util.spec_from_file_location(name,REPO/'firmware/w12/tools/build.py')
  module=importlib.util.module_from_spec(spec);sys.modules[name]=module;spec.loader.exec_module(module)
 return sys.modules[name]
def provisional_profile(device):return shared_path_builder().provisional_profile(device)
def validate_profile_mode(device,relay,listening):
 if provisional_profile(device) and not(relay and listening==100):raise ValueError('Provisional aggregate-path profile requires estimated relay BLE100')
def validate_inputs(enrollment,device):
 if set(enrollment)!={'group_id','key_epoch','psk'}:raise ValueError('Expected shared group enrollment schema')
 group=enrollment['group_id'];epoch=enrollment['key_epoch'];key=bytes.fromhex(enrollment['psk'])
 if not(re.fullmatch('[0-9a-f]{16}',group) and int(group,16) and type(epoch)is int and 0<epoch<2**32 and len(key)==32 and any(key)):raise ValueError('Invalid group enrollment')
 required={'board','factory_mac','device_id','label','legacy_wire_id','display_rotation'}
 if not required<=set(device) or set(device)-required-{'provisional_path'}:raise ValueError('Exact N30 input fields required; GPS and pin overrides are unsupported')
 mac=device['factory_mac'];identity=device['device_id'];label=device['label'];wire=device['legacy_wire_id']
 if not(device['board']=='meshnology_n30_heltec_v3' and re.fullmatch('[0-9a-f]{2}(:[0-9a-f]{2}){5}',mac) and int(mac.replace(':',''),16) and not int(mac[:2],16)&1 and identity=='0000'+mac.replace(':','') and label in ('N3-1','N3-2') and type(wire)is int and 1<=wire<=254 and device['display_rotation'] in ('cw','ccw')):raise ValueError('Explicit N30 identity, reserved label and rotation required')
 provisional_profile(device)
 return key

def validate_transmitter(factory,device,registry):
 if not re.fullmatch('[0-9a-f]{16}',factory) or (int(factory,16) and (registry['devices'].get(factory,{}).get('target')!='t096' or factory==device['device_id'])):raise ValueError('Exact existing T096 factory identity required for passive LoRa')

def device_header(device):
 # Reuse the reviewed schema1 TOTAL-from-programmed-endpoint semantics. This
 # preserves the nominal ADDRESS conversion exactly once for every child.
 return shared_path_builder().device_header(device)+'#define PTOB_N30_ROTATE_CW '+str(int(device['display_rotation']=='cw'))+'\n'
def lora_config_header(device,enrollment,transmitter,enabled=None):
 key=bytes.fromhex(enrollment['psk'])
 enable='' if enabled is None else '#define PTOB_N30_LORA_ENABLED '+str(int(enabled))+'\n'
 return '#pragma once\n#include <cstdint>\n#define PTOB_N30_FACTORY_ID UINT64_C(0x'+device['device_id']+')\n#define PTOB_N30_LORA_TX_FACTORY UINT64_C(0x'+transmitter+')\n#define PTOB_N30_GROUP_ID UINT64_C(0x'+enrollment['group_id']+')\n#define PTOB_N30_KEY_EPOCH '+str(enrollment['key_epoch'])+'\n'+enable+'static constexpr uint8_t PTOB_N30_GROUP_KEY[32]={'+','.join(map(str,key))+'};\n'
def fine_profile(device,path):
 # No pad is selected by default. Fixed experiment pair only, never arbitrary GPIO.
 profile={'schema':1,'mode':'CURRENT_ONLY','factory':device['device_id'],'RX_GPIO':-1,'TX_GPIO':-1}
 if path:
  value=json.loads(Path(path).read_text())
  backend=value.get('mode')=='NATIVE_RW_GPIO4_5_FINE_CANDIDATE'
  fields={'schema','mode','factory','RX_GPIO','TX_GPIO','board_family','physical_review_sha256','schematic_review_sha256'}
  if backend:fields|={'endpoint_class','phase_convention_ns','validation_evidence_sha256','calibration_evidence_sha256'}
  if set(value)!=fields:raise ValueError('Exact fixed-marker profile fields required')
  if not(value['schema']==1 and value['mode'] in ('NATIVE_GPIO4_5_SHADOW','NATIVE_RW_GPIO4_5_SHADOW','NATIVE_RW_GPIO4_5_FINE_CANDIDATE') and value['factory']==device['device_id'] and value['RX_GPIO']==4 and value['TX_GPIO']==5 and value['board_family']=='HELTEC_V3_V31_V32' and all(re.fullmatch('[0-9a-f]{64}',value[k]) for k in ('physical_review_sha256','schematic_review_sha256'))):raise ValueError('Only exact reviewed HeltecV3 GPIO4/5 fixed profile is supported')
  if backend:
   if value['endpoint_class']!='EMPIRICAL_RW_RX_FALL_PHY0_PDU191_EXT0_END_UNKNOWN' or type(value['phase_convention_ns'])is not int or value['phase_convention_ns']!=1568000:raise ValueError('Fixed empirical-class phase convention required; RF END is unqualified')
   if not all(re.fullmatch('[0-9a-f]{64}',value[k]) for k in ('validation_evidence_sha256','calibration_evidence_sha256')) or not int(value['validation_evidence_sha256'],16):raise ValueError('Exact heldout validation provenance required')
   evidence=device.get('provisional_path',{}).get('evidence_sha256','0'*64)
   if value['calibration_evidence_sha256']!=evidence:raise ValueError('Fine-specific phase evidence must match this backend profile; legacy offset cannot transfer')
  profile=value
 return profile

def fine_header(profile):
 backend=profile['mode']=='NATIVE_RW_GPIO4_5_FINE_CANDIDATE'
 header='#pragma once\n#include <cstdint>\n#define PTOB_N30_FINE_FACTORY UINT64_C(0x'+profile['factory']+')\n#define PTOB_N30_FINE_PINS '+str(int(profile['mode'] in ('NATIVE_GPIO4_5_SHADOW','NATIVE_RW_GPIO4_5_SHADOW','NATIVE_RW_GPIO4_5_FINE_CANDIDATE')))+'\n#define PTOB_N30_FINE_RX_GPIO '+str(profile['RX_GPIO'])+'\n#define PTOB_N30_FINE_TX_GPIO '+str(profile['TX_GPIO'])+'\n/* profile_sha256='+hashlib.sha256(json.dumps(profile,sort_keys=True).encode()).hexdigest()+' */\n'
 header+=('#define PTOB_N30_FINE_RW 1\n' if profile['mode'] in ('NATIVE_RW_GPIO4_5_SHADOW','NATIVE_RW_GPIO4_5_FINE_CANDIDATE') else '')
 if backend:header+='#define PTOB_N30_FINE_BACKEND 1\n#define PTOB_N30_FINE_TRANSLATION80 UINT64_C(125440)\n'
 return header

def clock_backend(profile):
 if profile['mode']!='NATIVE_RW_GPIO4_5_FINE_CANDIDATE':return {'mode':'LEGACY_GPTIMER20'}
 return {'mode':'MCPWM1_EMPIRICAL_RX_FALL','counter_hz':80000000,'coordinate_hz':20000000,
         'rounding':'NEAREST_50NS_TIES_UP','owner':'PERSISTENT_BOOT_MAINTENANCE_DRAIN',
         'endpoint_class':profile['endpoint_class'],'phase_convention_ns':profile['phase_convention_ns'],
         'validation_evidence_sha256':profile['validation_evidence_sha256'],
         'calibration_evidence_sha256':profile['calibration_evidence_sha256'],
         'RF_endpoint':'UNKNOWN','RF_bound':'UNKNOWN','UTC_bound':'UNKNOWN'}

def check_dual_stack(out,result):
 usage=[]
 for file in (Path(out)/'target').rglob('*.su'):
  usage.extend(line.split('\t') for line in file.read_text().splitlines() if line.strip())
 def frame(tail):
  rows=[r for r in usage if len(r)==3 and r[0].endswith(':'+tail)]
  if len(rows)!=1 or rows[0][2]!='static':raise ValueError('Missing/ambiguous retained dual-source frame: '+tail)
  return int(rows[0][1])
 f=result['frames_bytes']
 f['dual_payload']=frame('void n30_display_dual_frame(v12::ConsoleFrame&, uint32_t, uint32_t, uint64_t)')
 has_rc1=bool(json.loads((Path(out)/'receipt.json').read_text()).get('rc1_loss_diagnostics'))
 rc1_arg='const v12::Rc1Snapshot&, ' if has_rc1 else ''
 f['source_observe']=frame('void n30_display_observe_source(const v12::R2Status&, '+rc1_arg+'uint64_t, uint32_t)')
 paths={'dual_state_response':('main','input','command','lora_diagnostics','dual_payload'),'source_observation':('main','fault','source_observe')}
 if has_rc1:
  f['rc1_payload']=frame('void n30_display_rc1_frame(v12::ConsoleFrame&, uint32_t)')
  paths['rc1_loss_response']=('main','input','command','lora_diagnostics','rc1_payload')
 for name,keys in paths.items():result['paths'][name]={'frames':list(keys),'static_bytes':sum(f[k]for k in keys)}
 largest=max(p['static_bytes']for p in result['paths'].values());headroom=result['configured_bytes']-largest-result['uncounted_callee_reserve_bytes']
 if headroom<0:raise ValueError('N30 source/diagnostic paths exceed unchanged stack reserve')
 result.update(maximum_selected_static_bytes=largest,headroom_after_reserve_bytes=headroom,dual_state_callee_frames='EXPLICIT_RETAINED_MAIN_AND_DISPLAY_FRAMES_V1')
 return result

def check_main_stack(out):
 import importlib.util
 path=REPO/'firmware/w12/tools/stack_budget.py'
 spec=importlib.util.spec_from_file_location('n30_selected_stack',path);module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
 result=module.check(out)
 if json.loads((Path(out)/'receipt.json').read_text()).get('dual_state_diagnostics') in ('MAIN_SOURCE_JOURNAL8_FIRST_LOSS_PARENT8_CRC_PULL_V1','MAIN_SOURCE_JOURNAL8_FIRST_LOSS_PARENT8_CRC_PULL_V2','MAIN_SOURCE_JOURNAL8_FIRST_LOSS_PARENT8_CRC_PULL_V3'):return check_dual_stack(out,result)
 if json.loads((Path(out)/'receipt.json').read_text()).get('version') not in ('0.2.0','0.2.1','0.2.2','0.2.3','0.2.4','0.2.5','0.2.6','0.2.7','0.2.8','0.2.9','0.2.10','0.2.11','0.2.12','0.2.13','0.2.14','0.2.15','0.2.16','0.2.17','0.2.18','0.2.19','0.2.20','0.2.21','0.2.22','0.2.23','0.2.24','0.2.25','0.2.26','0.2.27','0.2.28','0.2.29','0.2.30','0.2.31','0.2.32','0.2.33','0.2.34'):return result
 # Selected extra chains with explicit reserve; not a complete call graph.
 usage=[]
 for file in (Path(out)/'target').rglob('*.su'):
  usage.extend(line.split('\t') for line in file.read_text().splitlines() if line.strip())
 def frame(tail):
  rows=[r for r in usage if len(r)==3 and r[0].endswith(':'+tail)]
  if len(rows)!=1 or rows[0][2]!='static':raise ValueError('Missing/ambiguous N30 static frame: '+tail)
  return int(rows[0][1])
 f=result['frames_bytes'];root=f['main']+f['input']+f['command']
 history_start='bool n30::fine::History::start(uint64_t, uint64_t, uint32_t, uint32_t, bool)' if json.loads((Path(out)/'receipt.json').read_text())['version'] in ('0.2.19','0.2.20','0.2.21','0.2.22','0.2.23','0.2.24','0.2.25','0.2.26','0.2.27','0.2.28','0.2.29','0.2.30','0.2.31','0.2.32','0.2.33','0.2.34') else 'bool n30::fine::History::start(uint64_t, uint64_t, uint32_t, uint32_t)'
 paths={
 'LoRa_status':(result['configured_bytes'],4096,root+frame('void {anonymous}::respond_status(uint64_t, uint64_t)')+frame('void {anonymous}::lora_status_frame(uint64_t, uint64_t)')+frame('void n30_lora_diagnostics(v12::ConsoleFrame&)')),
 'main_UI_publish':(result['configured_bytes'],4096,f['main']+f['ui']+frame('void n30_display_publish(const v12::R2Status&, const DisplayState&, uint64_t)')+frame('void n30::select_lora(Model&, const n30_lora_view&, uint64_t)'))}
 if json.loads((Path(out)/'receipt.json').read_text()).get('version') in ('0.2.25','0.2.26','0.2.27','0.2.28','0.2.29','0.2.30','0.2.31','0.2.32','0.2.33','0.2.34'):
  paths['RC9_status']=(result['configured_bytes'],4096,root+frame('void {anonymous}::respond_status(uint64_t, uint64_t)')+frame('void {anonymous}::lora_status_frame(uint64_t, uint64_t)')+frame('void n30_rc9_diagnostics(v12::ConsoleFrame&)'))
 def in_file(name,tail):
  files=list((Path(out)/'target').rglob(name+'.su'))
  if len(files)!=1:raise ValueError('Missing N30 stack unit: '+name)
  rows=[r.split('\t') for r in files[0].read_text().splitlines() if r.split('\t')[0].endswith(':'+tail)]
  if len(rows)!=1 or rows[0][2]!='static':raise ValueError('Unbounded N30 worker frame: '+tail)
  return int(rows[0][1])
 paths['display_worker']=(4096,1536,in_file('display.cpp','void {anonymous}::worker(void*)')+frame('void n30::ClockHold::draw(uint8_t*, const n30::Model&, const n30::View&, uint64_t) const')+frame('void n30::render(uint8_t*, const Model&, const View&, uint64_t)')+frame('void n30::{anonymous}::dial(uint8_t*, int, uint64_t, uint16_t)')+frame('void n30::{anonymous}::line(uint8_t*, int, int, int, int)')+frame('void n30::{anonymous}::pixel(uint8_t*, int, int, bool)'))
 paths['radio_receive']=(8192,4096,in_file('native_lora.cpp','void {anonymous}::worker(void*)')+in_file('native_lora.cpp','void {anonymous}::worker_step(bool)')+in_file('native_lora.cpp','int {anonymous}::receive()')+frame('n30_rc8_receive')+frame('rc8_receiver_process')+frame('rc8_receiver_process_origin'))
 if json.loads((Path(out)/'receipt.json').read_text()).get('version') in ('0.2.9','0.2.10','0.2.11','0.2.12','0.2.13','0.2.14','0.2.15','0.2.16','0.2.17','0.2.18','0.2.19','0.2.20','0.2.21','0.2.22','0.2.23','0.2.24','0.2.25','0.2.26','0.2.27','0.2.28','0.2.29','0.2.30','0.2.31','0.2.32','0.2.33','0.2.34'):
  paths['timing_reply']=(result['configured_bytes'],4096,root+frame('void {anonymous}::respond_status(uint64_t, uint64_t)')+frame('void {anonymous}::lora_status_frame(uint64_t, uint64_t)')+frame('void n30_timing_frame(v12::ConsoleFrame&, uint32_t, uint64_t)'))
  paths['timing_start']=(result['configured_bytes'],4096,root+frame('bool n30_timing_start(uint64_t, uint64_t, uint32_t, uint32_t)')+frame('bool n30::timing::Recorder::start(uint64_t, uint64_t, uint32_t, uint32_t, uint64_t)'))
  config=(Path(out)/'target/sdkconfig').read_text();host=re.findall(r'^CONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE=(\d+)$',config,re.M)
  if len(host)!=1:raise ValueError('One N30 BLE host stack configuration required')
  paths['timing_pair_worker']=(int(host[0]),4096,frame('void v12::r2_host_poll()')+frame('void v12::{anonymous}::active_poll(uint64_t)')+frame('unsigned int v12::{anonymous}::periodic_poll(uint64_t, unsigned int)')+frame('bool v12::G1CorrectedClock::receive(const r2_relay_packet&, const v12::periodic_rx::Stamp&, uint64_t, uint64_t, const v12::G1Anchor&, rc5_origin*'+(', const v12::G1RetainedEstimate*' if json.loads((Path(out)/'receipt.json').read_text())['version']=='0.2.34' else '')+')')+frame('void v12::G1CorrectedClock::observe_clock(const Original&, uint64_t, uint64_t)')+frame('void {anonymous}::pair(const v12::n30_probe::Pair&)')+frame('void n30::timing::Recorder::pair(const v12::n30_probe::Pair&, uint64_t)'))
 if json.loads((Path(out)/'receipt.json').read_text()).get('version') in ('0.2.12','0.2.13','0.2.14','0.2.15','0.2.16','0.2.17','0.2.18','0.2.19','0.2.20','0.2.21','0.2.22','0.2.23','0.2.24','0.2.25','0.2.26','0.2.27','0.2.28','0.2.29','0.2.30','0.2.31','0.2.32','0.2.33','0.2.34'):
  paths['fine_reply']=(result['configured_bytes'],4096,root+frame('void {anonymous}::respond_status(uint64_t, uint64_t)')+frame('void {anonymous}::lora_status_frame(uint64_t, uint64_t)')+frame('void n30_fine_frame(v12::ConsoleFrame&, uint32_t, uint64_t)'))
  paths['fine_start']=(result['configured_bytes'],4096,root+frame('bool n30_fine_start(uint64_t, uint64_t, uint64_t, uint32_t, uint32_t)')+frame(history_start))
  if json.loads((Path(out)/'receipt.json').read_text()).get('version') in ('0.2.13','0.2.14','0.2.15','0.2.16','0.2.17','0.2.18','0.2.19','0.2.20','0.2.21','0.2.22','0.2.23','0.2.24','0.2.25','0.2.26','0.2.27','0.2.28','0.2.29','0.2.30','0.2.31','0.2.32','0.2.33','0.2.34'):
   def fine_function(name):
    unit=list((Path(out)/'target').rglob('fine_capture.cpp.su'))
    if len(unit)!=1:raise ValueError('One fine capture stack unit required')
    rows=[r.split('\t') for r in unit[0].read_text().splitlines() if re.search(r':bool (?:\{anonymous\}::)?'+re.escape(name)+r'\(',r.split('\t')[0])]
    if len(rows)!=1 or rows[0][2]!='static':raise ValueError('Missing/ambiguous fine stack function: '+name)
    return int(rows[0][1])
   startup=fine_function('fine_start')+frame(history_start)
   paths['fine_start']=(result['configured_bytes'],4096,root+frame('bool n30_fine_start(uint64_t, uint64_t, uint64_t, uint32_t, uint32_t)')+startup)
   paths['fine_probe']=(result['configured_bytes'],4096,root+frame('bool n30_fine_probe(uint64_t, uint64_t, uint64_t, uint32_t, uint32_t)')+startup)
   paths['fine_poll']=(result['configured_bytes'],4096,f['main']+frame('void n30_fine_poll(uint64_t)')+fine_function('current')+fine_function('latch')+frame('bool n30::fine::Counter::current(uint32_t, uint32_t, uint64_t, n30::fine::Time&)')+fine_function('probe_tick')+fine_function('level_matches'))
  else:
   paths['fine_poll']=(result['configured_bytes'],4096,f['main']+frame('void n30_fine_poll(uint64_t)')+in_file('fine_capture.cpp','bool {anonymous}::current(uint64_t, n30::fine::Time&)')+in_file('fine_capture.cpp','bool {anonymous}::latch(uint32_t&)')+frame('bool n30::fine::Counter::current(uint32_t, uint32_t, uint64_t, n30::fine::Time&)'))
 if json.loads((Path(out)/'receipt.json').read_text()).get('version') in ('0.2.17','0.2.18','0.2.19','0.2.20','0.2.21','0.2.22','0.2.23','0.2.24','0.2.25','0.2.26','0.2.27','0.2.28','0.2.29','0.2.30','0.2.31','0.2.32','0.2.33','0.2.34'):
  window_frame='void n30_window_frame(v12::ConsoleFrame&, bool, uint32_t, bool)' if json.loads((Path(out)/'receipt.json').read_text())['version'] in ('0.2.18','0.2.19','0.2.20','0.2.21','0.2.22','0.2.23','0.2.24','0.2.25','0.2.26','0.2.27','0.2.28','0.2.29','0.2.30','0.2.31','0.2.32','0.2.33','0.2.34') else 'void n30_window_frame(v12::ConsoleFrame&, bool, uint32_t)'
  paths['window_reply']=(result['configured_bytes'],4096,root+frame('void {anonymous}::respond_status(uint64_t, uint64_t)')+frame('void {anonymous}::lora_status_frame(uint64_t, uint64_t)')+frame(window_frame)+frame('void n30_window_poll()')+frame('void n30_fine_poll(uint64_t)'))
  paths['window_report']=(result['configured_bytes'],4096,f['main']+frame('void n30_window_report(const v12::Report&)')+frame('bool n30_fine_window_bridge(bool (*)(uint64_t*), n30::fine::Bridge&)')+fine_function('current')+fine_function('latch'))
 if json.loads((Path(out)/'receipt.json').read_text()).get('version') in ('0.2.19','0.2.20','0.2.21','0.2.22','0.2.23','0.2.24','0.2.25','0.2.26','0.2.27','0.2.28','0.2.29','0.2.30','0.2.31','0.2.32','0.2.33','0.2.34'):
  counter=frame('bool n30::fine::Counter::current(uint32_t, uint32_t, uint64_t, n30::fine::Time&)')
  current=fine_function('current')+fine_function('latch')+counter
  claim=frame('n30::fine::Receiver::Result n30::fine::Receiver::claim(uint64_t, uint32_t, uint8_t, uint8_t, uint8_t, uint32_t, uint32_t, uint64_t, uint32_t, Match&)')
  coordinate=frame('bool n30::fine::Receiver::coordinate(uint64_t, uint64_t, uint64_t&) const')
  pending=frame('bool n30::fine::Receiver::pending(uint64_t)')
  host=int(re.search(r'^CONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE=(\d+)$',(Path(out)/'target/sdkconfig').read_text(),re.M).group(1))
  paths['fine_receive_worker']=(host,4096,frame('void v12::r2_host_poll()')+frame('void v12::{anonymous}::active_poll(uint64_t)')+frame('unsigned int v12::{anonymous}::periodic_poll(uint64_t, unsigned int)')+frame('int n30_fine_backend_receive(v12::periodic_rx::Stamp&)')+max(claim,coordinate,current))
  paths['fine_current_main']=(result['configured_bytes'],4096,f['main']+frame('bool clock_reference_read(uint64_t*)')+frame('bool n30_fine_backend_current(uint64_t*)')+max(current,pending,coordinate))
  paths['fine_boot_start']=(result['configured_bytes'],4096,f['main']+frame('bool n30_fine_backend_start(uint64_t, uint64_t, uint64_t)')+fine_function('fine_start')+frame('void n30::fine::Receiver::begin(uint64_t, uint64_t, uint32_t)'))
 if json.loads((Path(out)/'receipt.json').read_text()).get('version') in ('0.2.22','0.2.23','0.2.24','0.2.25','0.2.26','0.2.27','0.2.28','0.2.29','0.2.30','0.2.31','0.2.32','0.2.33','0.2.34'):
  # Native GCC labels varargs wrappers as ')' in .su. Bind its source line
  # explicitly, then include the actual formatter chain and libc reserve.
  lines=(APP/'main/bounded_log.cpp').read_text().splitlines()
  line=next(i+1 for i,s in enumerate(lines) if s.startswith('int logf('))
  rows=[r for r in usage if len(r)==3 and re.search(r'/bounded_log\.cpp:'+str(line)+r':\d+:',r[0])]
  if len(rows)!=1 or rows[0][2]!='static':raise ValueError('Missing surface-trace log wrapper stack frame')
  paths['display_surface_trace']=(result['configured_bytes'],4096,f['main']+frame('void n30_display_trace_poll()')+int(rows[0][1])+frame('int v12::logv(const char*, va_list)')+frame('int v12::logv_impl(const char*, va_list, bool)'))
 result['n30_selected_paths']={}
 for name,(configured,reserve,selected) in paths.items():
  if selected+reserve>configured:raise ValueError('N30 stack budget exceeded: '+name)
  result['n30_selected_paths'][name]={'configured_bytes':configured,'selected_static_bytes':selected,'uncounted_callee_reserve_bytes':reserve,'headroom_after_reserve_bytes':configured-reserve-selected}
 return result

def verify_sdk(sdk,lock):
 pin=lock['esp_idf']
 if git(sdk,'rev-parse','HEAD')!=pin['commit'] or git(sdk,'status','--porcelain','--untracked-files=all'):raise ValueError('Pinned clean public ESP-IDF required')
 status=git(sdk,'submodule','status','--recursive')
 if any(line[:1] in '-+U' and not line.endswith('components/openthread/openthread/third_party/mbedtls/repo') for line in status.splitlines()):raise ValueError('SDK submodule missing or wrong revision')
 subprocess.run(['git','-C',str(sdk),'submodule','foreach','--recursive','--quiet','test -z "$(git status --porcelain --untracked-files=all)"'],check=True,stdout=subprocess.DEVNULL)
 for name,hashkey in [('components/bt/controller/lib_esp32c3_family/esp32s3/libbtdm_app.a','controller_sha256'),('components/esp_driver_gptimer/src/gptimer_priv.h','gptimer_private_header_sha256')]:
  if sha(sdk/name)!=pin[hashkey]:raise ValueError('SDK controller/private ABI mismatch')
 return status

def validate_configuration(config,compiled,lora_rx=True,rc9=False,fixed500=False,no_time_us=None,rc9_server=None,deferred=None,carrier_trace=None):
 for flag in ('CONFIG_ESPTOOLPY_FLASHSIZE_8MB=y','CONFIG_ESP_CONSOLE_UART_DEFAULT=y','CONFIG_ESP_CONSOLE_UART_BAUDRATE=115200'):
  if config.splitlines().count(flag)!=1:raise ValueError('Wrong N30 flash/console configuration: '+flag)
 if 'CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y' in config:raise ValueError('N30 USB bridge must use UART console')
 for row in compiled:
  if '/firmware/' not in row['file']:continue
  if no_time_us is not None and '-DV12_NO_TIME_SYNC_US='+str(no_time_us) not in row['command'].split():raise ValueError('N30 source-bound no-time compile override missing')
  for flag in ('-DPTOB_N30=1','-DPTOB_GNSS_DISABLED=1','-DPTOB_N30_LORA_RX_ONLY=1' if lora_rx else '-DV12_LORA_FORCED_OFF=1','-DW12_GNSS_VERIFIED_INPUTS=0'):
   if flag not in row['command'].split():raise ValueError('N30 capability compile flag missing: '+flag)
  if fixed500 and any(flag not in row['command'].split() for flag in ('-DR2_LORA_PASSIVE_SLOW=1','-DR2_LORA_FIXED500_EXPERIMENT=1','-DR2_LORA_FIXED500_EVENT_DELAY_NS=99328000')):raise ValueError('N30 fixed500 schedule8 compile contract missing')
  if carrier_trace is not None:
   for direction in ('rx','tx'):
    compiled_flag='-DPTOB_N30_CARRIER_'+direction.upper()+'=1' in row['command'].split()
    if compiled_flag!=(carrier_trace==direction):raise ValueError('N30 carrier capture direction mismatch')
  if deferred is not None and ('-DPTOB_N30_DEFERRED_FOLLOWUPS=1' in row['command'].split())!=deferred:raise ValueError('N30 deferred forwarding profile mismatch')
  if rc9 and '-DPTOB_RC9=1' not in row['command'].split():raise ValueError('RC9 client compile flag missing')
  if rc9_server is not None and ('-DPTOB_N30_RC9_SERVER=1' in row['command'].split())!=rc9_server:
   raise ValueError('N30 RC9 server compile flag differs from relay profile')
  if row['file'].endswith('/gnss_pps.cpp'):raise ValueError('Physical GNSS driver forbidden')

def main():
 match=re.search(r'^set\(PROJECT_VER "([^\"]+)"\)$',(APP/'CMakeLists.txt').read_text(),re.MULTILINE)
 if not match or match.group(1)!=VERSION:raise ValueError('Python/CMake firmware versions must agree before building')
 p=argparse.ArgumentParser(description=__doc__)
 for name in ['idf','out','enrollment','device-config']:p.add_argument('--'+name,type=Path,required=True)
 p.add_argument('--profile',choices=['RC'],required=True);p.add_argument('--listening-percent',type=int,choices=[50,100],default=100)
 p.add_argument('--lora-rx',action='store_true',help='Enable passive authenticated field-transmitter discovery; RX only, schedule8 fixed922.4MHz')
 p.add_argument('--lora-transmitter-factory',default='0000000000000000',help='Deprecated enable hint; nonzero also enables dynamic RX, never pins the emitter. Prefer --lora-rx')
 p.add_argument('--fine-shadow-profile',type=Path,help='Ignored exact-factory fixed GPIO4/5 profile; candidate backend is explicit and phase evidence must be distinct from legacy. Absent means CURRENT-only/no driven pads')
 p.add_argument('--carrier-trace',choices=('off','rx','tx'),default='off',help='Commissioning observer direction for finite packet captures')
 p.add_argument('--deferred-followups',action='store_true',help='Trial causal two-step forwarding with the fine clock on an estimated relay')
 p.add_argument('--state-machine-receipt',type=Path,help='Passing source-bound receiver_state_tests receipt; required for commissioning')
 p.add_argument('--commissioning',action='store_true',help='Clean-source candidate for separately authorized exact-device first installation; no hardware access');p.add_argument('--estimated-relay',action='store_true');p.add_argument('--registry',type=Path,default=REPO/'registry/example.json');p.add_argument('--development',action='store_true');a=p.parse_args()
 os.umask(0o077);sdk=a.idf.resolve();out=a.out.resolve()
 if a.commissioning and not a.state_machine_receipt:p.error('Commissioning requires --state-machine-receipt from receiver_state_tests.py')
 if a.state_machine_receipt:
  from receiver_state_tests import validate_receipt
  validate_receipt(a.state_machine_receipt)
 if out.exists() or REPO/'artifacts' not in out.parents:p.error('Fresh output directory below ignored artifacts/ required')
 if a.carrier_trace!='off' and not (a.commissioning and a.deferred_followups):p.error('Carrier tracing requires an opt-in commissioning relay')
 if a.deferred_followups and not (a.estimated_relay and a.fine_shadow_profile):p.error('Deferred follow-ups require the fine-clock profile and estimated relay')
 if a.estimated_relay and a.listening_percent!=100:p.error('Estimated relay requires BLE100')
 for path in [a.enrollment,a.device_config]:
  if subprocess.run(['git','-C',str(REPO),'check-ignore','--quiet',str(path.resolve())]).returncode:p.error('Enrollment and device inputs must be Git-ignored')
 dirty=bool(git(REPO,'status','--porcelain','--untracked-files=all'))
 if dirty and a.commissioning:p.error('Commissioning requires a clean committed source checkout')
 if dirty and not a.development:p.error('Commit reviewed public inputs before a candidate build')
 lock=json.loads((APP/'dependencies.lock.json').read_text());modules=verify_sdk(sdk,lock)
 e=json.loads(a.enrollment.read_text());d=json.loads(a.device_config.read_text());key=validate_inputs(e,d);registry=load_registry(a.registry)
 validate_profile_mode(d,a.estimated_relay,a.listening_percent)
 if registry['devices'].get(d['device_id'])!={'alias':d['label'],'target':'n30'} and not (registry['devices'].get(d['device_id'],{}).get('alias')==d['label'] and registry['devices'][d['device_id']].get('target')=='n30'):p.error('Onboard the exact N30 factory identity in the shared registry first')
 tx_factory=a.lora_transmitter_factory
 validate_transmitter(tx_factory,d,registry)
 fp=fine_profile(d,a.fine_shadow_profile)
 if a.fine_shadow_profile and subprocess.run(['git','-C',str(REPO),'check-ignore','--quiet',str(a.fine_shadow_profile.resolve())]).returncode:p.error('Fine profile must be ignored local input')
 out.mkdir(parents=True);target=out/'target';target.mkdir();inputs=out/'local';inputs.mkdir()
 sources={str(f.relative_to(REPO)):sha(f) for f in source_files()};source_hash=hashlib.sha256(json.dumps(sources,sort_keys=True,separators=(',',':')).encode()).hexdigest()
 for n in sources:
  q=out/'source'/n;q.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(REPO/n,q)
 for path,name in [(a.enrollment,'enrollment.json'),(a.device_config,'device.json'),(a.registry,'registry.json'),(REPO/'registry/registry.py','registry_generator.py')]:shutil.copyfile(path,inputs/name)
 (inputs/'ptob_registry.h').write_text(registry_header(registry))
 (inputs/'ptob_device.h').write_text(device_header(d))
 fine_config=inputs/'fine_capture_config.h';fine_config.write_text(fine_header(fp));dump(inputs/'fine-profile.json',fp)
 lora_header=inputs/'n30_lora_config.h';lora_header.write_text(lora_config_header(d,e,tx_factory,enabled=a.lora_rx or bool(int(tx_factory,16))))
 # Registry/generator/device hashes bind display metadata and local input changes into runtime enrollment identity.
 enrollment_header=inputs/'r2-enrollment.h';enrollment_header.write_text('/* source:'+source_hash+' registry:'+sha(a.registry)+' generator:'+sha(REPO/'registry/registry.py')+' device:'+sha(a.device_config)+' fine:'+sha(fine_config)+' */\nstatic const r2_group_enrollment provision={{{'+','.join(map(str,key))+'},UINT64_C(0x'+e['group_id']+'),'+str(e['key_epoch'])+'},UINT64_C(0x'+d['device_id']+'),'+json.dumps(d['label'])+',40000};\n')
 r={'schema':1,'artifact_class':'PTOB_N30_RC','n30_ui_revision':6,'rc7_max_depth':4,'version':VERSION,'status':'INCOMPLETE','public_commit':git(REPO,'rev-parse','HEAD'),'source_dirty':dirty,'source_sha256':source_hash,'sources':sources,'dependencies':lock,'sdk_path':str(sdk),'app_path':str(APP),'sdk_submodules':modules.splitlines(),'button_power_contract':'MENU_HOLD2000_IDLE5000_DRAIN2_UI_STOP_RELEASE40_GPIO0_WAKE_V1','time_zone_contract':'AUTHENTICATED_BLE_LORA_BOOT_RAM_DISPLAY_TZ_V1','lora_counter_map':'NATIVE_MCPWM0_80_TO16_ORIGINAL_XTAL_GUARDS_V1','wake_gesture':'RAW_EDGE_SAVER_WAKE_CONSUMED_V1','dual_rx_policy':'INDEPENDENT_LORA_APP_INTENT_BLE_FAULT_ISOLATED_V1','relay_cap_retry':'PAUSED_CAP_CAPACITY_NO_RECREATE_1S_COOLDOWN_V3' if a.estimated_relay else 'PAUSED_CAP_DATA207_100MS_3_ATTEMPTS_ORIGINAL_FENCES_V1','console_observer_line_slots':8,'console_integer_scan':'NEWLIB_SISCANF_INTEGER_FORMATS_V1','lora_current_contract':'LOCKED_RAW_COARSE_PAIRED_SAMPLE_ACTUAL_AVAILABILITY_FIRST_FAULT_V1','lora_hold_probe':'FINITE60_IMMUTABLE_T0_DELIVERY_GRANT_CONTINUOUS_RF_V1','lora_decay_kernel':'RANGE_REDUCED_TAYLOR8_SCALE16_HUMAN300_FROZEN_RATE_V2','lora_discipline':'N30_NATIVE_TWO_MODE_TAU30_120_R250000_Q1EM4_EACH_V1','lora_prediction_statistic':'DELIVERED_CAUSAL30_LAST8_SCOPE_TOTAL_FROZEN60_ANALYTICAL_V1','lora_map_bracket':'PINNED_XTAL20_IRAM_HELPER_PUBLIC_CATCH_SINGLE_LOCK_V1','profile':'RC','listening_percent':a.listening_percent,'estimated_relay':a.estimated_relay,'tx_actual_capture':False,'precision':'UNQUALIFIED','installed':False,'no_time_sync_watchdog_us':720000000,'no_time_retention_policy':'HEALTHY_RX_OR_LEARNED_BOOT_CACHE_NO_ABSENCE_RESET_V2','lora_watch_contract':'AUTH_MAC_SAME_CONTEXT_UNQUALIFIED_FIRSTPAIR_CAUSAL_ERROR_V1','lora_watch_console_encoding':'FIXED22_SLASH_VALUES_AFTER_CRC_EXPANSION_V1','clock_visibility_contract':'DIGITAL_FIRSTPAIR_ACQ_HOLD_ANALOG_STATUS_CACHE_AGE_V1','maintenance_lora_contract':'OPERATING_FAULT_VISIBLE_PHYSICAL_CLEANUP_FENCES_V1','startup_policy':'GM_IMMEDIATE_SPLASH1500MS_SUB1US_V1','ble_lock_policy':'CURRENT_PERMISSION_REPLAY_FORECAST_V1','source_recovery_policy':'ACCUMULATED_LOCK_LOSS_V1','physical_fit_policy':'CAPTURE_FROZEN_DENSE64_1S_ACCEL_V1','timing_diagnostics':'RUNTIME_RING16_RAW_AND_DELIVERED_EXACT_FINE_JOIN_V2','lora_rx_diagnostics':'STANDARD_COUNTERS_AND_FIRST_FAULT_V1','packet_window_diagnostics':'FIXED128_CALLBACK64_CONTINUOUS_MCPWM1_LATE128_V1_DEFAULT_OFF','fine_capture_profile':fp,'fine_capture':'RAW_MCPWM1_CURRENT_SW128_RING32_V1','commissioning_candidate':a.commissioning,'hardware_validation':'NOT_PERFORMED','deployment_authorized':False,'registry_sha256':sha(a.registry),'registry_generator_sha256':sha(REPO/'registry/registry.py'),'lora_transmitter_factory':tx_factory,'rc9_contract':'RC9_FUNCTIONAL_SNAPSHOT_V1_DIRECT_CLIENT_UNKNOWN_BOUNDS','pa_termination_policy':'SDK_HCI_ACK_EXACT_OWNER_V1','leader_recovery_policy':'FENCED_SCOPE_CACHE_CLEAR_1500MS_V3','gm_successor_policy':'GM7_V3_AUTHENTICATED_NOMINEE_RECOVERY_3S_V1','clock_handoff_policy':'N30_TRAINED_ACTUATOR_30S_FRESH_PAIR_V1','fallback_recovery_policy':'AUTO_RC9_PASSIVE_NORMAL_RETRY_V1','lora_contract':'PASSIVE_WIRE3_SCHEDULE8_FIXED922400_SF11_BW500_CR8_RX_ONLY_V1','lora_event_delay_ns':99328000,'lora_calibration':'ENGINEERING_SYMBOL_MODEL_UNCALIBRATED_ENDPOINT_UNKNOWN','clock_selection_policy':'MAIN_QUALIFIED30S_PAUSE_PERMISSION1500MS_LORA_RETURN_V5','ble_acquisition_recovery':'N30_NEARBY_NO_CORRECTED_PROGRESS15S_BOUNDED_REBIND_V1','ble_startup_policy':'N30_USABLE_GM_TRIAL_SHARED_COOLDOWN_V2','ble_bootstrap_policy':'N30_COARSE_JOIN200MS_FULL_RTT_GUARD_V1','ble_bootstrap_uncertainty_limit_us':200000,'dual_state_diagnostics':'MAIN_SOURCE_JOURNAL8_FIRST_LOSS_PARENT8_CRC_PULL_V3','direct_parent_gap_policy':'SAME_DIRECT_PHYSICAL_TRAIN_STALL15S_NO_TIME_V2','precision_display_contract':'SELECTED_SOURCE_OWN_MODEL_PAIR_REFERENCE_AGE_CAPTURE_ENCLOSURE_V2','lora_map_refusal_contract':'WIDE_BRACKET_OLD_ANCHOR_ORIGINAL_EXPIRY_HARD_FENCES_V1','enrollment_mode':'LOCAL_BUILD_TIME_NO_NVS_WRITE','device_config_sha256':sha(a.device_config),'provisional_path_profile':provisional_profile(d)}
 r['lora_enabled']=a.lora_rx or bool(int(tx_factory,16))
 r['n30_rc9_server']=a.estimated_relay
 if a.estimated_relay:r['rc9_contract']='RC9_PASSIVE_LORA_V2_CLIENT_AND_SERVER_UNKNOWN_BOUNDS'
 r['lora_owner_contract']='PERSISTENT_MODE_COOKIE_REVOKE_FENCE_DRAIN200MS_V2';r['lora_selection_policy']='AUTH_META_FIELD_EMITTER_FOUR_NON_EVICTING_REPLAY_FLOORS_V1'
 r['direct_followup_policy']='CURRENT_PA_CAPTURED_ORIGINAL_SKIP_EXPIRED_PAIR_V1'
 r['receiver_state_gate']={'receipt':str(a.state_machine_receipt.resolve()),'sha256':sha(a.state_machine_receipt),'status':'PASS_SOURCE_BOUND_OFFLINE'} if a.state_machine_receipt else None
 r['source_renewal_policy']='AUTH_GR3_MATCHED_ORIGINAL_MIN_BOTH_GRANTS_V1'
 r['clock_backend']=clock_backend(fp)
 r['lora_rx_gain']='SX1262_BOOSTED_08AC_96_READBACK_V1'
 r['carrier_trace']=a.carrier_trace
 r['n30_deferred_followups']=a.deferred_followups
 r['rc1_loss_diagnostics']='RC1_QUALIFICATION_EDGE_32_CRC_PULL_V1'
 dump(out/'receipt.json',r)
 env=os.environ.copy()
 for k in ['CFLAGS','CXXFLAGS','CPPFLAGS','LDFLAGS','EXTRA_COMPONENT_DIRS','SDKCONFIG_DEFAULTS']:env.pop(k,None)
 # This target has no managed components; use only the pinned SDK and local source.
 env.update(IDF_COMPONENT_MANAGER='0',IDF_PATH=str(sdk),PYTHONPYCACHEPREFIX=str(out/'pycache'),IDF_CCACHE_ENABLE='0')
 command=[sys.executable,str(sdk/'tools/idf.py'),'-C',str(APP),'-B',str(target),'-G','Unix Makefiles','-D','SDKCONFIG='+str(target/'sdkconfig'),'-D','V12_SOURCE_REVISION='+r['public_commit'],'-D','V12_R2_ENROLLMENT_HEADER='+str(enrollment_header),'-D','PTOB_DEVICE_HEADER='+str(inputs/'ptob_device.h'),'-D','PTOB_REGISTRY_HEADER='+str(inputs/'ptob_registry.h'),'-D','PTOB_LORA_HEADER='+str(lora_header),'-D','PTOB_FINE_HEADER='+str(fine_config),'-D','V12_R2_G1_LISTENING_PERCENT='+str(a.listening_percent),'-D','PTOB_N30_CARRIER_TRACE='+a.carrier_trace,'-D','PTOB_N30_DEFERRED_FOLLOWUPS='+('ON' if a.deferred_followups else 'OFF'),'-D','V12_R2_RC7_TX_ESTIMATE_LAB='+('ON' if a.estimated_relay else 'OFF'),'-D','CCACHE_ENABLE=OFF','build']
 dump(out/'command.json',command)
 try:
  with (out/'build.log').open('w') as log:subprocess.run(command,env=env,cwd=REPO,stdout=log,stderr=subprocess.STDOUT,check=True,timeout=900)
  verify_sdk(sdk,lock)
  if sources!={str(f.relative_to(REPO)):sha(f) for f in source_files()}:raise ValueError('Source changed during build')
  image=target/'ptob_n30.bin'
  if not 0<image.stat().st_size<=lock['application_max_bytes']:raise ValueError('Application exceeds preserved slot ceiling')
  config=(target/'sdkconfig').read_text()
  for k in ['CONFIG_BT_NIMBLE_NVS_PERSIST=y','CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE=y']:
   if k in config:raise ValueError('Forbidden storage/radio configuration')
  validate_configuration(config,json.loads((target/'compile_commands.json').read_text()),rc9=True,fixed500=True,no_time_us=720000000,rc9_server=a.estimated_relay,deferred=a.deferred_followups,carrier_trace=a.carrier_trace)
  shared_path_builder().validate_gm_successor_compilation(r,json.loads((target/'compile_commands.json').read_text()))
  compiler=next(x for x in json.loads((target/'compile_commands.json').read_text()) if x['file'].endswith('/native_main.cpp'))
  toolchain_version=subprocess.check_output([compiler['command'].split()[0],'-dumpfullversion'],text=True).strip()
  if toolchain_version!='14.2.0':raise ValueError('Expected Xtensa GCC14.2.0')
  compiler_path=Path(compiler['command'].split()[0])
  compiler_banner=subprocess.check_output([str(compiler_path),'--version'],text=True).splitlines()[0]
  if 'esp-14.2.0_20260121' not in compiler_banner:raise ValueError('Compiler release mismatch')
  r['compiler_version']=compiler_banner
  r['lora_native_section']=check_lora_native_section(out);r['lora_map_section']=check_lora_map_section(out)
  r['lora_softcatch_section']=check_lora_softcatch_section(out)
  nm=str(compiler_path.with_name(re.sub(r'(g\+\+|gcc)$','nm',compiler_path.name)))
  symbols=subprocess.check_output([nm,str(target/'ptob_n30.elf')],text=True)
  if re.search(r'\b(esp_wifi_init|esp_wifi_start|nvs_flash_init|nvs_set_blob|nvs_set_u32)\b',symbols):raise ValueError('Unexpected WiFi activation or NVS write dependency')
  if '-DPTOB_N30_LORA_RX_ONLY=1' not in compiler['command']:raise ValueError('LoRa receiver-only boundary missing')
  identity=json.loads((target/'v12_build_identity.json').read_text());r.update(runtime_identity=identity,application='target/ptob_n30.bin',application_sha256=sha(image),application_bytes=image.stat().st_size,artifacts={str(q.relative_to(out)):sha(q) for q in out.rglob('*') if q.is_file() and (q.suffix in ['.bin','.elf','.map','.su'] or q.name in ['sdkconfig','compile_commands.json','v12_build_identity.json','r2-enrollment.h','ptob_device.h','ptob_registry.h','enrollment.json','device.json','registry.json','registry_generator.py','n30_lora_config.h','fine_capture_config.h','fine-profile.json'])},status='COMMISSIONING_CANDIDATE_PHYSICAL_UNKNOWN' if a.commissioning else 'OFFLINE_NOT_FLASHABLE')
  r['main_stack_budget']=check_main_stack(out)
  r['compiled_sources']={}
  for row in json.loads((target/'compile_commands.json').read_text()):
   q=Path(row['file']).resolve()
   for prefix,base in [('sdk',sdk),('generated',out),('repo',REPO)]:
    if q.is_relative_to(base):r['compiled_sources'][prefix+'/'+str(q.relative_to(base))]=sha(q);break
   else:raise ValueError('Unexpected compiled source')
  dump(out/'receipt.json',r)
  from inspect_build import inspect
  dump(out/'inspection.json',inspect(out))
  print('Offline build and identity/layout checks passed (hardware unvalidated):',out)
 except BaseException:r['status']='FAILED';dump(out/'receipt.json',r);raise
if __name__=='__main__':
    import sys
    sys.path.insert(0, str(REPO / 'tools'))
    from firmware_artifacts import run_builder
    run_builder(main, REPO)
