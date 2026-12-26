#!/usr/bin/env python3
"""Focused finite UTC-job owner/core/actual RX-retune regressions. MIT."""
import argparse, hashlib, json, os, re, subprocess
from pathlib import Path
APP=Path(__file__).resolve().parents[1]
def compile_owner(app, out, flags, sources, name):
 # Copy just the current driver into the output so quoted fixture includes
 # resolve against each tree independently, including its bounded writer.
 driver=out/'trace_driver.c'
 driver.write_bytes((APP/'tests/lora_utc_test.c').read_bytes())
 body=out/(name+'-owner.c')
 body.write_text(re.sub(r'^#include[^\n]*\n','',(app/'src/lora_passive_service.c').read_text(),flags=re.M))
 hwbody=out/(name+'-hw_guard.c')
 hw=(app/'src/lora_hw.c').read_text()
 start=hw.index('static struct r2_lora_hw_rejection rejected;')
 hwbody.write_text(hw[start:hw.index('\n#endif\nstatic int ',start)])
 inputs=[app/path.relative_to(APP) if path.is_relative_to(APP) else path for path in sources[1:]]
 cmd=[*flags,'-I'+str(app/'tests'),'-I'+str(app/'include'),'-I'+str(app/'protocol'),
      '-DR2_LORA_PASSIVE_SLOW=1','-DR2_PASSIVE_SERVICE_BODY="'+str(body)+'"',
      '-DR2_HW_ADMISSION_BODY="'+str(hwbody)+'"',str(driver),*map(str,inputs),'-o',str(out/name)]
 with (out/(name+'-compile.log')).open('x') as log:
  subprocess.run(cmd,stdout=log,stderr=subprocess.STDOUT,check=True,timeout=60)
 return cmd

