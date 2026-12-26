/* Copyright(c)2026 Jonathan Yantis. SPDX-License-Identifier: MIT. */
/* Exact observer/session integration, fake immutable source records. */
struct rc_shadow_record;
static void record_filter(struct rc_shadow_record *);
#define R2_UI_SHADOW_RECORD record_filter
#define main state_main
#include "ui_critical_state_test.c"
#undef main
static unsigned population_change;
#ifdef R2_HT1
static uint32_t gap_first,gap_last;
unsigned ht1_runtime(void){return 0;}
static bool pps_lost,lora_pairs;
static uint32_t shadow_hint;
#endif

#ifdef R2_UI_SAVER_POWER
static void saver_sample(struct r2_ui_model *m,uint64_t now,bool timing){
 fake_now=m->sampled_ms=now;
 m->ble_valid_until_us=(now+100)*1000;
 m->clock.valid=m->ble_time_selected=m->precision.map_valid=timing;
 r2_ui_publish(m);
}

#ifdef R2_HT1
static void timer_menu(void){
 struct r2_ui_model sample={.profile_supported=true,.ble_rx_supported=true};
 struct r2_ui_menu m={0};
 struct r2_ui_button_state b={0};
 uint64_t t=100;
 #define PRESS(down,ms) r2_ui_menu_step(&m,&b,down,false,r2_ui_menu_controls(&sample,&m),t+=(ms))
 assert(PRESS(true,1)==R2_MENU_NONE&&PRESS(false,2999)==R2_MENU_PAGE);
 assert(PRESS(true,1)==R2_MENU_NONE&&PRESS(true,3000)==R2_MENU_OPEN);
 assert(PRESS(true,2000)==R2_MENU_NONE&&PRESS(false,60)==R2_MENU_NONE);
 while(m.item!=R2_MENU_SETTINGS){
  assert(PRESS(true,1)==R2_MENU_NONE&&PRESS(false,1499)==R2_MENU_NEXT);
  assert(t<20000);
 }
 assert(PRESS(true,1)==R2_MENU_NONE&&PRESS(false,1500)==R2_MENU_BACK&&m.settings==HT1_SETTINGS);
 const unsigned ms[]={30000,120000,300000,900000,1800000};
 assert(!ht1_elapsed(&m,HT1_SAVER,R2_UI_IDLE_MS-1)&&ht1_elapsed(&m,HT1_SAVER,R2_UI_IDLE_MS));
 assert(!ht1_elapsed(&m,HT1_OFF,R2_UI_SAVER_DURATION_MS-1)&&ht1_elapsed(&m,HT1_OFF,R2_UI_SAVER_DURATION_MS));
 while(m.item!=HT1_SET_SAVER)assert(PRESS(true,1)==R2_MENU_NONE&&PRESS(false,120)==R2_MENU_NEXT);
 for(unsigned page=HT1_SAVER;page<=HT1_OFF;page++){
  for(unsigned i=0;i<=HT1_BACK;i++){
   unsigned last=ht1_choice(&m,page);
   assert(PRESS(true,1)==R2_MENU_NONE&&PRESS(false,1500)==R2_MENU_BACK);
   assert(m.settings==page&&m.item==last);
   for(unsigned j=0;m.item!=i;j++){
    assert(j<HT1_CHOICES&&PRESS(true,1)==R2_MENU_NONE&&PRESS(false,120)==R2_MENU_NEXT);
   }
   assert(PRESS(true,1)==R2_MENU_NONE&&PRESS(false,1500)==R2_MENU_BACK);
   assert(m.settings==HT1_SETTINGS&&m.item==HT1_SET_SAVER+page-HT1_SAVER);
   assert(ht1_choice(&m,page)==(i==HT1_BACK?last:i));
   if(i<HT1_NEVER)assert(!ht1_elapsed(&m,page,ms[i]-1)&&ht1_elapsed(&m,page,ms[i]));
   else assert(!ht1_elapsed(&m,page,UINT64_MAX));
  }
  assert(PRESS(true,1)==R2_MENU_NONE&&PRESS(false,120)==R2_MENU_NEXT);
 }
 assert(PRESS(true,1)==R2_MENU_NONE&&PRESS(false,1500)==R2_MENU_BACK&&m.item==R2_MENU_SETTINGS);
 assert(PRESS(false,5000)==R2_MENU_CLOSE);
 #undef PRESS
 puts("PASS HT1 hold thresholds, settings navigation, both deadlines, Never and Back");
}
#endif
static void saver_outage(void){
#ifndef R2_HT1
 _Static_assert(R2_UI_IDLE_MS==600000,"T096 saver entry");
#elif defined(R2_HT1_SAVER_TRIAL)
 _Static_assert(R2_UI_IDLE_MS==120000&&R2_UI_SAVER_DURATION_MS==300000,"Field trial timers");
#else
 _Static_assert(R2_UI_IDLE_MS==300000&&R2_UI_SAVER_DURATION_MS==900000,"Normal HT1 timers");
#endif
 reset();
 struct r2_ui_model sample=model;
 sample.profile_rc=sample.boundary_clock=true;
 sample.clock.pps_present=false;
 input_idle_since=1000;
 status.screensaver=true;
 status.page=1;
 saver_sample(&sample,1000,true);
 assert(status.screensaver&&!status.saver_loss_pending);
 saver_sample(&sample,1010,false);
 saver_sample(&sample,1258,false);
 assert(status.screensaver&&status.saver_loss_pending);
 saver_sample(&sample,1259,true);
 assert(status.screensaver&&!status.saver_loss_pending&&status.page==1);
#ifdef R2_HT1
 uint64_t deadline=1000+R2_UI_SAVER_DURATION_MS;
 saver_sample(&sample,deadline-1,true);
 assert(!status.screen_off);
 saver_sample(&sample,deadline,true);
 assert(status.screen_off&&status.screensaver);
#else
 /* No external PPS LED. Keep the watch visible past the old blanking
  * deadline, a full day and the 32-bit millisecond boundary. */
 uint64_t deadline=UINT64_C(4294967296)-100;
 const uint64_t times[]={1800999,1801000,1801001,86401000,deadline};
 for(unsigned i=0;i<sizeof times/sizeof times[0];i++){
  saver_sample(&sample,times[i],true);
  assert(status.screensaver&&!status.screen_off);
 }
#endif
 saver_sample(&sample,deadline+1,false);
 saver_sample(&sample,deadline+250,false);
 assert(status.screensaver);
#ifdef R2_HT1
 assert(status.screen_off);
#else
 assert(!status.screen_off);
#endif
 saver_sample(&sample,deadline+251,false);
 assert(!status.screen_off&&!status.screensaver&&status.page==0&&input_idle_since==deadline+251);
 status.screensaver=true;
#ifdef R2_HT1
 status.screen_off=true;
#endif
 assert(!r2_ui_page(1)&&!status.screen_off&&!status.screensaver);
#ifdef R2_HT1
 timer_menu();
 status.menu.choice[0]=HT1_NEVER+1;
 status.menu.choice[1]=1;
 input_idle_since=deadline+300;
 saver_sample(&sample,deadline+30299,true);
 assert(!status.screensaver&&!status.screen_off);
 saver_sample(&sample,deadline+30300,true);
 assert(status.screen_off&&status.screensaver);
 assert(!r2_ui_page(1));
 status.menu.choice[1]=HT1_NEVER+1;
 saver_sample(&sample,deadline+2000000,true);
 assert(!status.screen_off);
 puts("PASS HT1 saver sleep, continuous 250 ms outage and manual wake");
#else
 puts("PASS T096 always visible past 24 hours, 250 ms outage across wrap and manual wake");
#endif
}
#endif
#if defined(R2_TIMING_DIAGNOSTICS) && !defined(R2_HT1)
#include "ht1_timing_diag.h"
void ht1_timing_diag_snapshot(struct ht1_timing_diag *out){*out=(struct ht1_timing_diag){0};}
#endif
static void record_filter(struct rc_shadow_record *r){
 r->map.normal=true;
#ifdef R2_HT1
 if(lora_pairs){
  r->map.lora=true;r->map.accepted=20+(r->sequence>=18)+(r->sequence>=33);
  if(r->sequence<=33)r->phase_ns=20000;
  return;
 }
 r->map.local_hold=true;
 r->map.map.effective=r->edge.tick-1;
 if(r->sequence>=gap_first&&r->sequence<=gap_last){
  r->map.map.effective=r->edge.tick-RC_SHADOW_HOLD_TICKS;
  r->phase_ns=100000;
  if(r->sequence==gap_first+1){r->map.local_hold=false;r->map.lora=true;}
 }
 if(r->sequence>=30)r->map.train=population_change;
#else
 if(r->sequence%11==0)r->phase_ns=500000000;
 if(r->sequence%17==0){r->valid=false;r->reason=RC_SHADOW_EXPIRED;}
 if(r->sequence%19==0)r->reference_fix=false;
 if(r->sequence%23==0)r->phase_ns=INT64_MIN;
 if(r->sequence%29==0)r->reference_seen=false;
 if(r->sequence>=30)switch(population_change){
  case 1:r->map.parent_epoch++;break;case 2:r->map.train++;break;
  case 3:r->map.local_hold=true;break;case 4:r->map.lora_delay_ns=123456789;break;
  case 5:r->map.lora=true;break;
 }
#endif
}
static void begin(void){
 reset();atomic_set(&ui_critical_dirty,0);priority=9;atomic_set(&ui_worker_phase,UI_UNSAFE);
 memset(&shadow_session,0,sizeof shadow_session);memset(&shadow_scope,0,sizeof shadow_scope);
 memset(&ui_shadow_observer,0,sizeof ui_shadow_observer);shadow_due=0;mode=0;witness_enabled=false;
 status.page=status.drawn_page=R2_UI_SHADOW_PAGE;status.ready=true;
}
static void tick(uint64_t now){
 fake_now=now;model.sampled_ms=now;model.ble_valid_until_us=(now+1000)*1000;
 model.clock.pps_present=model.clock.fix_active=true;model.clock.pps_age_us=(int64_t)(now%1000)*1000;
 struct r2_ui_status s=status;
#ifdef R2_HT1
 model.profile_rc=true;model.clock.pps_present=!pps_lost;
 shadow_tick(&model,&s,now,true,1,shadow_hint,7);
#else
 shadow_tick(&model,&s,now,true,1,0,7);
#endif
 /* Calls have no writable clock/model alias or discipline/export feedback. */
 assert(model.sampled_ms==now&&model.ble_valid_until_us==(now+1000)*1000);
 assert(ui_shadow_observer.published.session==status.shadow.session);
 assert(ui_shadow_observer.published.samples==status.shadow.samples);
}
int main(void){
#ifdef R2_UI_SAVER_POWER
 saver_outage();
#endif
#ifdef R2_HT1
 begin();lora_pairs=true;shadow_hint=R2_UI_HINT_KNOWN;
 for(uint64_t now=1000;now<=33750;now+=250)tick(now);
 assert(!shadow_session.active&&status.shadow.state==R2_SHADOW_SETTLING&&!status.shadow.samples);
 tick(34000);
 assert(shadow_session.active&&shadow_session.cursor==33&&!status.shadow.samples);
 tick(35000);
 assert(status.shadow.samples==1&&status.shadow.rms_ns==37&&status.shadow.p95_ns==37);
 lora_pairs=false;
 begin();gap_first=16;gap_last=17;shadow_hint=R2_UI_HINT_KNOWN|R2_UI_HINT_BLE_VALID;
 for(uint64_t now=1000;now<=16000;now+=250)tick(now);
 assert(shadow_session.active&&status.shadow.session==1);
 uint32_t samples=status.shadow.samples;
 shadow_hint=16|R2_UI_HINT_KNOWN;
 for(uint64_t now=16250;now<=17750;now+=250)tick(now);
 assert(shadow_session.active&&status.shadow.state==R2_SHADOW_WAIT_MAP&&status.shadow.samples==samples);
 shadow_hint=32|R2_UI_HINT_KNOWN|R2_UI_HINT_BLE_VALID;
 for(uint64_t now=18000;now<=20000;now+=250)tick(now);
 assert(shadow_session.active&&status.shadow.session==1&&status.shadow.skipped==2);
 assert(status.shadow.samples==samples+2&&status.shadow.rms_ns==37&&status.shadow.max_ns==37);
 pps_lost=true;tick(20250);
 assert(!shadow_session.active);
 tick(21250);
 assert(!shadow_session.active&&status.shadow.state==R2_SHADOW_WAIT_PPS);
 pps_lost=false;
 begin();gap_last=24;
 for(uint64_t now=1000;now<=20000;now+=250)tick(now);
 assert(!shadow_session.active&&status.shadow.session==1);
 begin();gap_first=gap_last=0;population_change=2;
 for(uint64_t now=1000;now<=31000;now+=250)tick(now);
 assert(!shadow_session.active&&status.shadow.session==1);
 puts("PASS HT1 keeps one BLE session through short gaps, skips stale and LoRa samples, and stops on PPS loss, sustained RF loss or train change");
#else
 state_main();begin();population_change=0;
 for(uint64_t now=1000;now<=29000;now+=250)tick(now);
 assert(shadow_session.active&&status.shadow.valid&&status.shadow.samples);
 struct r2_shadow_session independent={.entered=true};
 const struct r2_ui_shadow_window w=ui_shadow_observer.published;
 assert(w.session==1&&w.context==1&&w.hint==0&&w.control==7&&w.start_sequence<w.cursor);
 assert(r2_shadow_session_begin(&independent,0,w.start_tick,w.epoch,w.start_sequence));
 uint32_t cursor=w.start_sequence;
 while(cursor<w.cursor){
  struct rc_shadow_record r;struct rc_shadow_status st;assert(r2_shadow_read(cursor,&r,&st));cursor=r.sequence;
  bool usable=r.valid&&r.reason==RC_SHADOW_OK&&r.reference_seen&&r.reference_fix&&r.reference_pps;
  r2_shadow_session_sample(&independent,r.sequence,r.edge.tick,r.edge.epoch,usable,r.phase_ns);
 }
 struct r2_shadow_session_view v;r2_shadow_session_view(&independent,&v);
 assert(v.samples==status.shadow.samples&&v.skipped==status.shadow.skipped&&v.missing==status.shadow.missing);
 assert(v.mean_tenth_ns==status.shadow.mean_tenth_ns&&v.rms_ns==status.shadow.rms_ns&&
  v.max_ns==status.shadow.max_ns&&v.p95_ns==status.shadow.p95_ns&&v.p99_ns==status.shadow.p99_ns);
 assert(v.max_ns==500000000&&v.skipped&&v.approximate);
 /* Private session turnover never publishes a partially changed window. */
 ui_shadow_observer.context=2;ui_shadow_observer.hint=16;ui_shadow_observer.control=8;
 ui_shadow_observer.start_sequence=123;
 assert(!memcmp(&w,&ui_shadow_observer.published,sizeof w));
 unsigned key=ui_take();shadow_publish_locked(&status.shadow);ui_drop(key);
 assert(ui_shadow_observer.published.context==2&&ui_shadow_observer.published.start_sequence==123);
 for(unsigned change=1;change<=5;change++){
  begin();population_change=change;
  for(uint64_t now=1000;now<=31000;now+=250)tick(now);
  assert(!shadow_session.active&&shadow_session.session==1);
  bool restarted=false;
  for(uint64_t now=31250;now<=60000;now+=250){tick(now);if(shadow_session.active){restarted=true;break;}}
  assert(restarted&&shadow_session.session==2&&shadow_session.start_tick>=UINT64_C(30)*16000000);
 }
 puts("PASS actual UI warmup/cursor/publication, exact independently reconstructed mean/RMS/tails/exclusions and5 isolated source-population turnovers");
#endif
}
