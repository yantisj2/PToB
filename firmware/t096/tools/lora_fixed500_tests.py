#!/usr/bin/env python3
"""Fixed500 actual owner/core/driver with synthetic boundaries; no hardware.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT.
"""
from fixed500 import event_delay_ns
import argparse,hashlib,json,os,re,subprocess
from pathlib import Path
APP=Path(__file__).resolve().parents[1]
def main():
 p=argparse.ArgumentParser();p.add_argument('--deps',type=Path,required=True);p.add_argument('--out',type=Path,required=True);a=p.parse_args();a.out.mkdir(parents=True,exist_ok=False)
 def source_manifest():return {str(f.relative_to(APP)):hashlib.sha256(f.read_bytes()).hexdigest()for f in APP.rglob('*')if f.is_file()and f.suffix in('.c','.h','.inc','.py')and '__pycache__'not in f.parts}
 before=source_manifest()
 owner=a.out.resolve()/'owner.c';owner.write_text(re.sub(r'^#include[^\n]*\n','',(APP/'src/lora_passive_service.c').read_text(),flags=re.M))
 hw=(APP/'src/lora_hw.c').read_text();start=hw.index('static struct r2_lora_hw_rejection rejected;');admission=a.out.resolve()/'admission.c';admission.write_text(hw[start:hw.index('\n#endif\nstatic int ',start)])
 tiny=a.deps.resolve()/'modules/crypto/tinycrypt/lib';cc=os.environ.get('CC','/opt/homebrew/opt/llvm/bin/clang')
 flags=[cc,'-std=c11','-O1','-g','-Wall','-Wextra','-Werror','-Wno-unused-function','-Wno-unused-parameter','-Wno-default-const-init-var-unsafe','-fsanitize=address,undefined','-fno-sanitize-recover=all','-DR2_LORA_PASSIVE_SLOW=1','-DR2_LORA_FIXED500_EXPERIMENT=1','-I'+str(APP/'include'),'-I'+str(APP/'protocol'),'-I'+str(APP/'tests'),'-I'+str(tiny/'include')]
 shadow=a.out.resolve()/'ht1-filter'
 subprocess.run([*flags,'-DCONFIG_BOARD_HT1=1',str(APP/'tests/lora_ht1_filter_test.c'),'-o',str(shadow)],check=True)
 subprocess.run([str(shadow)],check=True)
 sources=[APP/'tests/lora_fixed500_test.c',APP/'src/lora_passive_core.c',APP/'src/lora_receiver_watch.c',APP/'protocol/lora_passive.c',APP/'src/lora_rc8_policy.c',APP/'protocol/lora_rc8.c',APP/'protocol/group_auth.c',*[tiny/'source'/(n+'.c')for n in('hmac','sha256','utils')]]
 binary=a.out.resolve()/'owner';subprocess.run([*flags,'-DR2_PASSIVE_SERVICE_BODY="'+str(owner)+'"','-DR2_HW_ADMISSION_BODY="'+str(admission)+'"',*map(str,sources),'-o',str(binary)],check=True)
 for override in ('normal','rx','tx'):
  boot_binary=a.out.resolve()/('boot-'+override)
  boot_flags=flags+(['-DR2_LORA_BOOT_RX=1'] if override=='rx' else ['-DR2_LORA_BOOT_TX=1'] if override=='tx' else [])
  subprocess.run([*boot_flags,'-DR2_PASSIVE_SERVICE_BODY="'+str(owner)+'"','-DR2_HW_ADMISSION_BODY="'+str(admission)+'"',str(APP/'tests/lora_boot_rx_test.c'),*map(str,sources[1:]),'-o',str(boot_binary)],check=True)
  for designated in (0,1):subprocess.run([str(boot_binary),str(designated)],check=True)
 logs=[]
 for mode in (1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50):
  r=subprocess.run([str(binary),str(mode)],capture_output=True,text=True);logs.append(r.stdout+r.stderr);(a.out/'owner.log').write_text(''.join(logs));r.check_returncode();print(r.stdout.strip())
 for correction in (event_delay_ns('t096'),event_delay_ns('ht1'),123456789,-123456789):
  calibrated=a.out.resolve()/('owner-calibrated-'+str(correction))
  subprocess.run([*flags,'-DR2_LORA_FIXED500_EVENT_DELAY_NS='+str(correction),'-DR2_PASSIVE_SERVICE_BODY="'+str(owner)+'"','-DR2_HW_ADMISSION_BODY="'+str(admission)+'"',*map(str,sources),'-o',str(calibrated)],check=True)
  subprocess.run([str(calibrated),'4'],check=True)
  subprocess.run([str(calibrated),'8'],check=True)
 refined=a.out.resolve()/'fixed500-rx-holdover'
 subprocess.run([*flags,'-DR2_T096_TIMING_TRIAL=1','-DR2_LORA_DUAL_PROFILE=1','-DR2_LORA_MR_DELAY_NS=51363754','-DR2_LORA_SR_DELAY_NS=12815634','-DR2_LORA_FIXED500_RX_REFINEMENT=1','-DR2_PASSIVE_SERVICE_BODY="'+str(owner)+'"','-DR2_HW_ADMISSION_BODY="'+str(admission)+'"',*map(str,sources),'-o',str(refined)],check=True)
 for mode in range(51,70):subprocess.run([str(refined),str(mode)],check=True)
 body=a.out.resolve()/'hw.c';body.write_text(re.sub(r'^#include[^\n]*\n','',hw,flags=re.M))
 # Exercise the same owner and SPI boundary with common-image LR replacement.
 lr_flags=[*flags,'-DR2_LORA_DUAL_PROFILE=1','-DR2_LORA_LR62=1','-DR2_LORA_FIXED500_RX_REFINEMENT=1',
           '-DR2_LORA_MR_DELAY_NS=51363754','-DR2_LORA_SR_DELAY_NS=12815634']
 lr=a.out.resolve()/'lr62'
 subprocess.run([*lr_flags,'-DR2_T096_TIMING_TRIAL=1','-DR2_PASSIVE_SERVICE_BODY="'+str(owner)+'"',
                 '-DR2_HW_ADMISSION_BODY="'+str(admission)+'"',str(APP/'tests/lora_lr62_test.c'),str(APP/'src/lora_hf_watch.c'),str(APP/'src/core.c'),
                 *map(str,sources[1:]),'-o',str(lr)],check=True)
 for mode in ('','tx','shadow','auto','hf-race','hf-revoke','hf-wrap','hf-long','hf-hold',
              'hf-stall','hf-drift','hf-repeat','hf-persistent','hf-frozen'):
  subprocess.run([str(lr)]+([mode] if mode else []),check=True)
 for board,defs in [('t096',[]),('ht1',['-DR2_HT1=1'])]:
  radio=a.out.resolve()/('lr62-'+board)
  subprocess.run([*lr_flags,*defs,'-DR2_LORA_OWNER_BODY="'+str(body)+'"',str(APP/'tests/lora_lr62_driver.c'),
                  '-o',str(radio)],check=True)
  subprocess.run([str(radio)],check=True)
 fixture=a.out.resolve()/'driver.c';fixture.write_text('#define main original_main\n#include "'+str(APP/'tests/lora_hw_test.c')+'"\n#undef main\nint main(int argc,char **argv){if(argc>1)return original_main(argc,argv);assert(!r2_lora_hw_start(4,false));for(unsigned p=1;p<=2;p++){assert(!r2_lora_hw_passive_configure(p,50));uint64_t hz=922400000;uint32_t expected=(uint32_t)((hz*((uint64_t)1<<25)+16000000)/32000000);uint32_t actual=((uint32_t)configured_frequency[0]<<24)|((uint32_t)configured_frequency[1]<<16)|((uint32_t)configured_frequency[2]<<8)|configured_frequency[3];assert(actual==expected&&configured_modulation[0]==11&&configured_modulation[1]==6&&configured_modulation[2]==4&&!configured_modulation[3]);assert(r2_lora_hw_budget_us(24)==273168&&r2_lora_hw_budget_us(32)==305936&&r2_lora_hw_budget_us(112)==797456&&!r2_lora_hw_budget_us(28));regs[0x0889]=0xa5;assert(!r2_lora_hw_prepare(payload,24,5));assert(regs[0x0889]==0xa1);}return 0;}\n')
 driver=a.out.resolve()/'driver';subprocess.run([*flags,'-DR2_LORA_OWNER_BODY="'+str(body)+'"',str(fixture),'-o',str(driver)],check=True);subprocess.run([str(driver)],check=True)
 # Compile the same fake peripheral boundary with the production profile selector.
 dual=a.out.resolve()/'driver-dual'
 mr=a.out.resolve()/'mr.c'
 mr.write_text('#define LP_PROFILE_IMPLEMENTATION\n#include <stdint.h>\nuint32_t lp_radio_setting=1;\n'+fixture.read_text()
               .replace('configured_modulation[0]==11','configured_modulation[0]==10')
               .replace('273168','141584').replace('305936','174352').replace('797456','436496'))
 subprocess.run([*flags,'-DR2_LORA_DUAL_PROFILE=1','-DR2_LORA_OWNER_BODY="'+str(body)+'"',str(mr),'-o',str(dual)],check=True)
 subprocess.run([str(dual)],check=True)
 sr=a.out.resolve()/'sr.c'
 sr.write_text(mr.read_text().replace('lp_radio_setting=1;', 'lp_radio_setting=0x40000001;')
               .replace('configured_modulation[0]==10','configured_modulation[0]==8')
               .replace('141584','51088').replace('174352','59280').replace('436496','141200'))
 subprocess.run([*flags,'-DR2_LORA_DUAL_PROFILE=1','-DR2_LORA_OWNER_BODY="'+str(body)+'"',str(sr),'-o',str(dual)],check=True)
 subprocess.run([str(dual)],check=True)
 for bypass in (False,True):
  gain=a.out.resolve()/'sr-gain.c'
  functions=('#undef main\nbool r2_lora_sr_power_save_gain(void){return '+str(not bypass).lower()+';}'
             '\nbool r2_lora_sr_rx_bypass(void){return '+str(bypass).lower()+';}')
  gain.write_text(sr.read_text().replace('#undef main',functions)
                  .replace('assert(!r2_lora_hw_start(4,false));','assert(!r2_lora_hw_start(4,false));assert(!r2_lora_hw_rx_rearm());assert(!r2_lora_hw_idle());assert(!pins[12]&&!pins[41]);'))
  trial=a.out.resolve()/'driver-sr-gain'
  subprocess.run([*flags,'-DR2_T096_TIMING_TRIAL=1','-DR2_LORA_DUAL_PROFILE=1','-DR2_LORA_OWNER_BODY="'+str(body)+'"',str(gain),'-o',str(trial)],check=True)
  subprocess.run([str(trial)],check=True)
 for mode in range(389,394):subprocess.run([str(dual),str(mode)],check=True)
 for mode in (379,380,381,382,383,384,385,386,387,388):subprocess.run([str(driver),str(mode)],check=True)
 meta_sources=[APP/'tests/lora_meta_processing_test.c',*sources[1:]]
 for fixed in (True,False):
  meta_flags=flags if fixed else [f for f in flags if f!='-DR2_LORA_FIXED500_EXPERIMENT=1']
  meta_binary=a.out.resolve()/('meta-fixed500'if fixed else'meta-normal-slow')
  subprocess.run([*meta_flags,*map(str,meta_sources),'-o',str(meta_binary)],check=True);subprocess.run([str(meta_binary)],check=True)
 ui=a.out.resolve()/'tx-indicator'
 subprocess.run([*flags,'-DR2_LORA=1',str(APP/'tests/lora_tx_indicator_test.c'),str(APP/'src/precision.c'),'-o',str(ui)],check=True)
 subprocess.run([str(ui),str(a.out.resolve())],check=True)
 files=[APP/'tests/lora_hf_watch.inc',APP/'include/lora_hf_watch.h',APP/'src/lora_hf_watch.c',APP/'include/lora_power.h',APP/'tests/lora_power.inc',APP/'tests/lora_fixed_fixture.h',APP/'tests/lora_lr62_driver.c',APP/'tests/lora_lr62_test.c',APP/'tests/lora_profiles.inc',APP/'tests/lora_boot_rx_test.c',*sources,APP/'include/lora_receiver_watch.h',APP/'include/lora_passive_core.h',APP/'include/lora_service.h',APP/'tests/lora_meta_processing_test.c',APP/'tests/lora_hw_test.c',APP/'tests/lora_tx_indicator_test.c',APP/'src/ui_render.c',APP/'legacy_ui/draw.inc',APP/'src/lora_passive_service.c',APP/'src/lora_hw.c',APP/'include/lora_hw.h',APP/'protocol/lora_passive_schedule.h',APP/'tests/lora_ram_fixture.h',Path(__file__)]
 assert before==source_manifest(),'T096 source changed during test; receipt refused'
 (a.out/'receipt.json').write_text(json.dumps(dict(status='PASS_FIXED500_SYNTHETIC_OWNER_CORE_DRIVER',hardware=False,lr62_owner=True,lr62_driver_boards=["t096","ht1"],profile_cases=13,boot_role_cases=6,cases=49,precommit_cases=6,phy_cache_cases=1,late_done_cases=3,sr_busy_cases=5,tx_indicator_cases=18,schedule=8,frequency_hz=922400000,sf=11,cr='4/8',META_processing_us=1787456,normal_slow_META_processing_us=1000000,source_hashes={str(f):hashlib.sha256(f.read_bytes()).hexdigest()for f in files}),indent=2)+'\n')
 print('PASS actualdriver fixed922.4MHz/SF11/CR8/exactguardedbudgets/TxModbit2')
if __name__=='__main__':main()
