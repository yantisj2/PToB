#!/usr/bin/env python3
"""P30/D120/M300 production core,48h budget and delivered-clock projection checks.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
No hardware or private credentials.
"""
import argparse,hashlib,json,os,subprocess
from pathlib import Path

def trunc(n,d):return n//d if n>=0 else -((-n)//d)
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('--deps',type=Path,required=True);p.add_argument('--out',type=Path,required=True);a=p.parse_args()
 app=Path(__file__).resolve().parents[1];out=a.out.resolve();out.mkdir(parents=True,exist_ok=False)
 tiny=a.deps.resolve()/'modules/crypto/tinycrypt/lib';cc=os.environ.get('CC','/opt/homebrew/opt/llvm/bin/clang')
 sources=[app/'tests/lora_enhanced_test.c',app/'src/lora_passive_core.c',app/'protocol/lora_passive.c',app/'protocol/group_auth.c',*[tiny/'source'/(n+'.c')for n in ('hmac','sha256','utils')]]
 cmd=[cc,'-std=c11','-O1','-Wall','-Wextra','-Werror','-Wno-default-const-init-var-unsafe','-DR2_LORA_PASSIVE_SLOW=1','-fsanitize=address,undefined','-fno-sanitize-recover=all','-I'+str(app/'include'),'-I'+str(app/'protocol'),'-I'+str(tiny/'include'),*map(str,sources),'-o',str(out/'core')]
 subprocess.run(cmd,check=True)
 logs=[];checks=0;models={}
 for mode in (1,2):
  r=subprocess.run([str(out/'core'),str(mode)],capture_output=True,text=True);logs.append(r.stdout+r.stderr);(out/'test.log').write_text(''.join(logs));r.check_returncode()
  for line in r.stdout.splitlines():
   if line.startswith('MODEL '):
    index,tick,ns,rate,phase,offset=map(int,line.split()[1:]);models[index]=(tick,ns,rate,phase,offset);continue
   if not line.startswith('PAIR '):continue
   index,tick,ns,chosen,history=map(int,line.split()[1:])
   assert history==min(16,index+1)
   if index>=6:
    mt,mn,mr,mp,offset=models[index]
    assert mr==chosen
    target=ns+offset+(mt-tick)*125//2+trunc((mt-tick)*chosen,16000000)
    assert mn+mp==target
    checks+=1
 print('PASS actual48h scheduler budgets, adaptive clock and independent Python projection checks',checks,'fits')
 subprocess.run([__import__('sys').executable,str(app/'tests/lora_holdover_analyze_test.py')],check=True)
 (out/'receipt.json').write_text(json.dumps(dict(status='PASS',hardware=False,oracle_checks=checks,commands=cmd,sources={str(f):hashlib.sha256(f.read_bytes()).hexdigest()for f in [*sources,app/'include/holdover.h',app/'include/lora_clock_filter.h',app/'include/lora_passive_core.h',app/'protocol/lora_passive_schedule.h',app/'tools/lora_holdover_analyze.py',app/'tests/lora_holdover_analyze_test.py',Path(__file__)]}),indent=2)+'\n')
if __name__=='__main__':main()
