#!/usr/bin/env python3
"""Build W12 RC with public ESP-IDF and ignored local inputs; never opens USB.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import argparse,shlex,hashlib,importlib.util,json,os,re,shutil,subprocess,sys,time
from pathlib import Path
APP=Path(__file__).resolve().parents[1];REPO=APP.parents[1]
sys.path.insert(0,str(REPO/'registry'))
from registry import load as load_registry,header as registry_header
VERSION='0.2.73'
def check_receiver_state_gate(path):
 # Loading the gate must not put N30 tools ahead of this builder's modules:
 # the later inspect_build import belongs to W12 and has a different API.
 spec=importlib.util.spec_from_file_location('w12_receiver_state_gate',APP.parent/'n30/tools/receiver_state_tests.py')
 module=importlib.util.module_from_spec(spec);spec.loader.exec_module(module)
 return module.validate_receipt(path)
GNSS_PROFILE='meshnology_w12_l76k_rx39_pps41'
def sha(p):return hashlib.sha256(Path(p).read_bytes()).hexdigest()
def git(p,*args):return subprocess.check_output(['git','-C',str(p),*args],text=True).strip()
def dump(p,v):p.write_text(json.dumps(v,indent=2,sort_keys=True)+'\n')
def source_files():return sorted(p for p in APP.rglob('*') if p.is_file() and '__pycache__' not in p.parts and p.suffix!='.pyc')
T096_LORA_FILES=['protocol/lora_passive.c','protocol/lora_passive.h','protocol/lora_passive_schedule.h','protocol/group_auth.h','protocol/time_zone.h','include/lora_passive_core.h','include/holdover.h','include/rc_boundary.h','include/precision_servo.h','src/lora_passive_core.c']
def source_map():
 return {**{str(p.relative_to(APP)):p for p in source_files()},**{'shared-t096/'+n:REPO/'firmware/t096'/n for n in T096_LORA_FILES}}
def runtime_sources(sources):
 return {n:h for n,h in sources.items() if (Path(n).parts[0] in ('main','legacy','shared-t096') and Path(n).suffix not in ('.md','.json')) or n in ('CMakeLists.txt','sdkconfig.defaults','sdkconfig.g1.defaults','sdkconfig.rc7-server.defaults','dependencies.lock.json')}
def validate_gm_successor_compilation(receipt,compiled):
 if receipt.get('gm_successor_policy')!='GM7_V3_AUTHENTICATED_NOMINEE_RECOVERY_3S_V1':raise ValueError('GM successor policy missing')
 for suffix in ('/native_g1.cpp','/gm7/gm7_codec.c'):
  rows=[r for r in compiled if r['file'].endswith(suffix)]
  if len(rows)!=1 or '-DPTOB_GM_SUCCESSOR=1' not in rows[0]['command'].split():raise ValueError('GM successor consumer/codec not compiled: '+suffix)
  if suffix.endswith('gm7_codec.c') and '-Os' not in rows[0]['command'].split():raise ValueError('Size-bounded GM control codec required')
  if receipt.get('time_zone_contract') and '-DR2_TZ_WIRE=1' not in rows[0]['command'].split():raise ValueError('Current coarse TZ wire not compiled: '+suffix)
def validate_ble_recovery_compilation(receipt,compiled):
 expected='W12_REBIND15S_SELECTED_PARENT_LIVE_LEASE_CANCEL_DRAIN_V2' if tuple(map(int,receipt['version'].split('.'))) >= (0,2,71) or 'main/rc7_withdrawal_trial.h' in receipt['sources'] else 'W12_NEARBY_NO_CORRECTED_PROGRESS15S_BOUNDED_REBIND_V1'
 if receipt.get('ble_acquisition_recovery')!=expected or receipt.get('ble_startup_policy')!='W12_USABLE_GM_TRIAL_SHARED_COOLDOWN_V1' or receipt.get('ble_bootstrap_policy')!='W12_COARSE_JOIN200MS_FULL_RTT_GUARD_V1' or receipt.get('ble_bootstrap_uncertainty_limit_us')!=200000:raise ValueError('W12 bounded BLE acquisition policies missing')
 for suffix in ('/native_g1.cpp','/native_main.cpp','/legacy/display.cpp'):
  rows=[r for r in compiled if r['file'].endswith(suffix)]
  if len(rows)!=1 or '-DPTOB_W12_BLE_RECOVERY=1' not in rows[0]['command'].split():raise ValueError('W12 recovery owner/status layout not compiled: '+suffix)
  if 'legacy/portrait.inc' in receipt.get('sources',{}) and '-DPTOB_W12_PORTRAIT=1' not in rows[0]['command'].split():raise ValueError('Portrait renderer/status layout not compiled: '+suffix)
def validate_inputs(enrollment,device):
 required={'board','factory_mac','device_id','label','legacy_wire_id'}
 if not required<=set(device) or set(device)-required-{'gnss_profile','provisional_path','lora_phase'}:raise ValueError('Unexpected device fields')
 provisional_profile(device)
 lora_phase(device)
 if 'gnss_profile' in device and device['gnss_profile']!=GNSS_PROFILE:raise ValueError('Unsupported GNSS route; explicit reviewed W12 L76K RX39/PPS41 profile required')
 return validate_binding(enrollment,device,'meshnology_w12_esp32s3')

def validate_binding(enrollment,device,board):
 if set(enrollment)!={'group_id','key_epoch','psk'}:raise ValueError('Expected shared group enrollment schema')
 group=enrollment['group_id'];epoch=enrollment['key_epoch'];key=bytes.fromhex(enrollment['psk'])
 if not(re.fullmatch('[0-9a-f]{16}',group) and int(group,16) and type(epoch)is int and 0<epoch<2**32 and len(key)==32 and any(key)):raise ValueError('Invalid group enrollment')
 mac=device['factory_mac'];identity=device['device_id'];label=device['label'];wire=device['legacy_wire_id']
 if not(device['board']==board and re.fullmatch('[0-9a-f]{2}(:[0-9a-f]{2}){5}',mac) and int(mac.replace(':',''),16) and not int(mac[:2],16)&1 and identity=='0000'+mac.replace(':','') and re.fullmatch('[A-Za-z0-9_-]{1,24}',label) and type(wire)is int and 1<=wire<=254):raise ValueError('Explicit factory binding/label required')
 return key

def gnss_map_diagnostic(device,enabled):
 if type(enabled)is not bool:raise ValueError('Explicit boolean fast-map diagnostic selection required')
 if enabled and (device.get('board')!='meshnology_w12_esp32s3' or device.get('gnss_profile')!=GNSS_PROFILE):raise ValueError('Fast-map diagnostic requires the explicit verified W12 L76K profile')
 return enabled

def validate_map_compilation(receipt,device,compiled,config):
 enabled=gnss_map_diagnostic(device,receipt.get('gnss_fast_map_diagnostic'))
 for suffix in ('/native_main.cpp','/gnss_pps.cpp','/s3_clock_reference.c'):
  matches=[row['command'].split() for row in compiled if row['file'].endswith(suffix)]
  if len(matches)!=1:raise ValueError('One exact compiled fast-map source required: '+suffix)
  tokens=matches[0];prefix='-DPTOB_W12_GNSS_FAST_MAP_DIAGNOSTIC='
  if [x for x in tokens if x.startswith(prefix)]!=[prefix+str(int(enabled))]:raise ValueError('Compiled fast-map treatment differs from explicit build option')
  if enabled:
   for flag in ('-DV12_R2_RX_SHADOW=1','-DW12_COPY_BOARD_PROFILE=12','-DW12_GNSS_VERIFIED_INPUTS=1','-DW12_GNSS_W12_POWER=1','-DW12_GNSS_RX_PIN=39','-DW12_GNSS_PPS_PIN=41','-DW12_GNSS_BAUD=9600'):
    prefix=flag.split('=',1)[0]+'='
    if [x for x in tokens if x.startswith(prefix)]!=[flag]:raise ValueError('Fast-map compiled profile/ABI flag missing or ambiguous: '+flag)
 if enabled:
  for flag in ('CONFIG_BT_CTRL_PINNED_TO_CORE=0','CONFIG_ESP_MAIN_TASK_AFFINITY_CPU0=y','CONFIG_ESP_MAIN_TASK_AFFINITY=0x0'):
   if config.splitlines().count(flag)!=1:raise ValueError('Fast-map diagnostic requires the exact validated core0 task/controller configuration')
 return enabled

def validate_size_compilation(receipt,compiled,config):
 size_profile=receipt.get('application_optimization')
 policy={'W12_MAIN_OS_SDK_DEBUG_V1':'-Os','W12_MAIN_OZ_GNSS_SDK_DEBUG_V1':'-Oz',
         'W12_DUAL_GNSS_CONSOLE_DISPLAY_OZ_V1':'-Os',
         'W12_DUAL_GNSS_CLOCK_OZ_V1':'-Os'}.get(size_profile)
 if policy is None:raise ValueError('W12 application size policy missing')
 rows=[row for row in compiled if '__idf_main.dir/' in row['command']]
 if not rows or not any(row['file'].endswith('/native_main.cpp') and '__idf_main.dir/' in row['command'] for row in compiled):raise ValueError('W12 main component compile commands missing')
 for row in rows:
  tokens=shlex.split(row['command'])
  narrow={'W12_DUAL_GNSS_CONSOLE_DISPLAY_OZ_V1':('/native_main.cpp','/legacy/display.cpp'),
          'W12_DUAL_GNSS_CLOCK_OZ_V1':('/native_main.cpp','/legacy/display.cpp','/dual_timing.cpp')}
  expected='-Oz' if row['file'].endswith(narrow.get(size_profile,())) else policy
  optimization=[v for v in tokens if re.fullmatch(r'-O(?:[0-3sgz]|fast)',v)]
  if not optimization or optimization[-1]!=expected:raise ValueError('W12 main component must compile with effective '+expected)
 inlining=receipt.get('main_inlining')
 if inlining not in (None,'DEFAULT','GNSS_MAIN_SHARED_CALLEES_V1'):raise ValueError('Unknown W12 main inlining policy')
 if inlining is not None:
  for row in compiled:
   if '__idf_main.dir/' not in row['command']:continue
   tokens=shlex.split(row['command']);selected=row['file'].endswith('/native_main.cpp') and inlining=='GNSS_MAIN_SHARED_CALLEES_V1'
   flags=[v for v in tokens if v in ('-finline-functions-called-once','-fno-inline-functions-called-once')]
   if flags!=(['-fno-inline-functions-called-once'] if selected else []):raise ValueError('W12 GNSS main inlining selection differs from receipt')
 placement=receipt.get('host_instruction_placement')
 if receipt.get('version') in ('0.2.58','0.2.59','0.2.60','0.2.61','0.2.62','0.2.63','0.2.64','0.2.65','0.2.66','0.2.68','0.2.69','0.2.70','0.2.71','0.2.72','0.2.73'):
  expected='GNSS_LORA_MAIN_COMPACT_V2' if size_profile=='W12_DUAL_GNSS_CLOCK_OZ_V1' and receipt.get('lora_rx') else 'DEFAULT'
  if placement!=expected:raise ValueError('Current W12 instruction placement policy missing')
 if placement not in (None,'DEFAULT','GNSS_LORA_COMPACT_V1','GNSS_LORA_MAIN_COMPACT_V2'):raise ValueError('Unknown W12 host instruction placement')
 compact=placement in ('GNSS_LORA_COMPACT_V1','GNSS_LORA_MAIN_COMPACT_V2')
 if compact and (size_profile!='W12_DUAL_GNSS_CLOCK_OZ_V1' or receipt.get('host_task_allocation_policy')!='GNSS_STATIC_CHECKED_CONFIGURED_STACK_V1' or not receipt.get('lora_rx')):raise ValueError('Compact host placement requires the GNSS/LoRa profile')
 selected=0
 for row in compiled:
  owner=compact and '__idf_main.dir/' in row['command'] and (placement=='GNSS_LORA_MAIN_COMPACT_V2' or row['file'].endswith('/native_g1.cpp'))
  selected+=owner
  flags=[v for v in shlex.split(row['command']) if v in ('-mtarget-align','-mno-target-align')]
  if flags!=(['-mno-target-align'] if owner else []):raise ValueError('W12 host instruction placement differs from receipt')
  host=placement=='GNSS_LORA_MAIN_COMPACT_V2' and '__idf_main.dir/' in row['command'] and row['file'].endswith('/native_g1.cpp')
  guessed=[v for v in shlex.split(row['command']) if v in ('-fguess-branch-probability','-fno-guess-branch-probability')]
  if guessed!=(['-fno-guess-branch-probability'] if host else []):raise ValueError('W12 host branch-probability policy differs from receipt')
 if compact and selected!=(len(rows) if placement=='GNSS_LORA_MAIN_COMPACT_V2' else 1):raise ValueError('Exact compact W12 application compilation required')
 for flag in ('CONFIG_COMPILER_OPTIMIZATION_DEBUG=y','CONFIG_COMPILER_OPTIMIZATION_ASSERTIONS_ENABLE=y','CONFIG_COMPILER_OPTIMIZATION_ASSERTION_LEVEL=2'):
  if flag not in config.splitlines():raise ValueError('SDK optimization/assertion policy changed: '+flag)

def validate_watchdog_config(receipt,config):
 if receipt.get('watchdog_policy') not in ('ALL_MIN5S_STALL5S_FAULT120S_NOTIME300S_V2','ALL_MIN5S_STALL5S_FAULT120S_NOTIME720S_RETAIN_V3'):raise ValueError('Watchdog minimum policy missing')
 for name,scale in [('CONFIG_ESP_INT_WDT_TIMEOUT_MS',1000),('CONFIG_ESP_TASK_WDT_TIMEOUT_S',1000000),('CONFIG_BOOTLOADER_WDT_TIME_MS',1000)]:
  values=re.findall(r'^'+name+r'=([0-9]+)$',config,re.MULTILINE)
  if len(values)!=1 or int(values[0])*scale<5000000:raise ValueError('Watchdog timeout below five seconds: '+name)

def phase_offsets(version=VERSION):
 return {'schema':1,'receive_ns':7671,'relay_residual_ns':3030 if version in ('0.2.8','0.2.9') else 4026,'scope':'W12_RELATIVE_PPS_PROVISIONAL','training':'W12_FINE_BLE100_AND_T096_CHILD_WITH_EXISTING_RECEIVER_CORRECTION','other_units_profiles':'OPERATOR_REQUESTED_UNMEASURED_TRANSFER','RF_bound':'UNKNOWN','UTC_bound':'UNKNOWN'}

def provisional_profile(device):
 p=device.get('provisional_path')
 if p is None:
  if 'provisional_path' in device:raise ValueError('Explicit profile must be an object')
  return None
 required={'schema','scope','offset_ns','root','root_boot','source_epoch','receiver','receiver_source_sha256','receiver_phase_correction_ns','evidence_sha256','baseline_evidence_sha256'}
 if type(p)is not dict or not required<=set(p) or set(p)-required-{'allow_source_epoch_transfer'}:raise ValueError('Unexpected provisional aggregate-path fields')
 if 'allow_source_epoch_transfer' in p and type(p['allow_source_epoch_transfer'])is not bool:raise ValueError('Epoch transfer requires explicit boolean opt-in')
 if type(p['schema'])is not int or p['schema']!=1 or p['scope']!='AGGREGATE_PATH_RELATIVE_PPS':raise ValueError('Wrong provisional profile schema/scope')
 if type(p['offset_ns'])is not int or not -100000<=p['offset_ns']<=100000 or not p['offset_ns']:raise ValueError('Provisional offset outside domain')
 if type(p['source_epoch'])is not int or not 0<p['source_epoch']<2**32:raise ValueError('Exact source epoch required')
 if type(p['receiver_phase_correction_ns'])is not int or not -100000<=p['receiver_phase_correction_ns']<=100000:raise ValueError('Receiver correction metadata required')
 for key in ('root','root_boot','receiver'):
  if not isinstance(p[key],str) or not re.fullmatch('[0-9a-f]{16}',p[key]) or not int(p[key],16):raise ValueError('Exact nonzero identity/boot required: '+key)
 for key in ('receiver_source_sha256','evidence_sha256','baseline_evidence_sha256'):
  if not isinstance(p[key],str) or not re.fullmatch('[0-9a-f]{64}',p[key]) or not int(p[key],16):raise ValueError('Exact evidence/source identity required: '+key)
 identity={**p,'publisher':device['device_id']}
 digest=hashlib.sha256(json.dumps(identity,sort_keys=True,separators=(',',':')).encode()).hexdigest()
 if not int(digest[:16],16):raise ValueError('Zero profile identity')
 return {**identity,'id':digest[:16],'provenance_sha256':digest,'qualification':'PROVISIONAL_AGGREGATE_PATH_UNKNOWN_RF_UTC','residual_jitter':'MEASURE_SEPARATELY_NOT_A_BOUND','source_epoch_transfer':'UNMEASURED_PROVISIONAL' if p.get('allow_source_epoch_transfer',False) else 'EXACT_TRAINING_EPOCH'}

def device_header(device):
 p=provisional_profile(device)
 provisional=''
 if p:
  for key,macro in [('id','ID'),('publisher','PUBLISHER'),('root','ROOT'),('root_boot','ROOT_BOOT')]:provisional+='#define PTOB_PROVISIONAL_'+macro+' UINT64_C(0x'+p[key]+')\n'
  provisional+='#define PTOB_PROVISIONAL_SOURCE_EPOCH '+str(p['source_epoch'])+'\n#define PTOB_PROVISIONAL_OFFSET_NS '+str(p['offset_ns'])+'\n'
  provisional+='#define PTOB_PROVISIONAL_ALLOW_SOURCE_EPOCH_TRANSFER '+str(int(p.get('allow_source_epoch_transfer',False)))+'\n'
  provisional+='#define PTOB_PROVISIONAL_PROVENANCE_SHA256 "'+p['provenance_sha256']+'"\n'
 return provisional+('#pragma once\n#define PTOB_FACTORY_MAC {'+','.join('0x'+x for x in device['factory_mac'].split(':'))+'}\n#define PTOB_DEVICE_LABEL '+json.dumps(device['label'])+'\n#define PTOB_LEGACY_WIRE_ID '+str(device['legacy_wire_id'])+'\n#define PTOB_GNSS_INDICATORS '+str(int('gnss_profile' in device))+'\n')

def fine_header(device,enabled):
 return '#pragma once\n#include <stdint.h>\n#define PTOB_W12_FINE_FACTORY UINT64_C(0x'+device['device_id']+')\n#define PTOB_W12_FINE_RX_GPIO 16\n#define PTOB_W12_FINE_SELECTED '+str(int(enabled))+'\n'

def fine_backend(enabled,legacy=False):
 return {'mode':'MCPWM1_RW_RX_GPIO16_EXPERIMENTAL' if enabled else 'LEGACY_GPTIMER20',
         'counter_hz':80000000 if enabled else 20000000,'coordinate_hz':20000000,
         'fine_slew_threshold_ns':2000 if enabled else 1000,'fine_slew_boundary':'STRICTLY_BELOW' if enabled else 'INCLUSIVE',
         'relay_phase_convention_ns':1568000 if enabled else None,'direct_GR3':'DESCRIPTOR_ONLY' if legacy else 'PDU191_FINE_LEGACY_PDU159_DESCRIPTOR',
         'RF_bound':'UNKNOWN','UTC_bound':'UNKNOWN','hardware_validation':'NOT_PERFORMED'}

def validate_fine_compilation(receipt,device,compiled):
 enabled=receipt.get('fine_clock')
 if type(enabled)is not bool or receipt.get('clock_backend')!=fine_backend(enabled,receipt.get('version')=='0.1.23'):raise ValueError('Exact fine-clock backend metadata required')
 if enabled and (receipt['listening_percent']!=100 or receipt.get('gnss_fast_map_diagnostic')):raise ValueError('Fine clock requires BLE100 and ordinary GNSS mapping')
 if enabled and provisional_profile(device):raise ValueError('Descriptor aggregate offsets cannot transfer to the fine backend')
 for suffix in ('/native_main.cpp','/gnss_pps.cpp','/native_g1.cpp','/periodic_rx.cpp'):
  rows=[row['command'].split() for row in compiled if row['file'].endswith(suffix)]
  if len(rows)!=1:raise ValueError('One exact fine-clock source required: '+suffix)
  if [x for x in rows[0] if x.startswith('-DPTOB_W12_FINE_CLOCK')]!=(['-DPTOB_W12_FINE_CLOCK=1'] if enabled else []):raise ValueError('Compiled fine-clock domain differs from selection')
 owners=[row for row in compiled if row['file'].endswith('/w12_fine_clock.cpp')]
 if len(owners)!=int(enabled):raise ValueError('Fine-clock peripheral owner differs from selection')
 return enabled

def verify_sdk(sdk,lock):
 pin=lock['esp_idf']
 if git(sdk,'rev-parse','HEAD')!=pin['commit'] or git(sdk,'status','--porcelain','--untracked-files=all'):raise ValueError('Pinned clean public ESP-IDF required')
 status=git(sdk,'submodule','status','--recursive')
 if any(line[:1] in '-+U' and not line.endswith('components/openthread/openthread/third_party/mbedtls/repo') for line in status.splitlines()):raise ValueError('SDK submodule missing or wrong revision')
 subprocess.run(['git','-C',str(sdk),'submodule','foreach','--recursive','--quiet','test -z "$(git status --porcelain --untracked-files=all)"'],check=True,stdout=subprocess.DEVNULL)
 for name,hashkey in [('components/bt/controller/lib_esp32c3_family/esp32s3/libbtdm_app.a','controller_sha256'),('components/esp_driver_gptimer/src/gptimer_priv.h','gptimer_private_header_sha256')]:
  if sha(sdk/name)!=pin[hashkey]:raise ValueError('SDK controller/private ABI mismatch')
 for name,digest in lock.get('fine_capture_abi_sha256',{}).items():
  if sha(sdk/name)!=digest:raise ValueError('Pinned fine-capture ABI changed: '+name)
 return status

def lora_phase(device):
 phase=device.get('lora_phase')
 if phase is None:return {'emitter':'0000000000000000','root':'0000000000000000','ns':0}
 if (not isinstance(phase,dict) or set(phase)!={'emitter','root','ns'} or
     any(not isinstance(phase[k],str) or not re.fullmatch('[0-9a-f]{16}',phase[k]) or not int(phase[k],16) for k in ('emitter','root')) or
     type(phase['ns']) is not int or abs(phase['ns'])>20000000):
  raise ValueError('Expected exact LoRa emitter/root and signed phase correction within 20 ms')
 return phase

def lora_header(device,enrollment,transmitter,enabled=None,phase_supported=True):
 key=bytes.fromhex(enrollment['psk'])
 enable='' if enabled is None else '#define PTOB_W12_LORA_ENABLED '+str(int(enabled))+'\n'
 phase=lora_phase(device)
 calibration=f"#define PTOB_W12_LORA_CAL_EMITTER UINT64_C(0x{phase['emitter']})\n#define PTOB_W12_LORA_CAL_ROOT UINT64_C(0x{phase['root']})\n#define PTOB_W12_LORA_CAL_NS ({phase['ns']})\n" if phase_supported else ''
 return '#pragma once\n#include <cstdint>\n#define PTOB_W12_FACTORY_ID UINT64_C(0x'+device['device_id']+')\n#define PTOB_W12_LORA_TX_FACTORY UINT64_C(0x'+transmitter+')\n#define PTOB_W12_GROUP_ID UINT64_C(0x'+enrollment['group_id']+')\n#define PTOB_W12_KEY_EPOCH '+str(enrollment['key_epoch'])+'\n'+enable+calibration+'static constexpr uint8_t PTOB_W12_GROUP_KEY[32]={'+','.join(map(str,key))+'};\n'
def verify_radio(path,lock):
 if git(path,'rev-parse','HEAD')!=lock['radiolib']['commit'] or git(path,'status','--porcelain','--untracked-files=all'):raise ValueError('Pinned clean public RadioLib required')
 if sha(path/'license.txt')!=lock['radiolib']['license_sha256']:raise ValueError('RadioLib license changed')
def validate_dual_compilation(r,compiled):
 tokens=next(x['command'].split() for x in compiled if x['file'].endswith('/native_main.cpp'))
 if bool(r.get('rc1_spaced_followups'))!=('-DPTOB_W12_RC1_SPACED_FOLLOWUPS=1' in tokens):raise ValueError('Spaced follow-up compilation differs from receipt')
 for flag in ('-DPTOB_W12_SYNC_WATCHDOG=1','-DPTOB_W12_DUAL_UI=1','-DPTOB_W12_LORA_RX=1' if r['lora_rx'] else '-DV12_LORA_FORCED_OFF=1'):
  if flag not in tokens:raise ValueError('Missing compiled runtime feature: '+flag)
 if bool(r.get('rc2_deferred_followups'))!=('-DPTOB_W12_RC2_DEFERRED_FOLLOWUPS=1' in tokens):raise ValueError('RC2 deferred compilation differs from receipt')
 if bool(r.get('rc1_sync_skip_one'))!=('-DPTOB_W12_RC1_SKIP_ONE=1' in tokens):raise ValueError('RC1 skip compilation differs from receipt')
 if r.get('rc9'):
  if '-DPTOB_RC9=1' not in tokens or not r['lora_rx'] or not r['estimated_relay']:raise ValueError('RC9 compile/profile mismatch')
 extended=r['version'] in ('0.2.39','0.2.40','0.2.41','0.2.42','0.2.43','0.2.44','0.2.45','0.2.46','0.2.49','0.2.50','0.2.51','0.2.52','0.2.53','0.2.54','0.2.55','0.2.56','0.2.57','0.2.58','0.2.59','0.2.60','0.2.61','0.2.62','0.2.63','0.2.64','0.2.65','0.2.66','0.2.68','0.2.69','0.2.70','0.2.71','0.2.72','0.2.73')
 if r.get('no_time_sync_watchdog_us')!=(720000000 if extended else 300000000):raise ValueError('Watchdog metadata differs')
 if extended and '-DV12_NO_TIME_SYNC_US=720000000' not in tokens:raise ValueError('Compiled W12 no-time watchdog differs')
 if r['lora_rx'] and not r['fine_clock']:raise ValueError('LoRa requires fine counter')

def main():
 match=re.search(r'^set\(PROJECT_VER "([^\"]+)"\)$',(APP/'CMakeLists.txt').read_text(),re.MULTILINE)
 if not match or match.group(1)!=VERSION:raise ValueError('Python/CMake firmware versions must agree before building')
 p=argparse.ArgumentParser(description=__doc__)
 p.add_argument('--rc1-spaced-followups',action='store_true',help='RC1 trial preferring verified corrections two and three events behind the next nominal carrier')
 for name in ['idf','out','enrollment','device-config']:p.add_argument('--'+name,type=Path,required=True)
 p.add_argument('--rc2-deferred-followups',action='store_true',help='Time an earlier RC2 event after its physically preceding parent original is verified')
 p.add_argument('--rc1-sync-skip-one',action='store_true',help='W12 BLE100 relay trial: allow one upstream event skip for an admitted RC1 parent')
 p.add_argument('--profile',choices=['RC'],required=True);p.add_argument('--listening-percent',type=int,choices=[50,100],default=100)
 p.add_argument('--state-machine-receipt',type=Path,help='Passing source-bound coupled receiver receipt; required outside development')
 p.add_argument('--rc9',action='store_true');p.add_argument('--fine-clock',action='store_true',help='Experimental fixed W12 GPIO16 80MHz fine receiver, BLE100 only; physical validation separate');p.add_argument('--gnss-fast-map-diagnostic',action='store_true');p.add_argument('--estimated-relay',action='store_true');p.add_argument('--registry',type=Path,default=REPO/'registry/example.json');p.add_argument('--radiolib',type=Path);p.add_argument('--lora-transmitter-factory',default='0000000000000000',help='Deprecated legacy hint; authenticated META selects emitters dynamically');p.add_argument('--development',action='store_true');p.add_argument('--generator',choices=['Unix Makefiles','Ninja'],default='Ninja' if shutil.which('ninja') else 'Unix Makefiles');p.add_argument('--compiler-cache',type=Path);a=p.parse_args()
 os.umask(0o077);sdk=a.idf.resolve();out=a.out.resolve()
 if a.rc1_spaced_followups and not a.estimated_relay:p.error('Spaced follow-ups require an estimated relay')
 if not a.development and not a.state_machine_receipt:p.error('Candidate build requires --state-machine-receipt from firmware/n30/tools/receiver_state_tests.py')
 if a.state_machine_receipt:check_receiver_state_gate(a.state_machine_receipt)
 if out.exists() or REPO/'artifacts' not in out.parents:p.error('Fresh output directory below ignored artifacts/ required')
 if a.rc2_deferred_followups and not (a.estimated_relay and a.fine_clock):p.error('Deferred RC2 requires an estimated relay with the fine clock')
 if a.rc1_sync_skip_one and not a.estimated_relay:p.error('RC1 skip trial requires the estimated relay profile')
 if a.estimated_relay and a.listening_percent!=100:p.error('Estimated relay requires BLE100')
 if a.fine_clock and (a.listening_percent!=100 or a.gnss_fast_map_diagnostic):p.error('Fine clock requires BLE100 and ordinary GNSS mapping')
 for path in [a.enrollment,a.device_config]:
  if subprocess.run(['git','-C',str(REPO),'check-ignore','--quiet',str(path.resolve())]).returncode:p.error('Enrollment and device inputs must be Git-ignored')
 repository_dirty=bool(git(REPO,'status','--porcelain','--untracked-files=all'))
 # Only the complete W12 source closure and registry generator affect this
 # image. Preserve/report unrelated work without mislabeling committed sources.
 dirty=bool(git(REPO,'status','--porcelain','--untracked-files=all','--','firmware/w12','registry/registry.py','tools/compiler_cache.py','tools/firmware_artifacts.py',*['firmware/t096/'+n for n in T096_LORA_FILES]))
 if dirty and not a.development:p.error('Commit reviewed public inputs before a candidate build')
 lock=json.loads((APP/'dependencies.lock.json').read_text());modules=verify_sdk(sdk,lock)
 e=json.loads(a.enrollment.read_text());d=json.loads(a.device_config.read_text());key=validate_inputs(e,d);fast_map=gnss_map_diagnostic(d,a.gnss_fast_map_diagnostic);registry=load_registry(a.registry)
 if a.fine_clock and provisional_profile(d):p.error('Fine clock requires an uncalibrated device input; descriptor offsets cannot transfer')
 if provisional_profile(d) and not(a.estimated_relay and a.listening_percent==100):p.error('Provisional aggregate-path profile requires estimated relay BLE100')
 tx=a.lora_transmitter_factory
 if not re.fullmatch('[0-9a-f]{16}',tx) or (int(tx,16) and (registry['devices'].get(tx,{}).get('target')!='t096' or tx==d['device_id'])):p.error('Exact registry T096 transmitter factory required')
 if (int(tx,16) and not a.radiolib) or (a.radiolib and not a.fine_clock):p.error('LoRa RX requires fine clock and public RadioLib; legacy transmitter hint cannot enable it alone')
 if a.rc9 and not(a.radiolib and a.estimated_relay):p.error('RC9 requires LoRa RX and BLE100 relay owner')
 if 'lora_phase' in d and not a.radiolib:p.error('LoRa phase correction requires LoRa RX')
 if a.radiolib:verify_radio(a.radiolib.resolve(),lock)
 out.mkdir(parents=True);target=out/'target';target.mkdir();inputs=out/'local';inputs.mkdir()
 paths=source_map();sources={n:sha(f) for n,f in paths.items()};source_hash=hashlib.sha256(json.dumps(sources,sort_keys=True,separators=(',',':')).encode()).hexdigest()
 runtime=runtime_sources(sources);runtime_hash=hashlib.sha256(json.dumps(runtime,sort_keys=True,separators=(',',':')).encode()).hexdigest()
 for n in sources:
  q=out/'source'/n;q.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(paths[n],q)
 for path,name in [(a.enrollment,'enrollment.json'),(a.device_config,'device.json'),(a.registry,'registry.json'),(REPO/'registry/registry.py','registry_generator.py')]:shutil.copyfile(path,inputs/name)
 (inputs/'ptob_registry.h').write_text(registry_header(registry))
 (inputs/'ptob_device.h').write_text(device_header(d))
 (inputs/'w12_lora_config.h').write_text(lora_header(d,e,tx,enabled=bool(a.radiolib)))
 (inputs/'w12_fine_config.h').write_text(fine_header(d,a.fine_clock))
 # Registry/generator/device hashes bind display metadata and local input changes into runtime enrollment identity.
 enrollment_header=inputs/'r2-enrollment.h';enrollment_header.write_text('/* runtime_source:'+runtime_hash+' registry:'+sha(a.registry)+' generator:'+sha(REPO/'registry/registry.py')+' device:'+sha(a.device_config)+' */\nstatic const r2_group_enrollment provision={{{'+','.join(map(str,key))+'},UINT64_C(0x'+e['group_id']+'),'+str(e['key_epoch'])+'},UINT64_C(0x'+d['device_id']+'),'+json.dumps(d['label'])+',40000};\n')
 r={'schema':1,'stack_evidence_contract':'W12_PROFILE_STACK_V1','ble_acquisition_recovery':'W12_REBIND15S_SELECTED_PARENT_LIVE_LEASE_CANCEL_DRAIN_V2','ble_startup_policy':'W12_USABLE_GM_TRIAL_SHARED_COOLDOWN_V1','ble_bootstrap_policy':'W12_COARSE_JOIN200MS_FULL_RTT_GUARD_V1','ble_bootstrap_uncertainty_limit_us':200000,'artifact_class':'PTOB_W12_RC','version':VERSION,'status':'INCOMPLETE','public_commit':git(REPO,'rev-parse','HEAD'),'source_dirty':dirty,'repository_dirty':repository_dirty,'source_sha256':source_hash,'sources':sources,'runtime_sources':runtime,'runtime_source_sha256':runtime_hash,'dependencies':lock,'sdk_path':str(sdk),'app_path':str(APP),'sdk_submodules':modules.splitlines(),'time_zone_contract':'COARSE_TZ_V1_ORDERED_DYNAMIC_LOCAL_DISPLAY','button_power_contract':'PORTRAIT_MENU_HOLD2_DRAIN2_RELEASE40_V1','shadow_holdover_contract':'BLE_THERMAL_SHADOW_120S_RATE_ANCHOR_V3','holdover_servo_contract':'BLE_RATE_CONSENSUS_TEMPERATURE_SHADOW_V3','holdover_rate_contract':'CAUSAL_CHANNEL16_32_MEDIAN_DELTA5_V1','holdover_horizon_contract':'SAMPLED_PREFIX_Q99_1US_WITNESS_V2','holdover_temperature_policy':'SHADOW_ONLY','holdover_test_contract':'FINITE_LOCAL_OUTPUT_120S_BLE_WITNESS_V1','host_task_allocation_policy':'GNSS_STATIC_CHECKED_CONFIGURED_STACK_V1' if 'gnss_profile' in d else 'SDK_DYNAMIC_V1','application_optimization':'W12_MAIN_OS_SDK_DEBUG_V1','build_generator':a.generator,'compiler_cache':'LOCAL_512M' if a.compiler_cache else 'DISABLED','profile':'RC','listening_percent':a.listening_percent,'estimated_relay':a.estimated_relay,'tx_actual_capture':False,'precision':'UNQUALIFIED','installed':False,'fine_clock':a.fine_clock,'no_time_sync_watchdog_us':720000000,'no_time_retention_policy':'HEALTHY_RX_OR_LEARNED_BOOT_CACHE_NO_ABSENCE_RESET_V2','watchdog_diagnostics':'INPUTS_TIMERS_RTC_BLE_REBINDS_CRC_V1','watchdog_policy':'ALL_MIN5S_STALL5S_FAULT120S_NOTIME720S_RETAIN_V3','watchdog_minimum_us':5000000,'watchdog_worker_stall_us':5000000,'clock_selection_policy':'MAIN_QUALIFIED30S_PAUSE_PERMISSION1500MS_LORA_RETURN_V4' if a.radiolib else None,'lora_snapshot_policy':'PRIOR_CLOCK_OBSERVATION_LABEL_FRESH250MS_ORIGINAL_LEASE_V1' if a.radiolib else None,'lora_contract':'PASSIVE_WIRE3_SCHEDULE8_LR2021_HEADER_VALID_FIXED922400_SF11_BW500_CR8_RX_ONLY_V1' if a.radiolib else None,'lora_event_delay_ns':99328000 if a.radiolib else None,'lora_calibration':'ENGINEERING_SYMBOL_MODEL_UNCALIBRATED_LR2021_ENDPOINT_UNKNOWN' if a.radiolib else None,'rc9_passive_bridge':'PASSIVE_TIME_V2_LEADER_AND_SNAPSHOT_EXPIRY' if a.rc9 else None,'lora_rx':bool(a.radiolib),'rc9':a.rc9,'pa_termination_policy':'SDK_HCI_ACK_EXACT_OWNER_V1','leader_recovery_policy':'FENCED_SCOPE_CACHE_CLEAR_1500MS_V3','gm_successor_policy':'GM7_V3_AUTHENTICATED_NOMINEE_RECOVERY_3S_V1','rc9_server_recovery_policy':'QUALIFIED_BLE_DISPLAY_DRAIN_ORIGINAL_CHILD_LEASE_V1' if a.rc9 else None,'fallback_recovery_policy':'AUTO_RC9_PASSIVE_NORMAL_RETRY_V1' if a.rc9 else None,'lora_transmitter_factory':tx,'radiolib_path':str(a.radiolib.resolve()) if a.radiolib else None,'clock_backend':fine_backend(a.fine_clock),'gnss_fast_map_diagnostic':fast_map,'registry_sha256':sha(a.registry),'registry_generator_sha256':sha(REPO/'registry/registry.py'),'enrollment_mode':'LOCAL_BUILD_TIME_NO_NVS_WRITE','device_config_sha256':sha(a.device_config),'provisional_path_profile':provisional_profile(d),'phase_offsets':phase_offsets(),'bluetooth_clock_map':'FINE_RAW_CURRENT_BRACKET' if a.fine_clock else 'GPTIMER_DRIVER_BRACKET','programmed_clock_projection':'MEAN4_VALIDATED_NO_TRIMMING' if a.estimated_relay else None}
 r['rc2_deferred_followups']=a.rc2_deferred_followups
 r['rc1_sync_skip_one']=a.rc1_sync_skip_one
 r['rc1_spaced_followups']=a.rc1_spaced_followups
 r['relay_path_diagnostic']='RC7_ADMITTED_PATH_SNAPSHOT_V2'
 r['receiver_state_gate']={'receipt':str(a.state_machine_receipt.resolve()),'sha256':sha(a.state_machine_receipt),'status':'PASS_SOURCE_BOUND_OFFLINE'} if a.state_machine_receipt else None
 if a.radiolib:r.update(clock_selection_policy='COMMON_FINE20_BLE_THEN_LORA_MONOTONIC_V1',lora_phase=lora_phase(d))
 r['direct_parent_gap_policy']='SAME_DIRECT_PHYSICAL_TRAIN_STALL15S_NO_TIME_V2'
 r['lora_owner_contract']='PERSISTENT_MODE_COOKIE_REVOKE_FENCE_DRAIN200MS_V2'
 r['lora_reset_readback']='INPUT_OUTPUT_PAD_LEVEL_OFF_PROOF_V1'
 r['cap_activity_guard']='SDK_ACTIVE_STOP_BEFORE_DATA_REMOVE_V1'
 r['att_hci_diagnostics']='HEADER_ONLY_ATT_BOUNDARY_CREDITS_FORWARD_ONCE_V1'
 r['att_access_diagnostics']='W12_PRE_GATE_ATT_ACCESS_AND_FROZEN_GATT_SUBMIT_V1'
 r['acl_scheduling_guard']='W12_SCAN_OFF_ALL_ACL_POST_YIELD_RECHECK_ORIGINAL_BUDGET_V1'
 r['relay_cap_retry']='PAUSED_CAP_DATA207_RECREATE_ONCE_FULL500MS_POST_RETURN_V4'
 r['host_control_stack_contract']='W12_HOST_CONTROL_LOG_RESERVE4096_V1'
 r['observer_queue_slots']=8
 r['cap_hci_diagnostics']='CAP2037_BEGIN_RETURN_ACK_NO_PAYLOAD_V1'
 r['main_inlining']='GNSS_MAIN_SHARED_CALLEES_V1' if 'gnss_profile' in d else 'DEFAULT'
 r['host_instruction_placement']='GNSS_LORA_MAIN_COMPACT_V2' if a.radiolib and 'gnss_profile' in d else 'DEFAULT'
 if a.radiolib and 'gnss_profile' in d:r['application_optimization']='W12_DUAL_GNSS_CLOCK_OZ_V1'
 r['lora_selection_policy']='AUTH_META_FIELD_EMITTER_FOUR_NON_EVICTING_REPLAY_FLOORS_V1'
 r['source_renewal_policy']='AUTH_GR3_MATCHED_ORIGINAL_MIN_BOTH_GRANTS_V1'
 r['dual_state_diagnostics']='COMMON_FINE20_PARENT8_LORA_CRC_V3' if a.radiolib else 'MAIN_ELIGIBILITY_DWELL_FIRST_LOSS_PARENT8_LORA_CRC_V2'
 dump(out/'receipt.json',r)
 env=os.environ.copy()
 for k in ['CFLAGS','CXXFLAGS','CPPFLAGS','LDFLAGS','EXTRA_COMPONENT_DIRS','SDKCONFIG_DEFAULTS']:env.pop(k,None)
 # This target has no managed components; use only the pinned SDK and local source.
 cache=None
 if a.compiler_cache:
  sys.path.insert(0,str(REPO/'tools'))
  from compiler_cache import environment as cache_environment
  cache,cache_env=cache_environment(REPO,'native-w12',a.compiler_cache);env.update(cache_env)
  env['PATH']=str(Path(cache).parent)+os.pathsep+env.get('PATH','')
 env.update(IDF_COMPONENT_MANAGER='0',IDF_PATH=str(sdk),PYTHONPYCACHEPREFIX=str(out/'pycache'),IDF_CCACHE_ENABLE='1' if cache else '0')
 command=[sys.executable,str(sdk/'tools/idf.py'),'-C',str(APP),'-B',str(target),'-G',a.generator,'-D','SDKCONFIG='+str(target/'sdkconfig'),'-D','V12_SOURCE_REVISION='+r['public_commit'],'-D','V12_R2_ENROLLMENT_HEADER='+str(enrollment_header),'-D','PTOB_DEVICE_HEADER='+str(inputs/'ptob_device.h'),'-D','PTOB_REGISTRY_HEADER='+str(inputs/'ptob_registry.h'),'-D','PTOB_FINE_HEADER='+str(inputs/'w12_fine_config.h'),'-D','PTOB_W12_FINE_CLOCK='+('ON' if a.fine_clock else 'OFF'),'-D','PTOB_W12_GNSS_INDICATORS='+('ON' if 'gnss_profile' in d else 'OFF'),'-D','PTOB_W12_GNSS_FAST_MAP_DIAGNOSTIC='+('ON' if fast_map else 'OFF'),'-D','V12_R2_G1_LISTENING_PERCENT='+str(a.listening_percent),'-D','V12_R2_RC7_TX_ESTIMATE_LAB='+('ON' if a.estimated_relay else 'OFF'),'-D','CCACHE_ENABLE='+('ON' if cache else 'OFF')]
 command+=['-D','PTOB_W12_RC2_DEFERRED_FOLLOWUPS='+('ON' if a.rc2_deferred_followups else 'OFF')]
 command+=['-D','PTOB_W12_RC1_SKIP_ONE='+('ON' if a.rc1_sync_skip_one else 'OFF')]
 command+=['-D','PTOB_W12_RC1_SPACED_FOLLOWUPS='+('ON' if a.rc1_spaced_followups else 'OFF')]
 command+=['-D','PTOB_LORA_HEADER='+str(inputs/'w12_lora_config.h'),'-D','PTOB_W12_LORA_RX='+('ON' if a.radiolib else 'OFF'),'-D','PTOB_RADIOLIB='+str(a.radiolib.resolve() if a.radiolib else '')]
 command+=['-D','PTOB_RC9='+('ON' if a.rc9 else 'OFF'),'build']
 dump(out/'command.json',command)
 build_started=time.monotonic()
 try:
  with (out/'build.log').open('w') as log:subprocess.run(command,env=env,cwd=REPO,stdout=log,stderr=subprocess.STDOUT,check=True,timeout=900)
  compile_seconds=time.monotonic()-build_started
  verify_sdk(sdk,lock)
  if sources!={n:sha(f) for n,f in source_map().items()}:raise ValueError('Source changed during build')
  image=target/'ptob_w12.bin'
  if not 0<image.stat().st_size<=lock['application_max_bytes']:raise ValueError('Application exceeds preserved slot ceiling')
  config=(target/'sdkconfig').read_text()
  validate_watchdog_config(r,config)
  for k in ['CONFIG_BT_NIMBLE_NVS_PERSIST=y','CONFIG_ESP_PHY_CALIBRATION_AND_DATA_STORAGE=y']:
   if k in config:raise ValueError('Forbidden storage/radio configuration')
  validate_fine_compilation(r,d,json.loads((target/'compile_commands.json').read_text()))
  validate_gm_successor_compilation(r,json.loads((target/'compile_commands.json').read_text()))
  validate_ble_recovery_compilation(r,json.loads((target/'compile_commands.json').read_text()))
  validate_map_compilation(r,d,json.loads((target/'compile_commands.json').read_text()),config)
  validate_size_compilation(r,json.loads((target/'compile_commands.json').read_text()),config)
  compiler=next(x for x in json.loads((target/'compile_commands.json').read_text()) if x['file'].endswith('/native_main.cpp'))
  toolchain_version=subprocess.check_output([next(t for t in shlex.split(compiler['command']) if re.search(r'xtensa-esp32s3-elf-(?:gcc|g\+\+)$',t)),'-dumpfullversion'],text=True).strip()
  if toolchain_version!='14.2.0':raise ValueError('Expected Xtensa GCC14.2.0')
  compiler_path=Path(next(t for t in shlex.split(compiler['command']) if re.search(r'xtensa-esp32s3-elf-(?:gcc|g\+\+)$',t)))
  compiler_banner=subprocess.check_output([str(compiler_path),'--version'],text=True).splitlines()[0]
  if 'esp-14.2.0_20260121' not in compiler_banner:raise ValueError('Compiler release mismatch')
  r['compiler_version']=compiler_banner
  nm=str(compiler_path.with_name(re.sub(r'(g\+\+|gcc)$','nm',compiler_path.name)))
  symbols=subprocess.check_output([nm,str(target/'ptob_w12.elf')],text=True)
  if re.search(r'\b(esp_wifi_init|esp_wifi_start|nvs_flash_init|nvs_set_blob|nvs_set_u32)\b',symbols):raise ValueError('Unexpected WiFi activation or NVS write dependency')
  validate_dual_compilation(r,json.loads((target/'compile_commands.json').read_text()))
  validate_gm_successor_compilation(r,json.loads((target/'compile_commands.json').read_text()))
  validate_ble_recovery_compilation(r,json.loads((target/'compile_commands.json').read_text()))
  identity=json.loads((target/'v12_build_identity.json').read_text());r.update(runtime_identity=identity,application='target/ptob_w12.bin',application_sha256=sha(image),application_bytes=image.stat().st_size,artifacts={str(q.relative_to(out)):sha(q) for q in out.rglob('*') if q.is_file() and (q.suffix in ['.bin','.elf','.map','.su'] or q.name in ['sdkconfig','compile_commands.json','v12_build_identity.json','r2-enrollment.h','ptob_device.h','ptob_registry.h','enrollment.json','device.json','registry.json','registry_generator.py','w12_fine_config.h','w12_lora_config.h'])},status='DEVELOPMENT_NOT_FLASHABLE' if dirty else 'BUILD_COMPLETE_PHYSICAL_UNKNOWN')
  from stack_budget import check as check_main_stack
  r['main_stack_budget']=check_main_stack(out)
  r['compiled_sources']={}
  for row in json.loads((target/'compile_commands.json').read_text()):
   q=Path(row['file']).resolve()
   for prefix,base in [('sdk',sdk),('app',APP),('t096',REPO/'firmware/t096'),('generated',out),*([('radiolib',a.radiolib.resolve())] if a.radiolib else [])]:
    if q.is_relative_to(base):r['compiled_sources'][prefix+'/'+str(q.relative_to(base))]=sha(q);break
   else:raise ValueError('Unexpected compiled source')
  if a.radiolib:
   verify_radio(a.radiolib.resolve(),lock)
   for q in a.radiolib.resolve().rglob('*'):
    if q.is_file() and '.git' not in q.parts:
     dest=out/'dependencies/RadioLib'/q.relative_to(a.radiolib.resolve());dest.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(q,dest)
   r['radiolib_sources']={str(q.relative_to(out/'dependencies/RadioLib')):sha(q) for q in (out/'dependencies/RadioLib').rglob('*') if q.is_file()}
  dump(out/'receipt.json',r)
  from inspect_build import inspect
  dump(out/'inspection.json',inspect(out,allow_development=a.development))
  if cache:
   from compiler_cache import finish
   finish(cache,env)
  dump(out/'build-timing.json',{'native_compile_seconds':round(compile_seconds,4),'validation_seconds':round(time.monotonic()-build_started-compile_seconds,4),'generator':a.generator,'compiler_cache':bool(cache)})
  if cache:(out/'cache-statistics.log').write_text(subprocess.check_output([cache,'--show-stats'],env=env,text=True))
  print('Build and standalone identity/layout checks passed:',out)
 except BaseException:r['status']='FAILED';dump(out/'receipt.json',r);raise
if __name__=='__main__':
    import sys
    sys.path.insert(0, str(REPO / 'tools'))
    from firmware_artifacts import run_builder
    run_builder(main, REPO)
