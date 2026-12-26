#!/usr/bin/env python3
"""W12 real RC8 codec/HMAC, fallback policy and owner boundary checks; no USB."""
import os,sys
import argparse,hashlib,json,subprocess
from pathlib import Path
APP=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser();p.add_argument('--idf',type=Path,required=True);p.add_argument('--out',type=Path,required=True);a=p.parse_args();out=a.out.resolve();out.mkdir(parents=True,exist_ok=False)
c=a.idf.resolve()/'components/bt/host/nimble/nimble/ext/tinycrypt'
flags=['-O1','-g','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-sanitize-recover=all','-I'+str(APP/'main'),'-I'+str(APP/'main/rc8'),'-I'+str(c/'include'),'-I'+str(APP.parent/'t096/include'),'-I'+str(APP.parent/'t096/protocol'),'-DR2_LORA_PASSIVE_SLOW=1','-DR2_LORA_FIXED500_EXPERIMENT=1','-DR2_LORA_FIXED500_EVENT_DELAY_NS=99328000']
cc=os.environ.get('CC','/opt/homebrew/opt/llvm/bin/clang' if Path('/opt/homebrew/opt/llvm/bin/clang').is_file() else 'clang');cxx=os.environ.get('CXX',cc+'++');objects=[]
sources=[APP.parent/'t096/protocol/lora_passive.c',APP.parent/'w12/main/esp_lora/lora_passive_core.c',APP/'tests/lora_packets.c',APP/'main/r2/r2-g1/group_auth.c',APP/'main/g1_hmac.c',c/'src/sha256.c',c/'src/utils.c']
def compile_source(src,options,obj):
 extra=['-Wno-default-const-init-var-unsafe'] if src.name=='g1_hmac.c' else []
 subprocess.run([cc,'-std=c11',*options,*extra,'-c',src,'-o',obj],check=True)
for i,src in enumerate(sources):
 obj=out/f'{i}.o';compile_source(src,flags,obj);objects.append(obj)
subprocess.run([cc,'-std=c11',*flags,APP/'tests/lora_core_test.c',APP/'main/lora_core.c',*objects,'-o',out/'core'],check=True)
subprocess.run([out/'core'],check=True)
subprocess.run([cc,'-std=c11',*flags,APP/'tests/lora_dynamic_test.c',APP/'main/lora_core.c',*objects,'-o',out/'dynamic'],check=True);subprocess.run([out/'dynamic'],check=True)
subprocess.run([cxx,'-std=c++20',*flags,APP/'tests/lora_policy_test.cpp','-o',out/'policy'],check=True);subprocess.run([out/'policy'],check=True)
subprocess.run([cxx,'-std=c++20',*flags,APP/'tests/lora_clock_selection_test.cpp','-o',out/'clock-selection'],check=True);subprocess.run([out/'clock-selection'],check=True)
subprocess.run([cxx,'-std=c++20',*flags,'-Wno-misleading-indentation','-I'+str(APP/'tests/lora_fakes'),APP/'tests/lora_owner_test.cpp','-o',out/'owner'],check=True)
for case in ['normal','dma','cancel','tx','capture','clock','repeat-off','late-off','persistent-mode','reset-write-race','reset-pad-stuck-high','fast-revoke-return','snapshot-revoke','old-isr-cookie','heartbeat-wrap','off-before-start-commit',*['handoff-'+str(n) for n in range(6)]]:subprocess.run([out/'owner',case],check=True)
subprocess.run([cc,'-std=c11',*flags,'-c',APP/'main/lora_core.c','-o',out/'core-wrapper.o'],check=True)
subprocess.run([cxx,'-std=c++20',*flags,'-DPTOB_W12_TEST_REAL_PASSIVE=1','-Wno-misleading-indentation','-I'+str(APP/'tests/lora_fakes'),APP/'tests/lora_owner_test.cpp',*objects,out/'core-wrapper.o','-o',out/'owner-real'],check=True)
for case in ('wire8','wire8-revoke'):subprocess.run([out/'owner-real',case],check=True)
dual=[*flags,'-DR2_LORA_DUAL_PROFILE=1','-I'+str(APP.parent/'common/provisioning/esp')]
# The base image uses the same fits with GNSS disabled. A foreign board
# or a non-observer delay override must fail before any radio code runs.
base = [*dual, '-DPTOB_ESP_P1=1', '-DPTOB_W12_LORA_RX=1',
        '-DW12_COPY_BOARD_PROFILE=2', '-DW12_GNSS_VERIFIED_INPUTS=0',
        '-DPTOB_W12_MR_DELAY_NS=50424581', '-DPTOB_W12_HF_DELAY_NS=1704274',
        '-DPTOB_W12_SR_DELAY_NS=12580494']