def main():
 p=argparse.ArgumentParser();p.add_argument('--deps',type=Path,required=True);p.add_argument('--out',type=Path,required=True)
 p.add_argument('--baseline-app',type=Path,help='Compare every slow UTC transcript to a reference firmware/t096 tree')
 a=p.parse_args();a.out=a.out.resolve();a.out.mkdir(parents=True,exist_ok=False)
 crypto=a.deps.resolve()/'modules/crypto/tinycrypt/lib';cc=os.environ.get('CC','/opt/homebrew/opt/llvm/bin/clang')
 src=[APP/'tests/lora_utc_test.c',APP/'src/lora_passive_core.c',APP/'protocol/lora_passive.c',APP/'src/lora_rc8_policy.c',APP/'protocol/lora_rc8.c',APP/'protocol/group_auth.c',APP/'src/precision.c',*[crypto/'source'/(n+'.c')for n in ('hmac','sha256','utils')]]
 flags=[cc,'-std=c11','-O1','-g','-Wall','-Wextra','-Werror','-Wno-unused-parameter','-Wno-unused-function','-Wno-default-const-init-var-unsafe','-fsanitize=address,undefined','-fno-sanitize-recover=all','-I'+str(crypto/'include')]
 cmd=compile_owner(APP,a.out,flags,src,'utc')
 reference=None
 if a.baseline_app:
  baseline=a.baseline_app.resolve()
  compile_owner(baseline,a.out,flags,src,'reference')
  reference={'app':str(baseline),'owner_sha256':hashlib.sha256((baseline/'src/lora_passive_service.c').read_bytes()).hexdigest()}
 results=[]
 for mode in [*range(1,45),*range(46,51)]:
  r=subprocess.run([str(a.out/'utc'),str(mode)],capture_output=True,timeout=20)
  (a.out/f'case{mode}.log').write_bytes(r.stdout+r.stderr)
  r.check_returncode()
  if reference:
   old=subprocess.run([str(a.out/'reference'),str(mode)],capture_output=True,timeout=20)
   (a.out/f'reference{mode}.log').write_bytes(old.stdout+old.stderr)
   old.check_returncode()
   if r.stdout!=old.stdout:
    raise AssertionError(f'UTC case {mode} changed frame bytes, schedule or diagnostics')
  results.append([json.loads(line) for line in r.stdout.splitlines()])
  print(f'PASS UTC case {mode}',flush=True)
 # Public parser boundary, including builds without LoRa.
 for enabled in (False,True):
  binary=a.out/('parser-on'if enabled else'parser-off')
  flags=cmd[:cmd.index('-DR2_LORA_PASSIVE_SLOW=1')]
  r=subprocess.run([*flags,*(['-DR2_LORA=1']if enabled else[]),str(APP/'src/core.c'),str(APP/'tests/lora_core_test.c'),'-o',str(binary)],capture_output=True,text=True,timeout=30)
  (a.out/(binary.name+'-compile.log')).write_text(r.stdout+r.stderr);r.check_returncode()
  r=subprocess.run([str(binary)],capture_output=True,text=True,timeout=10);(a.out/(binary.name+'.log')).write_text(r.stdout+r.stderr);r.check_returncode()
 fast=[x.replace('-DR2_LORA_PASSIVE_SLOW=1','-DR2_LORA_PASSIVE_FAST=1') for x in cmd];fast[-1]=str(a.out/'fast')
 r=subprocess.run(fast,capture_output=True,text=True,timeout=60);(a.out/'fast-compile.log').write_text(r.stdout+r.stderr);r.check_returncode()
 r=subprocess.run([str(a.out/'fast'),'45'],capture_output=True,text=True,timeout=10);(a.out/'fast.log').write_text(r.stdout+r.stderr);r.check_returncode()
 rcbody=a.out/'rc8.c';rcbody.write_text(re.sub(r'^#include[^\n]*\n','',(APP/'src/lora_service.c').read_text(),flags=re.M))
 wrapper=a.out/'unsupported.c';wrapper.write_text('#define main legacy_unused_main\n#include "'+str(APP/'tests/lora_service_test.c')+'"\n#undef main\nint main(void){init(false);assert(r2_lora_utc_request(1,0,true)==-ENOTSUP);char out[1024];assert(r2_lora_utc_json(out,sizeof out,0)>0&&strstr(out,"\\\"supported\\\":false")&&strstr(out,"0000000000000016"));puts(out);return 0;}\n')
 flags=cmd[:cmd.index('-DR2_LORA_PASSIVE_SLOW=1')]
 common=[APP/'src/lora_rc8_policy.c',APP/'protocol/lora_rc8.c',APP/'protocol/group_auth.c',*[crypto/'source'/(n+'.c')for n in ('hmac','sha256','utils')]]
 r=subprocess.run([*flags,'-DR2_LORA_SERVICE_BODY="'+str(rcbody)+'"',str(wrapper),*map(str,common),'-o',str(a.out/'rc8')],capture_output=True,text=True,timeout=60);(a.out/'rc8-compile.log').write_text(r.stdout+r.stderr);r.check_returncode()
 r=subprocess.run([str(a.out/'rc8')],capture_output=True,text=True,timeout=10);(a.out/'rc8.log').write_text(r.stdout+r.stderr);r.check_returncode()
 files=[*src,APP/'src/lora_passive_service.c',APP/'protocol/lora_passive_schedule.h',APP/'include/lora_service.h',APP/'include/lora_watchdog.h',APP/'src/lora_hw.c',APP/'include/lora_passive_core.h',APP/'src/core.c',APP/'tests/lora_core_test.c',APP/'src/lora_service.c',APP/'tests/lora_service_test.c',APP/'tests/lora_ram_fixture.h',Path(__file__)]
 (a.out/'receipt.json').write_text(json.dumps(dict(status='PASS_SYNTHETIC_UTC_JOB_OWNER',hardware=False,cases=len(results),reference=reference,parser_variants=2,unsupported_variants=['fast','RC8'],results=results,sources={str(f.relative_to(APP)):hashlib.sha256(f.read_bytes()).hexdigest()for f in files if f.is_relative_to(APP)}),indent=2)+'\n')
if __name__=='__main__':main()
