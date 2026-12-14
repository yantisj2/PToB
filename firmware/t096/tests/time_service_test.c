/* Actual owner: an IRQ arrives after polling sampled time. */
#define R2_SWITCHABLE_FIELD 1
#define R2_GM7_NATIVE 1
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "time_service.h"
static bool witness_enabled,rc_selected,ble_requested=true;
static unsigned witness_drains;
bool r2_switch_rc_active(void){return rc_selected;}
bool r2_service_ble_rx_requested(void){return ble_requested;}
bool r2_shadow_enabled(void){return witness_enabled;}
void r2_shadow_poll_normal(void){++witness_drains;}
void r2_shadow_reference(struct r2_capture c,const struct r2_clock *s){(void)c;(void)s;}
static int64_t ticks=1000000;
static bool inject;
static uint64_t current_capture;
static uint8_t observed_uart[R2_TIME_CHUNK];
static size_t observed_size;
static int64_t observed_at;
bool r2_gnss_capture_now(struct r2_capture *out){
 if(!current_capture)return false;
 *out=(struct r2_capture){current_capture,1,R2_CAPTURE_NOW};return true;
}
int64_t k_uptime_get(void){return ticks/1000;}
static int64_t k_uptime_ticks(void){return ticks;}
static int64_t k_ticks_to_us_floor64(int64_t n){return n;}
void r2_gnss_observe(const uint8_t *b,size_t n,int64_t at)
{
 assert(n<=sizeof observed_uart);
 memcpy(observed_uart,b,n);observed_size=n;observed_at=at;
}
int r2_gnss_start(void){return 0;}
void r2_gnss_stop(void){}
int r2_gnss_close_result(void){return 0;}
int r2_gnss_input_error(void){return 0;}
enum r2_association r2_gnss_association(void){return R2_ASSOC_UNKNOWN;}
void r2_gnss_poll(int64_t now){if(inject){inject=false;ticks+=31;r2_time_input_pps(ticks);}}
#include "../src/time_service.c"
static void mixed_inputs(void)
{
 uint8_t bytes[R2_TIME_CHUNK];
 for(size_t i=0;i<sizeof bytes;++i)bytes[i]=(uint8_t)(i+32);
 r2_time_init();r2_time_start();ticks=1000000;
 r2_time_input_bytes(bytes,sizeof bytes,ticks);
 r2_time_input_bytes(bytes,0,ticks);
 memset(bytes,0,sizeof bytes);
 r2_time_input_precise_pps((struct r2_capture){UINT64_C(0x123456789),7,R2_CAPTURE_PPS},ticks);
 r2_time_service();
 assert(observed_at==ticks&&observed_size==R2_TIME_CHUNK);
 for(size_t i=0;i<sizeof observed_uart;++i)assert(observed_uart[i]==i+32);
 struct r2_clock c;r2_time_copy(&c);assert(c.view.pps_edges==1&&!c.view.faults);
 struct r2_source_pps_view p;r2_time_source_pps_snapshot(&p);
 assert(p.tick==UINT64_C(0x123456789)&&p.epoch==7&&p.observations==1);
}
static void pulse(unsigned sec,int step)
{
 ticks=sec*INT64_C(1000000);
 current_capture=ticks*16+step;
 r2_time_input_precise_pps((struct r2_capture){current_capture,1,R2_CAPTURE_PPS},ticks);
 r2_time_service();
}
static void navigation(unsigned sec,char status)
{
 char line[64];
 int n=snprintf(line,sizeof line,"$GNRMC,00%02u%02u.00,%c,,,,,,,010126,,,A",sec/60,sec%60,status);
 unsigned sum=0;
 for(int i=1;i<n;i++)sum^=(unsigned char)line[i];
 n+=snprintf(line+n,sizeof line-n,"*%02X\n",sum);
 ticks+=50000;current_capture+=800000;
 r2_time_input_bytes((uint8_t *)line,n,ticks);
 r2_time_service();
}
static void qualified_hold(void)
{
 for(unsigned fault=0;fault<4;fault++){
   rc_selected=false;ticks=0;current_capture=0;r2_time_init();r2_time_start();
   pulse(1,0);navigation(1,'V');
   assert(clock_state.view.state!=R2_TIME_PPS_HOLD);
   for(unsigned i=2;i<=12;i++){pulse(i,0);navigation(i,'A');}
   uint32_t epoch=clock_state.view.source_epoch;
   assert(source.utc_bound&&clock_state.translated_epoch==epoch);
   pulse(13,0);
   for(unsigned i=14;i<=16;i++){pulse(i,0);navigation(i,'A');}
   assert(clock_state.view.source_epoch==epoch&&clock_state.view.fix_active);
   for(unsigned i=17;i<=80;i++){
     pulse(i,0);
     if(fault!=3)navigation(i,'V');
     if(i>=20||fault!=3){
       assert(clock_state.view.state==R2_TIME_PPS_HOLD&&!clock_state.view.fix_active);
       assert(clock_state.view.source_epoch==epoch&&clock_state.translated_epoch==epoch);
       int64_t utc;
       assert(r2_time_source_utc_now(epoch,&utc)&&utc==INT64_C(1767225600000000)+ticks);
     }
   }
   if(fault==0||fault==3){
     for(unsigned i=81;i<=83;i++){pulse(i,0);navigation(i,'A');}
     assert(clock_state.view.fix_active&&clock_state.view.source_epoch==epoch);
     continue;
   }
   if(fault==1){pulse(81,0);navigation(82,'A');}
   else pulse(81,33);
   assert(clock_state.view.source_epoch!=epoch&&clock_state.view.state!=R2_TIME_PPS_HOLD);
 }
 puts("PASS T096 bound UTC through void and silent navigation, recovery, UTC conflict and phase step");
}
int main(void){
 mixed_inputs();
 r2_time_init();r2_time_start();inject=true;r2_time_service();
 struct r2_clock c;r2_time_copy(&c);assert(c.view.pps_edges==1&&!c.view.faults);
 ticks+=R2_INPUT_MAX_AGE_US;r2_time_input_pps(ticks-R2_INPUT_MAX_AGE_US);r2_time_service();
 r2_time_copy(&c);assert(c.view.reason==R2_INPUT_STALE&&c.view.faults==1);
 r2_time_init();r2_time_start();uint64_t capture=100000000;
 for(unsigned i=0;i<241;i++){
  ticks=10000000+(int64_t)i*1000000+(i%3)*100;
  r2_time_input_precise_pps((struct r2_capture){capture,1,R2_CAPTURE_PPS},ticks);
  ticks+=i%7*1000;current_capture=capture+160000;r2_time_service();capture+=16000160;
 }
 struct r2_pps_precision_view p;r2_time_precision_snapshot(&p);
 assert(p.fit_valid&&p.drift_ppb==10000&&p.fit_rms_ns==0);
 uint64_t ns,generation;
 assert(r2_time_source_read((struct r2_capture){current_capture,1,R2_CAPTURE_RADIO},&ns,&generation));
 assert(generation==240);
 struct r2_source_pps_view causal;r2_time_source_pps_snapshot(&causal);
 assert(causal.valid&&causal.epoch==1&&causal.observations==241&&causal.generation==239&&causal.map_from<causal.tick);
 assert(causal.phase_ns>=-5&&causal.phase_ns<=5); /* Raw source phase, no demeaning. */
 assert(!r2_time_source_read((struct r2_capture){current_capture,2,R2_CAPTURE_RADIO},&ns,&generation));
 ticks+=1500000;r2_time_precision_snapshot(&p);assert(!p.fit_valid&&!p.rate_valid);r2_time_source_pps_snapshot(&causal);assert(!causal.valid);
 witness_enabled=true;r2_time_service();assert(witness_drains==1);
 rc_selected=true;r2_time_service();assert(witness_drains==1);
 ble_requested=false;r2_time_service();assert(witness_drains==2);
 witness_enabled=false;r2_time_service();assert(witness_drains==2);
 qualified_hold();
 puts("time owner IRQ-after-poll accepted; genuinely stale edge still refused");
 return 0;
}
