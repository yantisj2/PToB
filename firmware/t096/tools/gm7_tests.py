#!/usr/bin/env python3
"""Production GM7 bodies + immutable independent vectors, ASan/UBSan; offline.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import argparse,hashlib,json,os,shutil,subprocess,sys
from pathlib import Path
p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--deps',required=True,type=Path)
p.add_argument('--out',required=True,type=Path)
a=p.parse_args();app=Path(__file__).resolve().parents[1];repo=app.parents[1]
out=a.out.resolve();out.mkdir(parents=True,exist_ok=False)
vectors=repo/'protocol/gm7_simplified_s2/vectors.json'
sys.path.insert(0,str(app/'tests'))
from gm7_fixture import current_wire
data=json.loads(vectors.read_text())
rows=data['vectors']
fixture='/* G7V4 independent vectors and retired G7V3 rejection cases. */\n'
for i,row in enumerate(rows):
 retired=bytes.fromhex(row['hex'])
 raw=current_wire(retired,bytes.fromhex(data['public_key_hex']))
 fixture+=f'static const uint8_t retired_{i}[]={{'+','.join(str(x) for x in retired)+'};\n'
 fixture+=f'static const uint8_t vector_{i}[]={{'+','.join(str(x) for x in raw)+'};\n'
fixture+='struct fixture {const char *name;const uint8_t *wire;size_t size;const uint8_t *retired;};\nstatic const struct fixture fixtures[]={\n'
for i,row in enumerate(rows):fixture+='{'+json.dumps(row['name'])+f',vector_{i},sizeof vector_{i},retired_{i}'+'},\n'
fixture+='};\n';(out/'gm7_vectors.h').write_text(fixture)
cc=os.environ.get('CC') or ('/opt/homebrew/opt/llvm/bin/clang' if Path('/opt/homebrew/opt/llvm/bin/clang').exists() else shutil.which('clang'))
tiny=a.deps.resolve()/'modules/crypto/tinycrypt/lib'
sources=[app/'protocol'/n for n in ['gm7_codec.c','gm7_control.c','gm7_owner.c','gm7_schedule.c','gm7_air.c','gm7_bridge.c','gm7_promote.c','group_auth.c','gnss_diagnostics.c']]
sources+=[app/'src'/n for n in ['gm7_source.c','precision.c']]
sources+=[tiny/'source'/n for n in ['hmac.c','sha256.c','utils.c']]
sources+=[app/'tests/gm7_test.c']
command=[cc,'-std=c11','-Wall','-Wextra','-Werror','-Wno-default-const-init-var-unsafe','-g','-fsanitize=address,undefined','-fno-sanitize-recover=all','-I'+str(app/'include'),'-I'+str(app/'protocol'),'-I'+str(out),'-I'+str(tiny/'include'),*map(str,sources),'-o',str(out/'gm7-test')]
tracked=[app/"tests/gm7_fixture.py",*app.rglob('*.c'),*app.rglob('*.h'),*app.rglob('*.inc'),app/'tools/gm7_startup_tests.py',Path(__file__).resolve()]
before={str(f.relative_to(repo)):hashlib.sha256(f.read_bytes()).hexdigest() for f in tracked}
receipt={'sources':before,'status':'INCOMPLETE','compiler':cc,'command':command,'vectors_sha256':hashlib.sha256(vectors.read_bytes()).hexdigest(),'hardware':'NOT_TESTED'}
try:
 with (out/'compile.log').open('w') as f:subprocess.run(command,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 with (out/'run.log').open('w') as f:subprocess.run([str(out/'gm7-test')],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 for name in ['kernel.h','irq.h','sys/atomic.h','random/random.h','bluetooth/bluetooth.h','bluetooth/conn.h','bluetooth/gatt.h','bluetooth/hci.h']:
  header=out/'zephyr'/name;header.parent.mkdir(parents=True,exist_ok=True);header.write_text('/* Fake public BLE boundary. */\n')
 compatibility=[app/'tests/gm7_admission_test.c',*[app/'protocol'/n for n in ['network.c','election_policy.c','gm_diagnostics.c','group_join.c','group_auth.c','group_control.c','authority_codec.c','precision_codec.c','relay_codec.c']],*[tiny/'source'/n for n in ['hmac.c','sha256.c','utils.c']]]
 compat=[cc,'-std=c11','-O1','-g','-Wall','-Wextra','-Werror','-Wno-unused-function','-Wno-unused-variable','-Wno-unused-parameter','-Wno-default-const-init-var-unsafe','-fsanitize=address,undefined','-fno-sanitize-recover=all','-DR2_GM5_NATIVE=1',*['-I'+str(x) for x in [app/'include',app/'protocol',app/'tests',tiny/'include',out]],*map(str,compatibility),'-o',str(out/'admission-test')]
 receipt['admission_command']=compat
 with (out/'admission.compile.log').open('w') as f:subprocess.run(compat,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 with (out/'admission.run.log').open('w') as f:subprocess.run([str(out/'admission-test')],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 join_compat=compat.copy();join_compat[join_compat.index(str(app/'tests/gm7_admission_test.c'))]=str(app/'tests/gm7_join_compat_test.c');join_compat[-1]=str(out/'join-compat-test');join_compat.insert(1,'-DR2_GM7_NATIVE=1')
 receipt['join_compat_command']=join_compat
 with (out/'join-compat.compile.log').open('w') as f:subprocess.run(join_compat,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 # Replay the same service projections with the common image's GM7-only
 # admission and transport, alongside the general client/server fixture.
 join_common=join_compat.copy()
 join_common[join_common.index('-DR2_GM5_NATIVE=1')]='-DR2_COMMON_IMAGE=1'
 join_common[-1]=str(out/'join-common-test')
 receipt['join_common_command']=join_common
 with (out/'join-common.compile.log').open('w') as f:subprocess.run(join_common,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 transport=[cc,'-std=c11','-O1','-g','-Wall','-Wextra','-Werror','-Wno-unused-function','-Wno-unused-variable','-Wno-unused-parameter','-Wno-default-const-init-var-unsafe','-fsanitize=address,undefined','-fno-sanitize-recover=all','-DR2_GM7_NATIVE=1',*['-I'+str(x) for x in [app/'include',app/'protocol',app/'tests',tiny/'include',out]],str(app/'tests/gm7_transport_test.c'),*[str(app/'protocol'/n) for n in ['group_auth.c','group_control.c','authority_codec.c']],*[str(tiny/'source'/n) for n in ['hmac.c','sha256.c','utils.c']],'-o',str(out/'transport-test')]
 receipt['transport_command']=transport
 with (out/'transport.compile.log').open('w') as f:subprocess.run(transport,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 with (out/'transport.run.log').open('w') as f:subprocess.run([str(out/'transport-test')],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 hal=out/'hal';hal.mkdir(exist_ok=True)
 (hal/'nrf_timer.h').write_text('#include <stdint.h>\nextern uint32_t gm7_fake_counter;\n#define NRF_TIMER3 ((void*)3)\n#define NRF_TIMER_TASK_CAPTURE2 2\n#define NRF_TIMER_CC_CHANNEL2 2\nstatic inline void nrf_timer_task_trigger(void *timer,int task){(void)timer;(void)task;}\nstatic inline uint32_t nrf_timer_cc_get(void *timer,int cc){(void)timer;(void)cc;\n#ifdef R2_GM7_SERVICE_CLOCK_TEST\n extern uint32_t gm7_test_counter_read(void);return gm7_test_counter_read();\n#else\n return gm7_fake_counter;\n#endif\n}\n')
 (hal/'nrf_rtc.h').write_text('#include <stdint.h>\nextern uint32_t gm7_fake_guard;\n#define NRF_RTC1 ((void*)1)\nstatic inline uint32_t nrf_rtc_counter_get(void *rtc){(void)rtc;\n#ifdef R2_GM7_SERVICE_CLOCK_TEST\n extern uint32_t gm7_test_rtc_read(void);return gm7_test_rtc_read();\n#else\n return gm7_fake_guard;\n#endif\n}\n')
 clock=[cc,'-std=c11','-Wall','-Wextra','-Werror','-g','-fsanitize=address,undefined','-fno-sanitize-recover=all','-I'+str(out),'-I'+str(app/'include'),str(app/'src/gm7_clock.c'),str(app/'tests/gm7_clock_test.c'),'-o',str(out/'clock-test')]
 receipt['clock_command']=clock
 with (out/'clock.compile.log').open('w') as f:subprocess.run(clock,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 with (out/'clock.run.log').open('w') as f:subprocess.run([str(out/'clock-test')],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 nomination=[x for x in receipt['command'] if not x.endswith('/protocol/gm7_owner.c')]
 nomination[nomination.index(str(app/'tests/gm7_test.c'))]=str(app/'tests/gm7_nomination_test.c')
 nomination[-1]=str(out/'nomination-test')
 receipt['nomination_command']=nomination
 with (out/'nomination.compile.log').open('w')as f:subprocess.run(nomination,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 with (out/'nomination.run.log').open('w')as f:subprocess.run([str(out/'nomination-test')],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 service_sources=[p for p in sources if p.name!='gm7_test.c']+[app/'tests/gm7_service_test.c',app/'src/ui_render.c']
 service=[cc,'-std=c11','-O1','-g','-Wall','-Wextra','-Werror','-Wno-unused-function','-Wno-unused-variable','-Wno-unused-parameter','-Wno-default-const-init-var-unsafe','-fsanitize=address,undefined','-fno-sanitize-recover=all','-DR2_GM7_NATIVE=1',*['-I'+str(x) for x in [app/'include',app/'protocol',app/'tests',tiny/'include',out]],*map(str,service_sources),'-o',str(out/'service-test')]
 receipt['service_command']=service
 with (out/'service.compile.log').open('w') as f:subprocess.run(service,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 with (out/'service.run.log').open('w') as f:subprocess.run([str(out/'service-test'),str(out)],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 readiness=service.copy();readiness[readiness.index(str(app/'tests/gm7_service_test.c'))]=str(app/'tests/gm7_readiness_service_test.c');readiness[-1]=str(out/'readiness-service-test')
 receipt['readiness_service_command']=readiness
 with (out/'readiness-service.compile.log').open('w')as f:subprocess.run(readiness,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 with (out/'readiness-service.run.log').open('w')as f:subprocess.run([str(out/'readiness-service-test')],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 join_service=service.copy();join_service[join_service.index(str(app/'tests/gm7_service_test.c'))]=str(app/'tests/gm7_join_service_test.c');join_service[-1]=str(out/'join-service-test')
 receipt['join_service_command']=join_service
 with (out/'join-service.compile.log').open('w')as f:subprocess.run(join_service,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 with (out/'join-service.run.log').open('w')as f:subprocess.run([str(out/'join-service-test'),str(out/'join-service.bin')],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 for variant in ('join-compat','join-common'):
  with (out/(variant+'.run.log')).open('w') as f:
   for case in range(5):subprocess.run([str(out/(variant+'-test')),str(out/'join-service.bin'),str(case)],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 bootstrap=service.copy();bootstrap[bootstrap.index(str(app/'tests/gm7_service_test.c'))]=str(app/'tests/gm7_bootstrap_service_test.c');bootstrap[-1]=str(out/'bootstrap-service-test')
 receipt['bootstrap_service_command']=bootstrap
 with (out/'bootstrap-service.compile.log').open('w')as f:subprocess.run(bootstrap,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 with (out/'bootstrap-service.run.log').open('w')as f:subprocess.run([str(out/'bootstrap-service-test'),str(out/'bootstrap.bin')],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 dispatcher=(app/'src/rc_profile_service.c').read_text()
 bodies=dispatcher[dispatcher.index('static struct r2_identity physical;'):dispatcher.index('void r2_service_clock(')]
 bodies+=dispatcher[dispatcher.index('int r2_service_run('):dispatcher.index('int r2_service_preflight(')]
 bodies+=dispatcher[dispatcher.index('static int transition('):dispatcher.index('int r2_service_restart(')]
 bodies+=dispatcher[dispatcher.index('void r2_service_supervise('):dispatcher.index('int r2_service_name(')]
 names=['physical','enrollment','rc_active','configured','pending','target','resuming','running','rx_requested','rx_suspended','until','incarnation','test_parent','changes','failure','now_us']
 renamed={n:'dispatch_'+n for n in names}
 renamed.update({'transition':'dispatcher_transition','r2_service_configure':'dispatcher_configure','r2_service_run':'dispatcher_run','r2_service_profile':'dispatcher_profile','r2_service_supervise':'dispatcher_supervise'})
 (out/'gm7_dispatch_under_test.h').write_text(''.join(f'#define {k} {v}\n'for k,v in renamed.items())+bodies+'\n'+''.join(f'#undef {k}\n'for k in renamed))
 resume_sources=[p for p in service_sources if p.name!='gm7_service_test.c']+[app/'tests/gm7_resume_service_test.c']
 resume=service[:service.index(str(service_sources[0]))]+[*map(str,resume_sources),'-o',str(out/'resume-service-test')]
 receipt['resume_service_command']=resume
 with (out/'resume-service.compile.log').open('w')as f:subprocess.run(resume,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 with (out/'resume-service.run.log').open('w')as f:subprocess.run([str(out/'resume-service-test')],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 # Execute original dispatcher snapshots and the original watchdog in distinct
 # translation units, exchanging the complete production status structure.
 resume_fixture=(app/'tests/gm7_resume_service_test.c').read_text().replace('int main(int argc, char **argv)','int historical_resume_main(int argc, char **argv)')
 (out/'gm7_resume_fixture.inc').write_text(resume_fixture)
 snapshot=dispatcher[dispatcher.index('static void ui_snapshot_profile('):dispatcher.index('bool r2_service_snapshot_try(')]
 snapshot_names={n:'dispatch_'+n for n in names};snapshot_names['r2_service_snapshot']='dispatcher_snapshot'
 (out/'gm7_dispatch_snapshot.inc').write_text(''.join(f'#define {k} {v}\n'for k,v in snapshot_names.items())+snapshot+''.join(f'#undef {k}\n'for k in snapshot_names))
 progress=resume.copy();progress[progress.index(str(app/'tests/gm7_resume_service_test.c'))]=str(app/'tests/gm7_resume_progress_test.c');progress[-1]=str(out/'resume-progress-test')
 receipt['resume_progress_command']=progress
 with (out/'resume-progress.compile.log').open('w')as f:subprocess.run(progress,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 with (out/'resume-progress.run.log').open('w')as f:subprocess.run([str(out/'resume-progress-test'),str(out/'resume-progress.bin')],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 wd_fixture=(app/'tests/watchdog_test.c').read_text().replace('int main(int argc,char **argv)','int historical_watchdog_main(int argc,char **argv)')
 assert wd_fixture.endswith('}\n');wd_fixture=wd_fixture[:-2]+' return 0;\n}\n'
 (out/'gm7_watchdog_fixture.inc').write_text(wd_fixture)
 for name in ['device.h','drivers/watchdog.h','drivers/hwinfo.h','sys/reboot.h','cmsis_core.h','build_identity.h']:
  header=out/('zephyr/'+name if '/'in name or name=='device.h' else name);header.parent.mkdir(parents=True,exist_ok=True);header.write_text('/* Fake public platform boundary. */\n')
 progress_wd=[cc,'-std=c11','-O1','-g','-Wall','-Wextra','-Werror','-Wno-unused-function','-Wno-unused-variable','-Wno-unused-parameter','-Wno-default-const-init-var-unsafe','-fsanitize=address,undefined','-fno-sanitize-recover=all',*['-I'+str(x)for x in [out,app/'include',app/'protocol',app/'tests']],str(app/'tests/gm7_resume_watchdog_test.c'),str(app/'src/watchdog_policy.c'),'-o',str(out/'resume-watchdog-test')]
 receipt['resume_watchdog_command']=progress_wd
 with (out/'resume-watchdog.compile.log').open('w')as f:subprocess.run(progress_wd,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 with (out/'resume-watchdog.run.log').open('w')as f:subprocess.run([str(out/'resume-watchdog-test'),str(out/'resume-progress.bin')],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 reservation_sources=[p for p in service_sources if p.name!='gm7_service_test.c']+[app/'tests/gm7_reservation_service_test.c']
 reservation=service[:service.index(str(service_sources[0]))]+[*map(str,reservation_sources),'-o',str(out/'reservation-service-test')]
 receipt['reservation_service_command']=reservation
 with (out/'reservation-service.compile.log').open('w')as f:subprocess.run(reservation,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 with (out/'reservation-service.run.log').open('w')as f:subprocess.run([str(out/'reservation-service-test')],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 timebase=reservation.copy();timebase[timebase.index(str(app/'tests/gm7_reservation_service_test.c'))]=str(app/'tests/gm7_timebase_service_test.c');timebase[-1]=str(out/'timebase-service-test')
 receipt['timebase_service_command']=timebase
 with (out/'timebase-service.compile.log').open('w')as f:subprocess.run(timebase,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 with (out/'timebase-service.run.log').open('w')as f:
  for mode in range(10):subprocess.run([str(out/'timebase-service-test'),str(mode)],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 bridge_sources=[p for p in service_sources if p.name!='gm7_service_test.c']+[app/'tests/gm7_bridge_service_test.c',app/'src/gm7_clock.c']
 bridge_command=service[:service.index(str(service_sources[0]))]+['-DR2_GM7_SERVICE_CLOCK_TEST=1',*map(str,bridge_sources),'-o',str(out/'bridge-service-test')]
 receipt['bridge_service_command']=bridge_command
 with (out/'bridge-service.compile.log').open('w')as f:subprocess.run(bridge_command,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 with (out/'bridge-service.run.log').open('w')as f:
  for mode in range(6):subprocess.run([str(out/'bridge-service-test'),str(mode)],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 with (out/'startup.driver.log').open('w') as f:subprocess.run([sys.executable,str(app/'tools/gm7_startup_tests.py'),'--deps',str(a.deps),'--out',str(out/'startup')],env={**os.environ,'CC':cc},stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 native=(app/'src/gm7_controller.c').read_text()
 (out/'gm7_controller_under_test.h').write_text(native[native.index('struct gm7_lll {'):])
 native_sources=[p for p in sources if p.name!='gm7_test.c']+[app/'tests/gm7_controller_test.c']
 controller=[cc,'-std=c11','-O1','-g','-Wall','-Wextra','-Werror','-Wno-unused-function','-Wno-unused-variable','-Wno-unused-parameter','-Wno-default-const-init-var-unsafe','-fsanitize=address,undefined','-fno-sanitize-recover=all',*['-I'+str(x) for x in [app/'include',app/'protocol',app/'tests',tiny/'include',out]],*map(str,native_sources),'-o',str(out/'controller-test')]
 receipt['controller_command']=controller
 with (out/'controller.compile.log').open('w') as f:subprocess.run(controller,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 with (out/'controller.run.log').open('w') as f:subprocess.run([str(out/'controller-test')],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 radio_sources=[app/'tests/radio_service_test.c',*[app/'src'/n for n in ['radio_precision.c','relay_precision.c','core.c','clock.c','nmea.c','precision.c']],*[app/'protocol'/n for n in ['gm7_promote.c','gnss_diagnostics.c','role_announcement.c','group_join.c','group_auth.c','group_control.c','group_precision.c','authority_codec.c','precision_codec.c','relay_codec.c']],*[tiny/'source'/n for n in ['hmac.c','sha256.c','utils.c']]]
 radio=[cc,'-std=c11','-O1','-g','-Wall','-Wextra','-Werror','-Wno-unused-function','-Wno-unused-variable','-Wno-unused-parameter','-Wno-default-const-init-var-unsafe','-fsanitize=address,undefined','-fno-sanitize-recover=all','-DR2_GM7_NATIVE=1',*['-I'+str(x) for x in [app/'include',app/'protocol',app/'tests',tiny/'include',out]],*map(str,radio_sources),'-o',str(out/'radio-test')]
 receipt['radio_command']=radio
 with (out/'radio.compile.log').open('w') as f:subprocess.run(radio,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 with (out/'radio.run.log').open('w') as f:
  for mode in [61,16,17,20,22,30,31,32,33,34,50]:subprocess.run([str(out/'radio-test'),str(mode)],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 radio_fixture=(app/'tests/radio_service_test.c').read_text().replace('int main(int argc,char **argv)','int historical_radio_main(int argc,char **argv)')
 assert radio_fixture.endswith('}\n');radio_fixture=radio_fixture[:-2]+' return 0;\n}\n'
 (out/'gm7_radio_fixture.inc').write_text(radio_fixture)
 bootstrap_radio=radio.copy();bootstrap_radio[bootstrap_radio.index(str(app/'tests/radio_service_test.c'))]=str(app/'tests/gm7_bootstrap_radio_test.c');bootstrap_radio[-1]=str(out/'bootstrap-radio-test')
 receipt['bootstrap_radio_command']=bootstrap_radio
 with (out/'bootstrap-radio.compile.log').open('w')as f:subprocess.run(bootstrap_radio,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=45)
 with (out/'bootstrap-radio.run.log').open('w')as f:subprocess.run([str(out/'bootstrap-radio-test'),str(out/'bootstrap.bin')],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 for mode in ['legacy','gm7']:
  core=[cc,'-std=c11','-Wall','-Wextra','-Werror','-fsanitize=address,undefined','-fno-sanitize-recover=all','-I'+str(app/'include'),*(['-DR2_GM7_NATIVE=1']if mode=='gm7' else[]),str(app/'src/core.c'),str(app/'tests/core_test.c'),'-o',str(out/('core-'+mode))]
  with (out/('core-'+mode+'.compile.log')).open('w')as f:subprocess.run(core,stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
  with (out/('core-'+mode+'.run.log')).open('w')as f:subprocess.run([str(out/('core-'+mode))],stdout=f,stderr=subprocess.STDOUT,check=True,timeout=30)
 assert before=={str(f.relative_to(repo)):hashlib.sha256(f.read_bytes()).hexdigest() for f in tracked},'Source changed during GM7 suite'
 receipt['status']='PASS'

finally:
 receipt['files']={str(p.relative_to(out)):hashlib.sha256(p.read_bytes()).hexdigest() for p in out.rglob('*') if p.is_file()}
 (out/'receipt.json').write_text(json.dumps(receipt,indent=2)+'\n')
 print(json.dumps({'status':receipt['status'],'out':str(out)}))
