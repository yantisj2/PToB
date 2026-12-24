#!/usr/bin/env python3
"""Actual W12 passive LoRa diagnostic builder/writer/parser; fixed bounds, no USB."""
import os
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse,hashlib,json,subprocess,re,zlib
from pathlib import Path
from lora_console import Parser
from framed_console import require_coverage
APP=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser();p.add_argument('--out',type=Path,required=True);p.add_argument('--tz',action='store_true');a=p.parse_args();out=a.out.resolve();out.mkdir(parents=True,exist_ok=False)
s=(APP/'main/native_main.cpp').read_text();start=s.index('[[gnu::noinline]] void lora_status_frame');end=s.index('\n}\n#endif',start)+2;(out/'actual_lora_frame.inc').write_text(s[start:end])
start=s.index('[[gnu::noinline]] void diagnostic_header');end=s.index('\n}\n#endif',start)+2;(out/'actual_ui_clock.inc').write_text(s[start:end])
flags=['-std=c++20','-O1','-g','-Wall','-Wextra','-Werror','-Wno-sign-compare','-fsanitize=address,undefined','-fno-sanitize-recover=all','-DV12_R2_ENABLED=1','-DPTOB_W12_BLE_RECOVERY=1','-DPTOB_RC9=1']
if a.tz:flags+=['-DR2_TZ_WIRE=1']
for q in (out,APP/'tests/console_fakes',APP/'main',APP/'main/r2/r2-g1',APP/'main/r2/rc7/include'):flags+=['-I'+str(q)]
subprocess.run([os.environ.get('CXX','/opt/homebrew/opt/llvm/bin/clang++' if Path('/opt/homebrew/opt/llvm/bin/clang++').is_file() else 'clang++'),*flags,APP/'tests/lora_console_worker_test.cpp','-o',out/'writer'],check=True);subprocess.run([out/'writer',out/'wire.txt'],check=True)
m=dict(factory_mac='02:00:00:00:00:05',source_commit='0'*40,build_id='0'*64,console_frame_bytes=8704,fault_watchdog='SUSTAINED_FAULT_120S_V1',r2_profile='r2-g1',r2_enrollment_sha256='0'*64,r2_group_id='0000000000000011',r2_key_epoch=9,r2_client_identity='0000020000000005')
wire=(out/'wire.txt').read_bytes();frames=Parser('0000000000000abc',m,'0000000000001234').feed(wire);assert len(frames)==1;require_coverage(frames[0]);assert len(frames[0]['rows'])==10
assert frames[0]['rows']['W12_UI_CLOCK']['lui']=='11/4294967295'
assert {k:frames[0]['rows']['W12_V12_STATUS'][k] for k in ('heap_free','heap_largest')}==dict(heap_free='24000',heap_largest='12000')
mesh=frames[0]['rows']['W12_R2_STATUS'];assert mesh['dual_schema']=='3' and mesh['parent_view']=='RING8' and len(mesh['parent_events'])==8 and len(wire)<=8704
def re_crc(raw):
 body,end=raw.split(b'W12_V12_END ',1);end=b'W12_V12_END '+end.rstrip(b'\n').rsplit(b' end_crc32=',1)[0]
 end=re.sub(rb' crc32=[0-9a-f]{8}',b' crc32='+f'{zlib.crc32(body):08x}'.encode(),end)
 return body+end+b' end_crc32='+f'{zlib.crc32(end,zlib.crc32(body)):08x}'.encode()+b'\n'
dual=[*flags,'-DR2_LORA_DUAL_PROFILE=1','-DR2_LORA_PASSIVE_SLOW=1','-DR2_LORA_FIXED500_EXPERIMENT=1',
      '-I'+str(APP.parent/'common/provisioning/esp'),'-I'+str(APP.parent/'t096/protocol')]