verify = '''#include "sx1262_profile.h"
_Static_assert(SX1262_MR_DELAY_NS == 50424581, "MR");
_Static_assert(SX1262_HF_DELAY_NS == 1704274, "HF");
_Static_assert(SX1262_SR_DELAY_NS == 12580494, "SR");
'''
def check_profile(options, source):
 return subprocess.run([cc, '-std=c11', *options, '-x', 'c', '-fsyntax-only', '-'],
                       input=source, text=True, capture_output=True)
test = check_profile(base, verify)
assert test.returncode == 0, test.stderr
for change, error in [(['-DPTOB_SR_BLE_FIT_NS=12580356'], 'Unexpected W12 SR delay'),
                      (['-DPTOB_HV4=1'], 'P1 LR2021 receiver'),
                      (['-UPTOB_W12_MR_DELAY_NS', '-DPTOB_W12_MR_DELAY_NS=1'], 'replace the W12 MR'),
                      (['-UPTOB_W12_HF_DELAY_NS', '-DPTOB_W12_HF_DELAY_NS=1'], 'replace the W12 HF')]:
 test = check_profile([*base, *change], '#include "sx1262_profile.h"\n')
 assert test.returncode and error in test.stderr, test.stderr
lr = [*base, '-DR2_LORA_LR62=1', '-UR2_LORA_FIXED500_EVENT_DELAY_NS',
      '-DR2_LORA_FIXED500_EVENT_DELAY_NS=100678680', '-DPTOB_W12_LR_TRIM_HZ=20000']
test = check_profile(lr, verify + '_Static_assert(SX1262_LR_DELAY_NS == 100678680, "LR");')
assert test.returncode == 0, test.stderr
for change in (['-DPTOB_HV4=1'], ['-UR2_LORA_LR62'],
               ['-UPTOB_W12_LR_TRIM_HZ', '-DPTOB_W12_LR_TRIM_HZ=0'],
               ['-UR2_LORA_FIXED500_EVENT_DELAY_NS', '-DR2_LORA_FIXED500_EVENT_DELAY_NS=102500000']):
 assert check_profile([*lr, *change], verify).returncode
# HF uses the remaining word space below the SR selector bit.
observer = [*base, '-UW12_GNSS_VERIFIED_INPUTS', '-DW12_GNSS_VERIFIED_INPUTS=1',
            '-UW12_COPY_BOARD_PROFILE', '-DW12_COPY_BOARD_PROFILE=12',
            '-DPTOB_MR_OBSERVER=1', '-DPTOB_W12_SHADOW_SCAN=1', '-UPTOB_W12_HF_DELAY_NS']
for ns in (0, 1, 73741821, 73741822):
 test = check_profile([*observer, f'-DPTOB_W12_HF_DELAY_NS={ns}'], '#include "sx1262_profile.h"\n')
 assert (test.returncode == 0) == (0 < ns < 73741822), test.stderr
dual_objects=[]
for i,src in enumerate([*sources,APP/'main/lora_core.c',APP.parent/'w12/main/esp_lora/lora_receiver_watch.c']):
 obj=out/f'dual-{i}.o'
 compile_source(src,dual,obj)
 dual_objects.append(obj)
