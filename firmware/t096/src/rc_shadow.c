/* SPDX-License-Identifier: Apache-2.0 */
#include "rc_shadow.h"
#include "capture.h"
#include "holdover.h"
#ifdef R2_LORA_PASSIVE_SLOW
#include "../protocol/lora_passive_schedule.h"
#endif
#ifdef R2_PC_PROFILE
#include "pc_experiment.h"
#endif
#include <zephyr/kernel.h>
#include <limits.h>
#include <zephyr/sys/atomic.h>
static struct k_spinlock lock;
static struct rc_shadow_history history;
/* The GPIO IRQ queues only capture evidence. Projection and zero/default
 * record construction belong to the draining owner, outside the IRQ copy.
 * Flatten capture's padding; preserve all tick/epoch/arrival/kind bits. */
struct shadow_pending {
 uint64_t tick,epoch;int64_t arrival_us;uint32_t sequence;enum r2_capture_kind kind;
};
_Static_assert(sizeof(struct shadow_pending)==32,"Lossless bounded PPS queue entry");
static struct shadow_pending queue[RC_SHADOW_QUEUE];
static struct rc_shadow_record records[RC_SHADOW_RECORDS];
static unsigned qhead,qtail,qcount,rhead,rcount;
/* Main owns NORMAL-only drain when BLE is parked. A mode transition may
 * overlap the old RC caller; serialize the complete bounded pop/evaluate/push
 * operation so immutable PPS records retain their FIFO order. */
static bool polling;
#if defined(R2_BOUNDARY_FIELD) || defined(R2_SHADOW_TEST_BOTH)
static atomic_t requested=1;
static struct rc_shadow_status stats={.enabled=true,.request_mask=1};
#else
/* Normal clocks collect only during an explicitly started UI session. */
static atomic_t requested;
static struct rc_shadow_status stats;
#endif
static atomic_t serving;
static uint64_t last_edge,last_epoch;
/* Delayed USB readers must retain the reference as long as the evaluated
 * observation. Keep the independent IRQ queue and its overflow policy. */
#ifdef R2_T096_TIMING_TRIAL
#define REFERENCE_SLOTS RC_SHADOW_RECORDS
#else
#define REFERENCE_SLOTS RC_SHADOW_QUEUE
#endif
static struct {struct r2_capture edge;int64_t utc,at;uint32_t association,reason;bool fix,pps;
#if defined(R2_HT1) || defined(R2_T096_TIMING_TRIAL)
 bool hold;
#endif
} refs[REFERENCE_SLOTS];
static unsigned ref_head,ref_count;
static void sat(uint32_t *v){if(*v<UINT32_MAX)++*v;}
void r2_shadow_normal_map(const struct rc_shadow_map *map){
 if(!map||!map->normal||!map->normal_map.valid||!map->epoch||!map->root||!map->root_boot||map->normal_until<=map->lo)return;
 struct rc_shadow_map m=*map;struct r2_capture now;
 k_spinlock_key_t key=k_spin_lock(&lock);
 if(stats.enabled&&r2_capture_now(&now)&&now.epoch==m.epoch&&now.tick>=m.lo&&now.tick<m.normal_until){
  m.active=now.tick;history.map[history.head]=m;history.head=(history.head+1)%RC_SHADOW_HISTORY;
  if(history.count<RC_SHADOW_HISTORY)++history.count;
 }
 k_spin_unlock(&lock,key);
}
#ifdef R2_T096_TIMING_TRIAL
/* The LoRa worker calls this only after the hardware has latched HeaderValid.
 * Use the map already active then, never the one acquired after the packet.
 * Release the shadow lock before doing any clock projection arithmetic. */