subprocess.run([os.environ.get('CXX','/opt/homebrew/opt/llvm/bin/clang++' if Path('/opt/homebrew/opt/llvm/bin/clang++').is_file() else 'clang++'),*dual,APP/'tests/lora_console_worker_test.cpp','-o',out/'sr-writer'],check=True)
subprocess.run([out/'sr-writer',out/'sr-wire.txt'],check=True)
sr=(out/'sr-wire.txt').read_bytes()
manifest={**m,'lora_schedules':[8,9,10]}
def read_policy(m,data):
 return Parser('0000000000000abc',m,'0000000000001234').feed(data)[0]['rows']['W12_LORA_POLICY']
assert read_policy(manifest,sr)['schedule']=='10'
for cfg,raw in ((m,sr),(manifest,re_crc(sr.replace(b'SF=8 ',b'SF=10 ')))):
 try:read_policy(cfg,raw)
 except RuntimeError:pass
 else:raise AssertionError('SR radio profile mismatch accepted')
deep_manifest={**m,'relay_path_diagnostic':'RC7_ADMITTED_PATH_SNAPSHOT_V2'}
parent=mesh['parent0'].split('/')
parent[8],parent[14]='3','4'
deep_wire=wire.replace(b'parent_depth=2',b'parent_depth=4').replace(
    ('parent0='+mesh['parent0']).encode(),('parent0='+'/'.join(parent)).encode())
deep_mesh=Parser('0000000000000abc',deep_manifest,'0000000000001234').feed(re_crc(deep_wire))[0]['rows']['W12_R2_STATUS']
assert deep_mesh['parent_depth']=='4' and deep_mesh['parent_events'][0]['from_depth']=='3'
assert deep_mesh['parent_events'][0]['depth']=='4'
for manifest,invalid_wire in ((m,deep_wire),(deep_manifest,deep_wire.replace(b'parent_depth=4',b'parent_depth=5'))):
 try:Parser('0000000000000abc',manifest,'0000000000001234').feed(re_crc(invalid_wire))
 except RuntimeError:pass
 else:raise AssertionError('Route depth outside manifest contract accepted')
for old,new in ((b'wd_no_time_limit_us=720000000',b'wd_no_time_limit_us=300000000'),(b'absence_expected=0',b'absence_expected=2'),(b'authority=BLE_ONLY',b'authority=GRANTED'),(b'parent_view=RING8',b'parent_view=COMPLETE_HISTORY'),(b'parent_returned=8',b'parent_returned=9'),(b'common_mode=0',b'common_mode=4'),(b'lora_bias_ns=0',b'lora_bias_ns=20000001'),(('ble_refusal='+mesh['ble_refusal']).encode(),b'ble_refusal=4096')):
 assert old in wire
 try:Parser('0000000000000abc',m,'0000000000001234').feed(re_crc(wire.replace(old,new)))
 except RuntimeError:pass
 else:raise AssertionError('Invalid source/parent diagnostic accepted: '+str(old))
# Any changed byte in a body row must fail the complete-frame CRC.
changed=wire.replace(b'phase_ns=0',b'phase_ns=1');assert changed!=wire
try:Parser('0000000000000abc',m,'0000000000001234').feed(changed)
except RuntimeError:pass
else:raise AssertionError('Changed diagnostic body accepted')
paths=[APP/'main/native_main.cpp',APP/'main/bounded_log.cpp',APP/'main/bounded_log.hpp',APP/'tests/lora_console_worker_test.cpp',APP/'tools/lora_console.py',APP/'main/lora_diagnostics.cpp',Path(__file__)]
(out/'receipt.json').write_text(json.dumps(dict(status='PASS',hardware_access=False,tz=a.tz,wire_bytes=len(wire),scope='ACTUAL_RC9_NATIVE_BUILDER_WRITER_PARSER_FIXED10_NORMAL9_CRC_ORIGINAL_EXPIRY_ASAN_UBSAN',sources={str(q):hashlib.sha256(q.read_bytes()).hexdigest() for q in paths}),indent=2)+'\n')
print('PASS actual passive LoRa diagnostic writer/parser')