for name,extra in [('owner-dual',[]),('owner-observer',['-DPTOB_MR_OBSERVER=1']),
                  ('owner-shadow-scan',['-DPTOB_MR_OBSERVER=1','-DPTOB_W12_SHADOW_SCAN=1'])]:
 subprocess.run([cxx,'-std=c++20',*dual,*extra,'-DPTOB_W12_TEST_REAL_PASSIVE=1','-Wno-misleading-indentation','-I'+str(APP/'tests/lora_fakes'),APP/'tests/lora_owner_test.cpp',*dual_objects,'-o',out/name],check=True)
 for case in ('wire8','wire9','wire10','off9'):subprocess.run([out/name,case],check=True)
subprocess.run([cxx,'-std=c++20',*flags,APP/'tests/dual_clock_test.cpp','-o',out/'dual-clock'],check=True);subprocess.run([out/'dual-clock'],check=True)
subprocess.run([cxx, '-std=c++20', *flags, '-DPTOB_W12_MR_DELAY_NS=50000000',
                APP/'tests/mr_recent_rate_test.cpp', '-o', out/'mr-recent-rate'], check=True)
subprocess.run([out/'mr-recent-rate'], check=True)
subprocess.run([cxx, '-std=c++20', *flags, '-DPTOB_W12_HF_DELAY_NS=1700000',
                APP/'tests/mr_recent_rate_test.cpp', '-o', out/'hf-direct-rate'], check=True)
subprocess.run([out/'hf-direct-rate'], check=True)
subprocess.run([sys.executable, '-B', APP/'tools/test_mr_shadow.py'], check=True)
native=(APP/'main/native_main.cpp').read_text();ui=native[native.index('[[gnu::noinline]] void ui()'):native.index('void stop_all()')];watch=native[native.index('[[gnu::noinline]] void clock_fault_progress()'):native.index('[[gnu::noinline]] bool r2_authority_update_needed()')]
assert 'dual_timing_update(' not in ui and 'dual_timing_update(' in watch and 'dual_timing_segment(' in ui
paths=[*sources,APP.parent/'w12/main/esp_lora/lora_receiver_watch.c',APP.parent/'common/provisioning/esp/sx1262_profile.h',APP/'main/dual_clock.hpp',APP/'main/dual_timing.cpp',APP/'tests/dual_clock_test.cpp',APP/'main/w12_fine_clock.hpp',APP/'main/lora_owner_gate.hpp',APP/'tests/lora_fakes/freertos/FreeRTOS.h',APP/'main/lora_clock_selection.hpp',APP/'tests/lora_clock_selection_test.cpp',APP/'main/w12_lora_radio.cpp',APP/'main/lora_policy.hpp',APP/'main/lora_core.c',APP/'tests/lora_owner_test.cpp',APP/'tests/lora_core_test.c',APP/'tests/lora_dynamic_test.c',APP/'tests/lora_policy_test.cpp',Path(__file__)]
paths += [APP/'main/esp_lora/lr_recent_rate.h', APP/'main/w12_lora_board.hpp', APP/'tests/lora_policy_test.cpp',
          APP/'main/esp_lora/mr_recent_rate.h', APP/'main/esp_lora/sr_recent_rate.h', APP/'tests/mr_recent_rate_test.cpp',
          APP/'tools/mr_shadow.py', APP/'tools/test_mr_shadow.py']
(out/'receipt.json').write_text(json.dumps({'status':'PASS','hardware_access':False,'scope':'REAL_PASSIVE_SCHEDULE8_9_10_HMAC_HEADER_VALID_CONTINUOUS_RX_ORIGINAL_EXPIRY_OWNER_DMA_CANCEL_TX_BAN_ASAN_UBSAN','sources':{str(p):hashlib.sha256(p.read_bytes()).hexdigest() for p in paths}},indent=2)+'\n')
