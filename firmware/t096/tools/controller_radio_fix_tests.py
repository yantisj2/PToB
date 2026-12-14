#!/usr/bin/env python3
"""Actual selected runtime bodies with explicit HAL/IRQ/mayfly boundaries.
Copyright(c)2026 Jonathan Yantis. MIT harness; generated source is Apache-2.0.
"""
import argparse,hashlib,json,os,re,shutil,subprocess,sys
from pathlib import Path
from ticker_backport import generate as backport
import controller_diag_hooks as diag
APP=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser();p.add_argument('--deps',type=Path,required=True);p.add_argument('--out',type=Path,required=True);a=p.parse_args()
Z=a.deps.resolve()/'zephyr';O=a.out.resolve();O.mkdir(parents=True,exist_ok=False);passed=[]
def sha(p):return hashlib.sha256(p.read_bytes()).hexdigest()
def fn(s,name):
 m=re.search(r'^(?:static |inline |int |void |bool |uint32_t |struct )[^\n]*\b'+name+r'\([^;]*?\)\n\{',s,re.M);assert m,name
 return s[m.start():s.index('\n}',m.end())+2]
base='subsys/bluetooth/controller/ll_sw/nordic/'
paths={name:Z/base/name for name in
       ['lll/lll.c','lll/lll_conn.c','hal/nrf5/radio/radio.c','hal/nrf5/radio/radio_nrf5_ppi.h']}
shared=Z/'subsys/bluetooth/controller/ll_sw/shared/lll/lll_prepare_pipeline.c'
common_path=Z/'subsys/bluetooth/controller/ll_sw/shared/lll/lll_common.c'
upstream=[*paths.values(),shared,common_path]
before={str(file.relative_to(Z)):sha(file) for file in upstream}
backport(Z,O/'backport',True);diag.generate(O/'backport/ll_sw/ull.c',O/'diag')
lll=shared.read_text();nordic=paths['lll/lll.c'].read_text();common=common_path.read_text()
ull=(O/'diag/ull.c').read_text();ppi=paths['hal/nrf5/radio/radio_nrf5_ppi.h'].read_text()
cc=os.environ.get('CC')or('/opt/homebrew/opt/llvm/bin/clang'if Path('/opt/homebrew/opt/llvm/bin/clang').exists()else shutil.which('clang'))
flags=[cc,'-std=c11','-O1','-g','-Wall','-Wextra','-Werror','-Wno-unused-function','-Wno-unused-variable','-Wno-unused-parameter','-fsanitize=address,undefined','-fno-sanitize-recover=all','-I'+str(O),'-I'+str(Z/'subsys/bluetooth/controller/util'),'-I'+str(Z/base/'hal/nrf5/radio')]
def run(name,test):
 cmd=[*flags,str(APP/'tests'/test),'-o',str(O/name)]
 with(O/(name+'.log')).open('x')as log:
  subprocess.run(cmd,stdout=log,stderr=subprocess.STDOUT,check=True,timeout=30)
  subprocess.run([str(O/name)],stdout=log,stderr=subprocess.STDOUT,check=True,timeout=15)
 passed.append(name)
conn=paths['lll/lll_conn.c'].read_text()
radio=paths['hal/nrf5/radio/radio.c'].read_text()
helpers=['hal_radio_nrf_ppi_channels_enable','hal_radio_nrf_ppi_channels_disable','hal_radio_enable_on_tick_ppi_config_and_enable','hal_trigger_crypt_ppi_disable','hal_radio_sw_switch_disable','hal_radio_sw_switch_cleanup']
(O/'actual_hal.inc').write_text('/* Selected Apache-2.0 source bodies. */\n'+'\n'.join(fn(ppi,n)for n in helpers)+'\n'+fn(radio,'radio_tmr_status_reset')+'\n'+fn(radio,'radio_disable')+'\n')
run('hal-upstream','controller_radio_hal_test.c')
selected=[(lll,'is_done_sync'),(lll,'prepare_dequeue_iter_ready_get'),(ull,'ull_prepare_enqueue'),(ull,'ull_prepare_dequeue_get'),(ull,'ull_prepare_dequeue_iter'),(lll,'lll_prepare_resolve'),(common,'lll_resume'),(ull,'ull_prepare_dequeue'),(lll,'lll_done'),(lll,'preempt'),(lll,'resume_enqueue'),(conn,'lll_conn_central_is_abort_cb'),(conn,'lll_conn_peripheral_is_abort_cb'),(conn,'lll_conn_abort_cb'),(nordic,'lll_isr_cleanup'),(conn,'isr_done')]
(O/'actual_lifecycle.inc').write_text('/* Selected Apache-2.0 source bodies; no whole-controller simulation. */\n'+'\n'.join(line for line in conn.splitlines() if re.match(r'#define (CENTRAL|PERIPHERAL)_TRX_BUSY_ITERATION_MAX',line))+'\n'+'\n'.join(fn(s,n)for s,n in selected)+'\n')
run('lifecycle-upstream','controller_radio_lifecycle_test.c')
assert before=={str(file.relative_to(Z)):sha(file) for file in upstream}
(O/'receipt.json').write_text(json.dumps({
    'hardware':False,'passed':passed,'dependency_inputs_unchanged':before,
    'sources':{str(p.relative_to(APP)):sha(p) for p in [
        APP/'tests/controller_radio_hal_test.c',
        APP/'tests/controller_radio_lifecycle_test.c',Path(__file__).resolve()]},
    'limits':'Extracted upstream functions with modeled HAL, IRQ and scheduler boundaries.'
},indent=2)+'\n')
print('PASS upstream Nordic radio disable fence and controller abort lifecycle')
