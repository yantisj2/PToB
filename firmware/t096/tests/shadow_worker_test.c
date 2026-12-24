#include "rc_shadow.h"
#include "capture.h"
#include "radio_precision.h"
#include "rc_direct_calibration.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
struct k_spinlock {int held;};typedef int k_spinlock_key_t;
static void (*unlock_hook)(void);
static int k_spin_lock(struct k_spinlock *s){assert(!s->held);s->held=1;return 0;}
static void k_spin_unlock(struct k_spinlock *s,int key){assert(s->held);s->held=0;if(unlock_hook){void(*hook)(void)=unlock_hook;unlock_hook=NULL;hook();}}
static uint64_t now_tick,now_us;
static uint64_t k_uptime_ticks(void){return now_us;}
static uint64_t k_ticks_to_us_floor64(uint64_t ticks){return ticks;}
bool r2_capture_now(struct r2_capture *c){*c=(struct r2_capture){now_tick,1,R2_CAPTURE_NOW};return true;}
#define R2_SHADOW_TEST_BOTH 1
typedef int atomic_t;
static int atomic_get(atomic_t *v){return *v;}
static int atomic_set(atomic_t *v,int n){int old=*v;*v=n;return old;}
#ifndef R2_SHADOW_IMPLEMENTATION
#define R2_SHADOW_IMPLEMENTATION "../src/rc_shadow.c"
#endif
#include R2_SHADOW_IMPLEMENTATION
static unsigned competing_drains;
static void competing_drain(void){++competing_drains;r2_shadow_poll_normal();}
int main(void){
 struct r2_radio_precision owner={.scope={.boot=9,.source_epoch=3,.root_identity=1,.until_us=3000000,.follower=true},.servo={.output={16000000,1000000100-RC_DIRECT_PPS_CORRECTION_NS,0,0,true}}};
 r2_servo_map_t delivered;assert(r2_radio_precision_map(&owner,&delivered)&&delivered.anchor-owner.servo.output.anchor==RC_DIRECT_PPS_CORRECTION_NS);
 struct rc_shadow_map m={.normal=true,.normal_map=delivered,.normal_until=40000000,
  .map={.effective=16000000,.generation=1},.lo=16001000,.epoch=1,.root=1,.root_boot=9,.parent=1,.parent_boot=9,.root_epoch=3,.utc_offset=1000000000000LL};
 now_tick=16002000;now_us=1000;r2_shadow_normal_map(&m);
#ifdef R2_T096_TIMING_TRIAL
 struct rc_ble_observation obs;
 struct r2_capture hdr={32000000,1,R2_CAPTURE_LORA};
 r2_shadow_ble_at_header(hdr,&obs);
 assert(obs.utc_ns==UINT64_C(1002000000100)&&obs.root==1&&obs.boot==9&&obs.epoch==3&&obs.age_us==1000000);
 hdr.tick=m.normal_until;r2_shadow_ble_at_header(hdr,&obs);assert(!obs.utc_ns);
 hdr.tick=now_tick;r2_shadow_ble_at_header(hdr,&obs);assert(!obs.utc_ns);
 hdr.tick=32000000;hdr.epoch=2;r2_shadow_ble_at_header(hdr,&obs);assert(!obs.utc_ns);
 hdr.epoch=1;hdr.kind=R2_CAPTURE_PPS;r2_shadow_ble_at_header(hdr,&obs);assert(!obs.utc_ns);
 hdr.kind=R2_CAPTURE_LORA;
 history.map[0].lora=true;r2_shadow_ble_at_header(hdr,&obs);assert(!obs.utc_ns);history.map[0].lora=false;
 history.map[0].local_hold=true;r2_shadow_ble_at_header(hdr,&obs);assert(!obs.utc_ns);history.map[0].local_hold=false;
#endif
 struct r2_capture e={32000000,1,R2_CAPTURE_PPS};r2_shadow_edge(e,1000);r2_shadow_poll();
 struct r2_clock c={.view={.fix_active=true,.pps_present=true,.association=R2_ASSOC_UNKNOWN}};r2_shadow_reference(e,&c);
 struct rc_shadow_record r;struct rc_shadow_status st;now_us=800999;assert(!r2_shadow_read(0,&r,&st));
 now_us=801000;assert(r2_shadow_read(0,&r,&st)&&r.valid&&r.phase_ns==100&&r.reference_seen&&r.reference_fix&&r.reference_pps&&r.map.normal);
 assert(r.utc_ns==1002000000100LL);
 /* A later map cannot improve an already frozen physical edge. */
 m.normal_map.anchor+=500;m.lo=32001000;now_tick=32002000;r2_shadow_normal_map(&m);assert(r2_shadow_read(0,&r,&st)&&r.phase_ns==100);
 e.tick=40000000;r2_shadow_edge(e,1000);r2_shadow_poll();assert(r2_shadow_read(1,&r,&st)&&!r.valid&&r.reason==RC_SHADOW_EXPIRED);
 r2_shadow_normal_withdraw();assert(history.count==0);
 owner.scope.follower=false;owner.scope.gm=true;assert(!r2_radio_precision_map(&owner,&delivered));
 struct rc5_clock rc={.head=1,.count=1,.map={{.effective=24001000,.anchor_tick=24000000,.anchor_ns=1500000123,.generation=2,.continuous=true}}};
 struct rc5_state path={.routes={.count=2,.node={{.id=1},{.id=2,.parent=0}}},.self=1,.parent_boot=9,.root_boot=9,.root_epoch=3,.parent_epoch=1,.reference={.origin={.root=1,.expires=4000000000,.utc_offset=1000000000000LL}}};
 now_tick=24002000;r2_shadow_map(&rc,&path,24001000,1);e.tick=32000001;r2_shadow_edge(e,1000);r2_shadow_poll();assert(r2_shadow_read(2,&r,&st)&&r.valid&&r.phase_ns>=185&&r.phase_ns<=186&&!r.map.normal);
#ifdef R2_T096_TIMING_TRIAL
 hdr.tick=32000001;r2_shadow_ble_at_header(hdr,&obs);
 assert(obs.kind==2&&obs.utc_ns==(uint64_t)r.utc_ns&&obs.reason==RC_SHADOW_OK);
 struct rc_shadow_map *field=&history.map[(history.head+RC_SHADOW_HISTORY-1)%RC_SHADOW_HISTORY];
 field->normal=field->local_hold=true;field->normal_until=60000000;
 r2_shadow_ble_at_header(hdr,&obs);assert(obs.kind==3&&obs.utc_ns==(uint64_t)r.utc_ns);
 hdr.tick=32001000;r2_shadow_ble_at_header(hdr,&obs);assert(!obs.utc_ns&&obs.reason==RC_SHADOW_EXPIRED);
 hdr.tick=32000001;field->source_expires=2000000000;
 r2_shadow_ble_at_header(hdr,&obs);assert(!obs.utc_ns&&obs.reason==RC_SHADOW_EXPIRED);
 field->normal=field->local_hold=false;field->field_hold_ticks=0;
#endif
 e.tick=24001000;r2_shadow_edge(e,1000);r2_shadow_poll();assert(r2_shadow_read(3,&r,&st)&&r.reason==RC_SHADOW_ACTIVATION_RACE);
 r2_shadow_serving(true);assert(!r2_shadow_enabled());r2_shadow_enable(true);assert(!r2_shadow_enabled());
 unsigned old_edges=stats.edges;e.tick+=16000000;r2_shadow_edge(e,1000);r2_shadow_poll();assert(stats.edges==old_edges&&!qcount&&!history.count);
 r2_shadow_serving(false);assert(r2_shadow_enabled());r2_shadow_enable(false);assert(!r2_shadow_enabled());
 /* LoRa completion bias is observed, never fitted from these PPS inputs.
  * A later RTT correction cannot improve the preceding queued PPS edge. */
 r2_shadow_enable(true);uint32_t cursor=stats.edges;
 m=(struct rc_shadow_map){.normal=true,.lora=true,.normal_map={16000000,998360000,0,0,true},
  .normal_until=80000000,.map={.effective=16000000,.generation=8},.lo=16001000,.epoch=1,.root=1,.root_boot=9};
 now_tick=16002000;r2_shadow_normal_map(&m);e=(struct r2_capture){32000000,1,R2_CAPTURE_PPS};r2_shadow_edge(e,1000);
 m.lo=32001000;now_tick=32002000;m.normal_map.anchor+=1640000;m.lora_delay_ns=1640000;r2_shadow_normal_map(&m);
 r2_shadow_poll_normal();assert(r2_shadow_read(cursor,&r,&st)&&r.valid&&r.phase_ns==-1640000&&r.map.lora&&!r.map.lora_delay_ns);cursor=r.sequence;
 e.tick=48000000;r2_shadow_edge(e,1000);r2_shadow_poll_normal();assert(r2_shadow_read(cursor,&r,&st)&&r.valid&&!r.phase_ns&&r.map.lora_delay_ns==1640000);cursor=r.sequence;
 r2_shadow_normal_withdraw();assert(history.count==2); /* BLE withdrawal preserves LoRa. */
 m.lora=false;m.lo=48001000;now_tick=48002000;r2_shadow_normal_map(&m);r2_shadow_lora_withdraw();assert(history.count==3&&!history.map[(history.head+RC_SHADOW_HISTORY-1)%RC_SHADOW_HISTORY].lora);
 r2_shadow_normal_withdraw();assert(!history.count);
 m.lora=true;m.lo=16001000;m.lora_delay_ns=0;m.normal_map.rate=75000;now_tick=16002000;r2_shadow_normal_map(&m);
 e.tick=32000000;r2_shadow_edge(e,1000);r2_shadow_poll_normal();assert(r2_shadow_read(cursor,&r,&st)&&r.valid&&r.phase_ns==75000);cursor=r.sequence;
 m.normal_map.rate=100001;m.lo=32001000;now_tick=32002000;r2_shadow_normal_map(&m);e.tick=48000000;r2_shadow_edge(e,1000);r2_shadow_poll_normal();
 assert(r2_shadow_read(cursor,&r,&st)&&!r.valid&&r.reason==RC_SHADOW_ARITHMETIC);
 r2_shadow_lora_withdraw();assert(!history.count);
#ifdef R2_LORA_PASSIVE_SLOW
 cursor=r.sequence;
 m=(struct rc_shadow_map){.normal=true,.lora=true,.normal_map={16000000,1000000000,0,0,true},
  .normal_until=16000000+LP_HOLD_US*16,.map={.effective=16000000,.generation=9},.lo=16001000,.epoch=1,.root=1,.root_boot=9};
 now_tick=16002000;r2_shadow_normal_map(&m);
 for(unsigned i=0;i<4;i++){
  const uint64_t age[]={20000000,61000000,LP_HOLD_US-1,LP_HOLD_US};
  e.tick=16000000+age[i]*16;r2_shadow_edge(e,1000);r2_shadow_poll_normal();
  assert(r2_shadow_read(cursor,&r,&st));cursor=r.sequence;
  assert(i<3?r.valid:!r.valid&&r.reason==RC_SHADOW_EXPIRED);
 }
#endif
 r2_shadow_enable(true);r2_shadow_normal_withdraw();r2_shadow_lora_withdraw();cursor=r.sequence;
 m=(struct rc_shadow_map){.normal=true,.local_hold=true,.normal_map={.valid=true},
  .map={.effective=16000000,.anchor_tick=16000000,.anchor_ns=1000000100,.generation=10},
  .normal_until=121*R2_CAPTURE_HZ,.lo=16001000,.epoch=1,.root=1,.root_boot=9,.source_expires=1};
 now_tick=16002000;r2_shadow_normal_map(&m);
 e.tick=61*R2_CAPTURE_HZ;r2_shadow_edge(e,1000);r2_shadow_poll_normal();
 assert(r2_shadow_read(cursor,&r,&st)&&r.valid&&r.map.local_hold&&r.phase_ns==100&&!r.pll);cursor=r.sequence;
 e.tick=121*R2_CAPTURE_HZ;r2_shadow_edge(e,1000);r2_shadow_poll_normal();
 assert(r2_shadow_read(cursor,&r,&st)&&!r.valid&&r.reason==RC_SHADOW_EXPIRED);
 /* The UI may leave its measurement page while a console capture is active.
  * Each owner clears only its own request; serving still excludes both. */
 r2_shadow_enable(false);assert(!r2_shadow_enabled());
 r2_shadow_manual(true);uint32_t previous_sequence=stats.edges;
 /* Empty-map physical edges must be observable while BLE is parked. */
 for(unsigned i=0;i<RC_SHADOW_QUEUE;i++){e.tick+=16000000;r2_shadow_edge(e,1000);}
 unlock_hook=competing_drain;r2_shadow_poll_normal();assert(competing_drains==1&&!polling&&!qcount);
 for(unsigned i=0;i<RC_SHADOW_QUEUE;i++){
  assert(r2_shadow_read(previous_sequence,&r,&st)&&r.sequence==previous_sequence+1&&!r.valid&&r.reason==RC_SHADOW_NO_MAP);
  previous_sequence=r.sequence;
 }
 r2_shadow_manual(false);assert(!r2_shadow_enabled());
 r2_shadow_manual(true);assert(r2_shadow_enabled());
 r2_shadow_enable(false);assert(r2_shadow_enabled());
 r2_shadow_read(UINT32_MAX,&r,&st);assert(st.enabled&&st.request_mask==2);
 r2_shadow_serving(true);assert(!r2_shadow_enabled());
 r2_shadow_enable(true);r2_shadow_read(UINT32_MAX,&r,&st);assert(!st.enabled&&st.request_mask==3);
 r2_shadow_manual(false);assert(!r2_shadow_enabled());
 r2_shadow_serving(false);assert(r2_shadow_enabled());
 r2_shadow_enable(false);assert(!r2_shadow_enabled());
 /* Pending entries retain every bit without carrying a completed map.
  * Bad captures/negative arrival remain raw evidence, not invented samples. */
 r2_shadow_manual(true);
 struct r2_clock before=c;
 const int64_t arrivals[]={INT64_MIN,-1,0,INT64_MAX};
 for(unsigned i=0;i<4;i++){
  struct r2_capture wide={UINT64_C(0xfedcba9876543200)+i,
   UINT64_C(0x8123456789abcdef),R2_CAPTURE_NOW};
  r2_shadow_edge(wide,arrivals[i]);r2_shadow_poll_normal();
  const struct rc_shadow_record *q=&records[(rhead+RC_SHADOW_RECORDS-1)%RC_SHADOW_RECORDS];
  assert(q->edge.tick==wide.tick&&q->edge.epoch==wide.epoch&&q->edge.kind==wide.kind);
  assert(q->arrival_us==arrivals[i]&&q->reason==RC_SHADOW_BAD_CAPTURE&&!q->valid);
  assert(!q->map.root&&!q->relay_ns&&!q->utc_ns&&!q->phase_ns&&!q->reference_seen);
 }
 assert(!memcmp(&before,&c,sizeof c));
 /* Preserve all eight pending slots, one counted overflow, then FIFO gaps. */
 cursor=stats.edges;uint32_t drops=stats.drops;
 for(unsigned i=0;i<RC_SHADOW_QUEUE+1;i++){
  e=(struct r2_capture){UINT64_C(0x1234567800000000)+i,UINT64_C(0x2345678900000000),R2_CAPTURE_PPS};
  r2_shadow_edge(e,1000);
 }
 assert(qcount==RC_SHADOW_QUEUE&&stats.drops==drops+1);
 r2_shadow_edge(e,1000);assert(stats.drops==drops+1); /* duplicate, not a second loss */
 r2_shadow_poll_normal();assert(!qcount);
 now_us=800999;assert(!r2_shadow_read(cursor,&r,&st));
 now_us=801000;
 for(unsigned i=0;i<RC_SHADOW_QUEUE;i++){
  assert(r2_shadow_read(cursor,&r,&st));cursor=r.sequence;
  assert(r.edge.tick==UINT64_C(0x1234567800000000)+i&&r.edge.epoch==UINT64_C(0x2345678900000000));
  assert(!r.valid&&r.reason==RC_SHADOW_NO_MAP);
 }
 /* Matching late references update reads; epoch mismatch never associates. */
 c.last_rmc_utc=INT64_MIN;c.last_rmc=INT64_MAX;r2_shadow_reference(r.edge,&c);
 assert(r2_shadow_read(cursor-1,&r,&st)&&r.reference_seen&&r.rmc_utc_us==INT64_MIN&&r.rmc_at_us==INT64_MAX);
 c.last_rmc_utc=123;r2_shadow_reference(r.edge,&c);
 assert(r2_shadow_read(cursor-1,&r,&st)&&r.rmc_utc_us==123);
 struct r2_capture other=r.edge;other.epoch^=UINT64_C(1)<<63;c.last_rmc_utc=456;r2_shadow_reference(other,&c);
 assert(r2_shadow_read(cursor-1,&r,&st)&&r.rmc_utc_us==123);
#ifdef R2_T096_TIMING_TRIAL
 /* Exercise a complete delayed USB read window, with later metadata and
  * a distinct hold flag. Overwriting a slot cannot rebind an older epoch. */
 struct r2_capture first_ref={UINT64_C(0x3456000000000000),17,R2_CAPTURE_PPS};
 uint32_t floor=stats.edges;
 for(unsigned i=0;i<RC_SHADOW_RECORDS;i++){
  struct r2_capture a=first_ref;a.tick+=(uint64_t)i*16000000;
  r2_shadow_edge(a,1000);r2_shadow_poll_normal();
  c.view.state=i?R2_TIME_SYNCED:R2_TIME_PPS_HOLD;
  c.last_rmc_utc=500+i;r2_shadow_reference(a,&c);
 }
 for(unsigned i=0;i<RC_SHADOW_RECORDS;i++){
  assert(r2_shadow_read(floor+i,&r,&st)&&r.sequence==floor+i+1);
  assert(r.reference_seen&&r.rmc_utc_us==500+i&&r.reference_hold==(i==0));
 }
 first_ref.epoch++;
 r2_shadow_reference(first_ref,&c);
 assert(r2_shadow_read(floor,&r,&st)&&!r.reference_seen);
#endif
 /* Long-running counters retain their original saturating behavior. */
 stats.edges=UINT32_MAX-1;stats.drops=UINT32_MAX;
 for(unsigned i=0;i<RC_SHADOW_QUEUE+1;i++){e.tick+=16000000;r2_shadow_edge(e,1000);}
 assert(stats.edges==UINT32_MAX&&stats.drops==UINT32_MAX&&qcount==RC_SHADOW_QUEUE);
 r2_shadow_poll_normal();r2_shadow_manual(false);
 puts("PASS immutable normal/RC/LoRa/local-HOLD PPS maps, independent expiry, metadata deferral and no witness feedback");
}
