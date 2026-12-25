#!/usr/bin/env python3
"""Offline HT1 preference and owner tests using the shared public-driver fakes."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile

here = Path(__file__).resolve().parent
app = here.parents[1] / 't096'
parser = argparse.ArgumentParser()
parser.add_argument('--deps', type=Path, required=True)
crypto = parser.parse_args().deps.resolve() / 'modules/crypto/tinycrypt/lib'

with tempfile.TemporaryDirectory() as temp:
    out = Path(temp)
    for name in ['kernel', 'irq', 'device', 'drivers/gpio', 'drivers/uart', 'sys/atomic']:
        header = out / ('zephyr/' + name + '.h')
        header.parent.mkdir(parents=True, exist_ok=True)
        header.touch()
    flags = [os.getenv('CC', 'clang'), '-std=gnu11', '-O1', '-Wall', '-Wextra', '-Werror',
             '-Wno-unused-parameter', '-Wno-unused-function', '-Wno-unused-variable',
             '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
             '-DR2_HT1', '-DCONFIG_BOARD_HT1', '-I'+temp, '-I'+str(app/'tests'),
             '-I'+str(app/'include'), '-I'+str(app/'protocol')]

    def run(name, *sources):
        binary = out / name
        subprocess.run([*flags, *sources, '-o', binary], check=True, timeout=45)
        subprocess.run([binary], check=True, timeout=15)

    run('preferences', here/'preferences.c')
    # Reuse the actual callbacks and fake UART ownership counters.
    gnss = out / 'receiver.c'
    gnss.write_text('''#include "gnss_fake.h"
#define k_uptime_get() (now/1000)
''' + (app/'tests/gnss_test.c').read_text().split('int main(', 1)[0] + '''
static unsigned prefs=HT1_RUNTIME_GPS_OFF;
unsigned ht1_runtime(void){return prefs;}
struct ht1_motion ht1_motion_snapshot(void){return (struct ht1_motion){0};}
int main(void){
 assert(!r2_gnss_start());
 now=20000;r2_gnss_poll(now);assert(!levels[1]&&!init_calls&&!capture_stops);
 for(unsigned i=0;i<2;i++){
  prefs=0;r2_gnss_poll(++now);now+=10000;r2_gnss_poll(now);
  if(!i)pending_worker(NULL,NULL,NULL);
  assert(levels[1]&&init_calls==1&&enable_calls==i+1&&!disabled);
  assert(!recent_position(now));
  setup.step=UC6580_DONE;
  r2_gnss_aid(0,0,false,false);
  assert(!recent_position(now));
  r2_gnss_aid(0,0,false,true);
  assert(!recent_position(now-1)&&recent_position(now)&&recent_position(now+119999999));
  assert(!recent_position(now+120000000)&&!aid_status.attempts);
  prefs=HT1_RUNTIME_GPS_OFF;r2_gnss_poll(++now);
  assert(!recent_position(now));
  assert(disable_calls==i+1&&levels[1]);
  event(UART_RX_RDY,rx[0],0,1);assert(!received_bytes);
  event(UART_RX_DISABLED,NULL,0,0);r2_gnss_poll(++now);assert(levels[1]);
  event(UART_RX_BUF_RELEASED,rx[0],0,0);r2_gnss_poll(++now);
  assert(!levels[1]&&!capture_stops&&!faults);
 }
 r2_gnss_stop();r2_gnss_poll(++now);assert(capture_stops==1&&!r2_gnss_close_result());
 puts("PASS saved GNSS off, two DMA drains and restarts, shared capture lifetime");
}
''')
    run('receiver', '-DR2_GM7_NATIVE', gnss, app/'src/uc6580_setup.c')
    profile = out / 'profile.c'
    profile.write_text((app/'tests/watchdog_profile_test.c').read_text().split('int main(', 1)[0] + '''
void ht1_set_gm(bool gm,bool serving){assert(!gm&&!serving);}
bool ht1_boot_mode(bool fallback){return true;}
unsigned ht1_setting(unsigned field){return field==HT1_HOP?3:field==HT1_BLE_OFF;}
int main(void){
 struct r2_identity id={.silicon="1000000000000001",.boot=1234};
 struct r2_enrollment e={.rc_dynamic=true,.group={.id=1,.epoch=1,.psk={1}},.local_capabilities=3};
 assert(!r2_service_configure(&id,&e)&&!r2_service_run(k_uptime_get()));
 assert(!receive_policy&&!rc_state.active&&!gm.active&&rx_suspended&&joined);
 assert(r2_service_ble_min_hop()==3&&!r2_service_ble_rx_requested());
 assert(!r2_service_ble_rx(true,k_uptime_get()));r2_service_supervise();
 assert(receive_policy&&rc_state.active&&incarnation!=id.boot&&applied_min_hop==3);
 puts("PASS saved BLE off, fresh RC incarnation and restored minimum hop");
}
''')
    run('profile', '-Wno-default-const-init-var-unsafe', profile, app/'protocol/group_auth.c', '-I'+str(crypto/'include'),
        *(crypto/'source'/n for n in ['hmac.c', 'sha256.c', 'utils.c']))
    # Check the rendered labels against the pinned database, including
    # abbreviated cities that must fit alongside the current-choice dot.
    aliases = {'BAHIA BANDERAS': 'BAHIA BAND', 'BLANC-SABLON': 'BLANC SAB',
               'CAMBRIDGE BAY': 'CAMBRDG BAY', 'CIUDAD JUAREZ': 'CD JUAREZ',
               'DAWSON CREEK': 'DAWSON CRK', 'INDIANAPOLIS': 'INDIANAP',
               'RANKIN INLET': 'RANKIN IN', 'SWIFT CURRENT': 'SWIFT CURR'}
    zones = json.loads((app/'data/manifest.json').read_text())['zones']
    labels = [z['name'].split('/')[-1].replace('_', ' ').upper() for z in zones]
    assert len(labels) == 119 and [z['id'] for z in zones] == list(range(1, 120))
    (out/'expected.inc').write_text(','.join(json.dumps(aliases.get(n, n)) for n in labels))
    run('display', '-DR2_GM7_NATIVE', '-DR2_TZ_AUTO', '-DR2_TZ_WIRE',
        '-DR2_TIMING_DIAGNOSTICS', '-DR2_UI_PARTIAL_JOBS', '-DR2_LORA',
        '-DR2_LORA_PASSIVE_SLOW', here/'display_zone.c',
        app/'src/precision.c', app/'src/time_zone_database.c')

    # Same synthetic hardware boundary as t096/tools/lora_ram_tests.py.
    owner = (app/'src/lora_passive_service.c').read_text()
    (out/'owner.inc').write_text('\n'.join(line for line in owner.splitlines()
                                           if not line.startswith('#include')))
    hw = (app/'src/lora_hw.c').read_text()
    start = hw.index('static struct r2_lora_hw_rejection rejected;')
    (out/'admission.inc').write_text(hw[start:hw.index('\n#endif\nstatic int ', start)])
    run('lora', '-Wno-default-const-init-var-unsafe', '-DR2_LORA_PASSIVE_SLOW',
        '-DR2_LORA_BOOT_RX', '-DR2_PASSIVE_SERVICE_BODY="owner.inc"',
        '-DR2_HW_ADMISSION_BODY="admission.inc"', here/'radio_preferences.c',
        app/'src/lora_passive_core.c', app/'protocol/lora_passive.c',
        app/'src/lora_rc8_policy.c', app/'protocol/lora_rc8.c',
        app/'protocol/group_auth.c', '-I'+str(crypto/'include'),
        *(crypto/'source'/n for n in ['hmac.c', 'sha256.c', 'utils.c']))

    timing = out/'timing.c'
    timing.write_text((app/'tests/time_service_test.c').read_text().split('int main(', 1)[0] + '''
static unsigned prefs;
static bool lamp;
unsigned ht1_runtime(void){return prefs;}
bool r2_gnss_positioned_pps(void){return true;}
void r2_capture_pps_led(bool pulse,bool solid){assert(!solid);lamp=pulse;}
int main(void){
 ticks=0;r2_time_init();r2_time_start();
 for(unsigned i=1;i<=15;i++){pulse(i,0);navigation(i,'A');}
 assert(lamp&&source.utc_bound&&clock_state.pps_established);
 unsigned epoch=clock_state.view.source_epoch;
 prefs=HT1_RUNTIME_GPS_OFF;
 r2_time_input_pps(ticks);r2_time_service();
 assert(!lamp&&!source.utc_bound&&!clock_state.view.valid&&!clock_state.view.source_available);
 assert(!clock_state.position.valid&&!clock_state.view.pps_present&&clock_state.view.source_epoch!=epoch);
 pulse(16,0);navigation(16,'A');assert(!count&&!lamp&&!source.utc_bound);
 prefs=0;r2_time_service();assert(!lamp&&!clock_state.view.valid);
 for(unsigned i=17;i<=31;i++){pulse(i,0);navigation(i,'A');}
 assert(lamp&&source.utc_bound&&clock_state.pps_established);
 int64_t utc;assert(!r2_time_source_utc_now(epoch,&utc));
 puts("PASS GNSS OFF fences qualified clock, queue and old epoch, ON requires reacquisition");
}
''')
    run('timing', '-include', app/'tests/zephyr_fake.h', '-DR2_GM7_NATIVE', '-DR2_TZ_AUTO',
        timing, *(app/'src'/(name+'.c') for name in
                  ['clock', 'nmea', 'precision', 'time_zone_database', 'time_zone_selector']))

    # Run the main-loop source selector with independent simulated leases.
    main = (app/'src/main.c').read_text()
    start = main.index('static void __attribute__((noinline)) sync_led(')
    sync = out/'sync.c'
    sync.write_text('''
#include <assert.h>
#include <stdio.h>
#include "ui_menu.h"
#include "ht1_sync_led.h"
#include "capture.h"
#include "ui.h"
struct r2_service_status {bool profile_rc,follower,closing;int error;
 uint64_t root_boot,profile_incarnation;uint32_t source_epoch;
 struct r2_radio_precision_view precision;};
static struct r2_rf_clock_sample ble_clock,lora_clock;
static unsigned prefs=HT1_RUNTIME_SYNC,arms,delay;
static uint64_t tick=1000;
unsigned ht1_runtime(void){return prefs;}
int64_t r2_time_now_us(void){return tick;}
bool r2_capture_now_at(struct r2_capture *at,uint64_t *now){
 *at=(struct r2_capture){tick*16,1,R2_CAPTURE_NOW};*now=tick;return true;
}
void r2_capture_pps_led(bool pulse,bool solid){assert(!pulse&&!solid);delay=0;}
bool r2_service_rf_clock_try(struct r2_rf_clock_sample *out,struct r2_capture at,
 uint64_t now,r2_ui_read_boundary_fn boundary,void *context){*out=ble_clock;return true;}
void r2_lora_rf_clock(struct r2_rf_clock_sample *out,struct r2_capture at,uint64_t now){*out=lora_clock;}
void ht1_led_schedule(struct r2_capture at,uint32_t us){if(us)arms++;delay=us;}
''' + main[start:main.index('\n#endif', start)] + '''
int main(void){
 struct r2_service_status s={.profile_rc=true};
 ble_clock=(struct r2_rf_clock_sample){.root=1,.boot=2,.time_ns=985000000,
   .utc=true,.available=true,.fresh=true,.fresh_until_us=30000};
 lora_clock=ble_clock;lora_clock.time_ns=990000000;
 sync_led(&s,true);assert(arms==1&&delay==15000);
 tick+=5000;sync_led(&s,true);assert(arms==1);
 ble_clock.fresh=false;tick+=5000;sync_led(&s,true);assert(arms==2&&delay==10000);
 lora_clock.fresh=false;tick+=5000;sync_led(&s,true);assert(!delay);
 ble_clock.fresh=true;s.profile_rc=false;tick+=5000;sync_led(&s,true);assert(!delay);
 s.follower=true;tick+=5000;sync_led(&s,true);assert(!delay);
 ble_clock.fresh_until_us=90000;tick+=5000;sync_led(&s,true);assert(delay==15000);
 sync_led(&s,false);assert(!delay);
 s.profile_rc=true;s.follower=false;
 s.precision=(struct r2_radio_precision_view){.rms_valid=true,.rms_ns=199,.authorized=true,.map_valid=true};
 ble_clock.rate_valid=true;ble_clock.time_ns=765000000;ble_clock.fresh_until_us=tick+10000;
 sync_led(&s,true);assert(delay==235000);unsigned first=arms;
 ble_clock.fresh=false;
 for(unsigned i=0;i<69;i++){tick+=5000;sync_led(&s,true);assert(arms==first&&delay==235000);}
 tick+=20000;sync_led(&s,true);assert(!delay);
 ble_clock.fresh=true;ble_clock.fresh_until_us=tick+100000;
 s.precision.rms_ns=200;tick+=5000;sync_led(&s,true);assert(!delay);
 s.precision.rms_ns=199;tick+=5000;sync_led(&s,true);assert(delay==235000);
 ble_clock.fresh=false;s.root_boot=3;tick+=5000;sync_led(&s,true);assert(!delay);
 puts("PASS sub-200 ns LED hold, 200 ns cutoff, unchanged lease and root reset");
 puts("PASS SYNC prefers BLE, falls back to LoRa, rejects local GM and short leases, cancels on stop");
}
''')
    run('sync', sync)

    capture = (app/'src/capture.c').read_text()
    start = capture.index('void r2_capture_pps_led(')
    (out/'led_body.inc').write_text(capture[start:capture.index('bool r2_capture_pps_led_active(', start)])
    run('led_timer', here/'led_timer.c')