void r2_shadow_ble_at_header(struct r2_capture edge,struct rc_ble_observation *out){
 *out=(struct rc_ble_observation){0};
 if(edge.kind!=R2_CAPTURE_LORA||!edge.tick)return;
 struct rc_shadow_map m;
 k_spinlock_key_t key=k_spin_lock(&lock);
 out->reason=stats.enabled?rc_shadow_lookup(&history,edge,&m):RC_SHADOW_NO_MAP;
 k_spin_unlock(&lock,key);
 if(out->reason!=RC_SHADOW_OK)return;
 out->reason=RC_SHADOW_ARITHMETIC;
 if(m.lora||!m.root||!m.root_boot)return;
 int64_t ns;
 uint64_t origin=m.normal_map.delivery;
 if(m.normal&&!m.local_hold){
  out->kind=1;
  if(!r2_servo_mapped(&m.normal_map,edge.tick,&ns)||ns<0)return;
 }else{
  /* RC receivers publish either the boundary map or the BLE hold model.
   * Never count a coasting clock as a fresh BLE reference. */
  out->kind=m.local_hold?3:2;
  origin=m.map.effective;
  uint64_t value,elapsed;
  if(!m.map.generation||!rc5_map_project(&m.map,edge.tick,&value,&elapsed)||value>INT64_MAX)return;
  if(edge.tick-origin>=RC_SHADOW_HOLD_TICKS||value<m.issued||value>=m.source_expires){
   out->reason=RC_SHADOW_EXPIRED;return;
  }
  ns=(int64_t)value;
 }
 if((m.utc_offset>0&&ns>INT64_MAX-m.utc_offset)||
    (m.utc_offset<0&&ns<INT64_MIN-m.utc_offset))return;
 ns+=m.utc_offset;
 uint64_t age=(edge.tick-origin)/16;
 if(ns<=0||age>UINT32_MAX)return;
 out->utc_ns=(uint64_t)ns;out->root=m.root;out->boot=m.root_boot;
 out->epoch=m.root_epoch;out->train=m.train;out->age_us=(uint32_t)age;out->reason=RC_SHADOW_OK;
}
#endif
static void withdraw_input(bool lora){
 /* At most16 flag stores; do not copy/compact200B maps with IRQs masked. */
 k_spinlock_key_t key=k_spin_lock(&lock);unsigned live=0;
 for(unsigned i=0;i<history.count;i++){
  struct rc_shadow_map *m=&history.map[(history.head+RC_SHADOW_HISTORY-1-i)%RC_SHADOW_HISTORY];
  if(m->lora==lora)m->retired=true;
  if(!m->retired)++live;
 }
 if(!live)history.count=history.head=0;
 k_spin_unlock(&lock,key);
}
void r2_shadow_normal_withdraw(void){withdraw_input(false);}
void r2_shadow_lora_withdraw(void){
 withdraw_input(true);
}
void r2_shadow_map(const struct rc5_clock *c,const struct rc5_state *s,uint64_t lo,uint64_t epoch){
 if(!c->count||!epoch)return;
 k_spinlock_key_t key=k_spin_lock(&lock);
 if(!stats.enabled){k_spin_unlock(&lock,key);return;}
 struct rc_shadow_map m={.map=c->map[(c->head+3)%4],.lo=lo,.epoch=epoch,.field_hold_ticks=c->hold_ticks,
  .parent=s->routes.node[s->routes.node[s->self].parent].id,.parent_boot=s->parent_boot,
  .root=s->reference.origin.root,.root_boot=s->root_boot,.root_epoch=s->root_epoch,
  .parent_epoch=s->parent_epoch,.train=s->parent_train,.accepted=s->accepted,
  .issued=s->reference.origin.issued,.source_expires=s->reference.origin.expires,.utc_offset=s->reference.origin.utc_offset};
 struct r2_capture now;
 if(r2_capture_now(&now)&&now.epoch==epoch&&now.tick>=lo){
  m.active=now.tick;
#ifdef R2_PC_PROFILE
  r2_pc_offer(&m);
#endif
  history.map[history.head]=m;history.head=(history.head+1)%RC_SHADOW_HISTORY;
  if(history.count<RC_SHADOW_HISTORY)++history.count;
 }
 k_spin_unlock(&lock,key);
}
bool r2_shadow_enabled(void){return atomic_get(&requested)&&!atomic_get(&serving);}
void r2_shadow_edge(struct r2_capture edge,int64_t arrival){
 if(!r2_shadow_enabled())return;
 k_spinlock_key_t key=k_spin_lock(&lock);
 if(!stats.enabled){sat(&stats.disabled);k_spin_unlock(&lock,key);return;}
 if(edge.epoch==last_epoch&&edge.tick==last_edge){sat(&stats.duplicates);k_spin_unlock(&lock,key);return;}
 last_epoch=edge.epoch;last_edge=edge.tick;sat(&stats.edges);
 if(qcount==RC_SHADOW_QUEUE)sat(&stats.drops);
 else {queue[qhead]=(struct shadow_pending){.tick=edge.tick,.epoch=edge.epoch,.kind=edge.kind,.arrival_us=arrival,.sequence=stats.edges};qhead=(qhead+1)%RC_SHADOW_QUEUE;++qcount;}
 k_spin_unlock(&lock,key);
}
#if defined(R2_BOUNDARY_FIELD) || defined(R2_SHADOW_FIELD_MAP) || defined(R2_SHADOW_TEST_BOTH)
static void __attribute__((noinline)) shadow_field_evaluate(struct rc_shadow_record *r){
#ifdef R2_PC_PROFILE
   if(r->map.experimental){
    uint64_t ns,elapsed;
    if(!rc5_map_project(&r->map.map,r->edge.tick,&ns,&elapsed)||ns>INT64_MAX){r->reason=RC_SHADOW_ARITHMETIC;return;}
    r->valid=true;r->relay_ns=ns;
    uint64_t fraction=ns%1000000000;r->phase_ns=fraction>=500000000?(int64_t)fraction-1000000000:(int64_t)fraction;
    /* Relative phase only. No fresh UTC/source permission is asserted. */
    return;
   }
#endif
   /* This RC-only frame must never exist on the normal main-thread path. */
   struct rc5_clock c={.map={r->map.map},.count=1,.head=1,.hold_ticks=0, /* rc_shadow_select checked the frozen map deadline. */
    .root_boot=r->map.root_boot,.root_epoch=r->map.root_epoch,.parent_boot=r->map.parent_boot,.parent_epoch=r->map.parent_epoch};
   struct rc5_state s={.bound=true,.root_boot=c.root_boot,.root_epoch=c.root_epoch,.parent_boot=c.parent_boot,.parent_epoch=c.parent_epoch};
   struct rc5_stamp stamp;
   if(rc5_clock_capture(&c,&s,r->edge.tick,&stamp)&&stamp.ns<=INT64_MAX){
    if(!r->map.source_expires||stamp.ns>=r->map.source_expires){r->reason=RC_SHADOW_EXPIRED;return;}
    r->valid=true;r->relay_ns=stamp.ns;r->pll=stamp.pll_tracking;
    uint64_t fraction=stamp.ns%1000000000;r->phase_ns=fraction>=500000000?(int64_t)fraction-1000000000:(int64_t)fraction;
    int64_t ns=(int64_t)stamp.ns,offset=r->map.utc_offset;
    if((offset>0&&ns>INT64_MAX-offset)||(offset<0&&ns<INT64_MIN-offset)){r->valid=false;r->reason=RC_SHADOW_ARITHMETIC;}
    else r->utc_ns=ns+offset;
   }else r->reason=RC_SHADOW_ARITHMETIC;
}
#endif
static void shadow_poll(bool allow_field){
 (void)allow_field;
 if(!r2_shadow_enabled())return;
 k_spinlock_key_t poll_key=k_spin_lock(&lock);
 if(polling){k_spin_unlock(&lock,poll_key);return;}
 polling=true;k_spin_unlock(&lock,poll_key);
 for(unsigned i=0;i<RC_SHADOW_QUEUE;i++){
  struct rc_shadow_record r={.association=R2_ASSOC_UNKNOWN};bool have=false;
  k_spinlock_key_t key=k_spin_lock(&lock);
  if(qcount){
   const struct shadow_pending *p=&queue[qtail];
   r.edge=(struct r2_capture){p->tick,p->epoch,p->kind};r.arrival_us=p->arrival_us;r.sequence=p->sequence;
   qtail=(qtail+1)%RC_SHADOW_QUEUE;--qcount;r.reason=rc_shadow_select(&history,r.edge,&r.map);have=true;
  }
  k_spin_unlock(&lock,key);if(!have)break;
#ifdef R2_PC_PROFILE
  if(r2_pc_witness_map(r.edge,&r.map))r.reason=RC_SHADOW_OK;
#endif
  if(r.reason==RC_SHADOW_OK){
   if(r.map.normal){
    int64_t ns=0;
    bool projected;
    if(r.map.local_hold){
     uint64_t value,elapsed;
     projected=rc5_map_project(&r.map.map,r.edge.tick,&value,&elapsed)&&value<=INT64_MAX;
     if(projected)ns=(int64_t)value;
    }else if(r.map.lora){
     /* Match the delivered LoRa watch's affine formula, including its100ppm
      * rate domain. No normal BLE servo/slew or GNSS fit is substituted. */
     uint64_t ticks=r.edge.tick>=r.map.normal_map.delivery?r.edge.tick-r.map.normal_map.delivery:UINT64_MAX;
     projected=ticks<=
#ifdef R2_LORA_PASSIVE_SLOW
      LP_HOLD_US*16&&
#else
      UINT64_C(320000000)&&
#endif
      r.map.normal_map.valid&&r.map.normal_map.anchor>=0&&
      r.map.normal_map.rate>=-100000&&r.map.normal_map.rate<=100000;
     if(projected){uint64_t value;
      projected=r2_hold_lora_project(r.edge.tick,r.map.normal_map.delivery,(uint64_t)r.map.normal_map.anchor,
       r.map.normal_map.rate,r.map.map.phase_ns,&value)&&value<=INT64_MAX;
      if(projected)ns=(int64_t)value;}
    }else projected=r2_servo_mapped(&r.map.normal_map,r.edge.tick,&ns);
    if(projected&&ns>=0){
     r.valid=true;r.relay_ns=(uint64_t)ns;uint64_t fraction=r.relay_ns%1000000000;
     r.phase_ns=fraction>=500000000?(int64_t)fraction-1000000000:(int64_t)fraction;
     if((r.map.utc_offset>0&&ns>INT64_MAX-r.map.utc_offset)||(r.map.utc_offset<0&&ns<INT64_MIN-r.map.utc_offset)){r.valid=false;r.reason=RC_SHADOW_ARITHMETIC;}
     else r.utc_ns=ns+r.map.utc_offset;
    }else r.reason=RC_SHADOW_ARITHMETIC;
   }else{
#if defined(R2_BOUNDARY_FIELD) || defined(R2_SHADOW_FIELD_MAP) || defined(R2_SHADOW_TEST_BOTH)
   if(allow_field)shadow_field_evaluate(&r);else r.reason=RC_SHADOW_ARITHMETIC;
#else
   r.reason=RC_SHADOW_ARITHMETIC;
#endif
   }
  }
  key=k_spin_lock(&lock);
  if(rcount==RC_SHADOW_RECORDS)sat(&stats.overwritten);else ++rcount;
  records[rhead]=r;rhead=(rhead+1)%RC_SHADOW_RECORDS;
  k_spin_unlock(&lock,key);
 }
 poll_key=k_spin_lock(&lock);polling=false;k_spin_unlock(&lock,poll_key);
}
void r2_shadow_poll(void){shadow_poll(true);}
void r2_shadow_poll_normal(void){shadow_poll(false);}
void r2_shadow_reference(struct r2_capture edge,const struct r2_clock *c){
 /* Later receiver metadata is linked to the original edge; it never changes
  * the frozen evaluated relay clock or enters its estimator. */
 k_spinlock_key_t key=k_spin_lock(&lock);if(!stats.enabled){k_spin_unlock(&lock,key);return;}unsigned at=REFERENCE_SLOTS;
 for(unsigned i=0;i<ref_count;i++){unsigned q=(ref_head+REFERENCE_SLOTS-1-i)%REFERENCE_SLOTS;
  if(refs[q].edge.epoch==edge.epoch&&refs[q].edge.tick==edge.tick){at=q;break;}}
 if(at==REFERENCE_SLOTS){at=ref_head;ref_head=(ref_head+1)%REFERENCE_SLOTS;if(ref_count<REFERENCE_SLOTS)++ref_count;}
 refs[at].edge=edge;refs[at].utc=c->last_rmc_utc;refs[at].at=c->last_rmc;
 refs[at].association=c->view.association;refs[at].reason=c->view.reason;refs[at].fix=c->view.fix_active;refs[at].pps=c->view.pps_present;
#if defined(R2_HT1) || defined(R2_T096_TIMING_TRIAL)
 refs[at].hold=c->view.state==R2_TIME_PPS_HOLD;
#endif
 k_spin_unlock(&lock,key);
}
static void disabled_clear(void){history.count=history.head=0;qcount=qhead=qtail=0;ref_count=ref_head=0;}
static void shadow_request(bool enabled,unsigned bit){
#ifdef R2_PC_PROFILE
 /* PC evidence collection is independent of UI pages and screensaver state. */
 if(bit==1)enabled=true;
#endif
 k_spinlock_key_t key=k_spin_lock(&lock);unsigned mask=(unsigned)atomic_get(&requested);
 mask=enabled?(mask|bit):(mask&~bit);atomic_set(&requested,(int)mask);stats.request_mask=(uint8_t)mask;
 stats.enabled=mask&&!atomic_get(&serving);if(!stats.enabled)disabled_clear();k_spin_unlock(&lock,key);
}
void r2_shadow_enable(bool enabled){shadow_request(enabled,1);}
void r2_shadow_manual(bool enabled){shadow_request(enabled,2);}
void r2_shadow_serving(bool gm){
 if((bool)atomic_get(&serving)==gm)return;
 k_spinlock_key_t key=k_spin_lock(&lock);atomic_set(&serving,gm);
 stats.enabled=atomic_get(&requested)&&!gm;if(!stats.enabled)disabled_clear();k_spin_unlock(&lock,key);
}
bool r2_shadow_read(uint32_t after,struct rc_shadow_record *r,struct rc_shadow_status *out){
 struct r2_capture now={0};(void)r2_capture_now(&now);
 bool found=false;k_spinlock_key_t key=k_spin_lock(&lock);*out=stats;out->now_tick=now.tick;out->epoch=now.epoch;
 for(unsigned i=0;i<rcount;i++){const struct rc_shadow_record *q=&records[(rhead+RC_SHADOW_RECORDS-rcount+i)%RC_SHADOW_RECORDS];if(q->sequence>after){
   uint64_t now_us=k_ticks_to_us_floor64(k_uptime_ticks());
   if(q->arrival_us<0||now_us<(uint64_t)q->arrival_us||now_us-(uint64_t)q->arrival_us<800000)break;
   *r=*q;
   for(unsigned j=0;j<ref_count;j++){unsigned k=(ref_head+REFERENCE_SLOTS-1-j)%REFERENCE_SLOTS;
    if(refs[k].edge.epoch==r->edge.epoch&&refs[k].edge.tick==r->edge.tick){r->association=refs[k].association;r->reference_reason=refs[k].reason;r->reference_seen=true;
     r->reference_fix=refs[k].fix;r->reference_pps=refs[k].pps;r->rmc_utc_us=refs[k].utc;r->rmc_at_us=refs[k].at;
#if defined(R2_HT1) || defined(R2_T096_TIMING_TRIAL)
     r->reference_hold=refs[k].hold;
#endif
     break;}}
   found=true;break;}}
 k_spin_unlock(&lock,key);return found;
}
