/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Jonathan Yantis. Actual relay admission refusal body. */
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include "rc_dynamic.h"
#include "rc_admission_policy.h"
#ifdef R2_HT1
#include "rc_display_coarse.h"
#endif
#include "link_quality.h"
#include "timing_events.h"
#include "rc_stream_quality.h"
static struct rc_stream_history stream_history;
static struct rc_stream_sample stream_sample;
static struct rc7_receiver receiver;
static struct rc7_path upstream_path;
#define timing receiver.clock
static struct rc5_routes routes;
static struct r2_link_quality delivery;
static struct rc7_control lt_request;
static uint64_t self_identity=99,local_boot=88,lt_next,lt_deadline,lt_renew_at,
  lt_request_at,lt_budget_until,last_context_progress,deferred,deferral_at;
static uint64_t now=UINT64_C(16000000);
static uint64_t mono_us(void){return now/16+UINT64_C(30000000);}
#ifdef R2_TZ_WIRE
static struct r2_tz_lease coarse_tz;
static uint64_t coarse_tz_sequence;
#endif
static uint64_t parent_count0_at;
static uint32_t lt_sequence;
static uint8_t parent_min_hop;
static unsigned parent_index,node,lt_phase,lt_rejects,lt_bindings,lt_attempts,
  stops,pending,admissions;
static bool parent_known=true,faulted;
enum {LT_CAP,LT_WRITE,LT_REPLY};
static uint64_t lt_now(void){return now;}
static uint64_t lt_random(void){return 7;}
static void check(bool ok,const char *reason){(void)reason;if(!ok)faulted=true;}
static void candidate_defer(uint64_t id,uint64_t now){deferred=id;deferral_at=now;}
static bool stop(void){++stops;return true;}
static bool layout_path(const struct rc7_path *path){(void)path;return true;}
static void startup_complete(void){++admissions;}
static void parent_wait(unsigned stage){pending=stage;}
static void r2_timing_event_fake(unsigned k,int r,uint64_t p,uint32_t d,uint32_t a,uint32_t b)
{(void)k;(void)r;(void)p;(void)d;(void)a;(void)b;}
#define r2_timing_event r2_timing_event_fake
#include "rc_relay_admission_under_test.h"

static void read_signed_control(const struct rc7_control *control) {
  const struct r2_group_config group={.id=1,.epoch=1,.psk={1}};
  uint8_t wire[RC_DYNAMIC_CONTROL_BYTES];
  struct rc7_control decoded;
  assert(!rc7_control_encode(wire,control,&group));
#ifdef R2_TZ_WIRE
  assert(!rc7_control_decode_scoped_tz(&decoded,wire,sizeof wire,&lt_request.path,&group));
#else
  assert(!rc7_control_decode(&decoded,wire,sizeof wire,&group));
#endif
  lt_apply_read(&decoded);
}

static void check_hop_floor(struct rc7_control offer){
  parent_min_hop=offer.path.depth;
  routes.node[parent_index].id=offer.sender;
  struct rc7_control cold=offer;
  cold.path=(struct rc7_path){0};cold.publishing=false;
  lt_phase=LT_CAP;parent_known=true;
  unsigned initial_bindings=lt_bindings;
  read_signed_control(&cold);
  assert(lt_phase!=LT_WRITE&&lt_bindings==initial_bindings&&!parent_known);
  lt_phase=LT_CAP;parent_known=true;
  read_signed_control(&offer);
  assert(lt_phase==LT_WRITE);

  struct rc7_control ready={.type=RC7_RESPONSE,.ready=true,
    .sender=lt_request.target,.sender_boot=lt_request.target_boot,.target=self_identity,.target_boot=local_boot,
    .challenge=lt_request.challenge,.next_challenge=lt_request.challenge+1,.nonce=lt_request.nonce,
    .sequence=lt_request.sequence,.lease_us=lt_request.lease_us,.path=offer.path,.publication_floor=6,
    .root_lo_ns=UINT64_C(1000000000),.root_hi_ns=UINT64_C(1001000000),.source_expires_ns=UINT64_C(1600000000)};
  const unsigned rejected=lt_rejects,old_bindings=lt_bindings;
  ready.path.node[1]=ready.path.node[ready.path.depth];
  ready.path.node[1].slot=1;ready.path.depth=1;
  memset(&ready.path.node[2],0,sizeof ready.path.node-sizeof ready.path.node[0]*2);
  lt_phase=LT_REPLY;lt_request_at=now;lt_deadline=now+32000000;
  read_signed_control(&ready);
  assert(lt_rejects==rejected+1&&lt_bindings==old_bindings&&!parent_known&&!timing.bound);
  parent_known=true;lt_phase=LT_CAP;offer.path=ready.path;
  read_signed_control(&offer);
  assert(lt_rejects==rejected+2&&!parent_known&&deferred==offer.sender);
  parent_min_hop=0;
}

#ifdef R2_HT1
static void check_coarse_original(void){
  const struct r2_group_config group={.id=1,.epoch=1,.psk={1}};
  const struct rc7_path *path=&receiver.path;
  const struct rc7_node *parent=&path->node[path->depth];
  uint64_t at=timing.admission.now_tick+160000,utc=0;
  assert(!rc_display_coarse_relay(&timing,at,&utc));
  struct rc7_packet packet={.origin={.root=path->node[0].id,.boot=timing.root_boot,
      .epoch=timing.root_epoch,.issued=900000000,.expires=1600000000,
      .utc_offset=INT64_C(1796929642000000000)},.sender=parent->id,.boot=parent->boot,
      .train=parent->train,.epoch=parent->epoch,.publication=7,.depth=path->depth,.slot=parent->slot};
  uint8_t wire[RC5_BYTES];struct rc7_packet decoded;
  assert(!rc7_origin_sign(packet.proof,&packet.origin,&group));
  assert(!rc7_encode(wire,&packet,path,&group));
  assert(!rc7_decode(&decoded,wire,sizeof wire,path,&group));
  assert(!rc7_receive(&receiver,&decoded,at,17,2,at)); /* No accepted fine correction. */
  uint32_t ttl=rc_display_coarse_relay(&timing,at,&utc);
  assert(ttl>400000&&ttl<600000&&utc>1796929643000000ULL&&utc<1796929643600000ULL);
  assert(!timing.reference.valid&&!timing.accepted);
  assert(!rc_display_coarse_relay(&timing,at+10000000,&utc)); /* Signed origin expired. */
  timing.bound=false;
  assert(!rc_display_coarse_relay(&timing,at,&utc));
  timing.bound=true;
}
#endif

static void check_reply_wait(struct rc7_control offer) {
  const uint64_t started=32000000,deadline=started+32000000;
  const unsigned rejects=lt_rejects;
  now=started;
  lt_bindings=0;
  receiver=(struct rc7_receiver){0};
  lt_deadline=deadline;
  lt_phase=LT_CAP;
  routes.node[parent_index].id=offer.sender;
  read_signed_control(&offer);
  assert(lt_phase==LT_WRITE);
  const struct rc7_control request=lt_request;
  lt_phase=LT_REPLY;
  lt_request_at=now;
  now+=160000; /* Write finished, but the W12 owner still has the reply queued. */
  read_signed_control(&offer);
  assert(lt_phase==LT_REPLY&&lt_next>now&&lt_next<deadline&&lt_deadline==deadline);
  now=lt_next;
  read_signed_control(&offer);
  assert(lt_phase==LT_REPLY&&lt_next>now&&lt_next<deadline&&lt_deadline==deadline);
  assert(lt_rejects==rejects&&!lt_bindings&&!timing.bound);
  assert(lt_request_at==started&&lt_request.sequence==request.sequence&&lt_request.nonce==request.nonce);

  now=lt_next;
  const uint64_t root_hi=UINT64_C(1001000000);
  rc_stream_record_failure(&stream_history,11,false,mono_us(),60);
  const struct rc7_control ready={.type=RC7_RESPONSE,.ready=true,
    .sender=request.target,.sender_boot=request.target_boot,.target=self_identity,.target_boot=local_boot,
    .challenge=request.challenge,.next_challenge=request.challenge+1,.nonce=request.nonce,
    .sequence=request.sequence,.lease_us=request.lease_us,.path=request.path,.publication_floor=6,
    .root_lo_ns=UINT64_C(1000000000),.root_hi_ns=root_hi,.source_expires_ns=UINT64_C(1600000000)};
  read_signed_control(&ready);
  assert(lt_bindings==1&&timing.bound&&!lt_deadline&&lt_rejects==rejects);
  assert(rc_stream_blocked(&stream_history,11,false,mono_us()));
  assert(timing.admission.root_hi_ns>=root_hi+(now-started)*125/2);
#ifdef R2_HT1
  check_coarse_original();
#endif

  now=deadline-1;
  lt_deadline=deadline;
  read_signed_control(&offer);
  assert(lt_next==deadline&&lt_deadline==deadline&&lt_bindings==1&&lt_rejects==rejects);

  now=started+160000;
  lt_deadline=deadline;
  ++offer.next_challenge;
  read_signed_control(&offer);
  assert(!lt_deadline&&!lt_next&&lt_rejects==rejects+1&&lt_bindings==1);

  lt_deadline=deadline;
  --offer.next_challenge;
  ++offer.path.node[offer.path.depth].train;
  read_signed_control(&offer);
  assert(!lt_deadline&&!lt_next&&lt_rejects==rejects+2&&lt_bindings==1);
}

int main(void){
  /* The owner can consume a write after the poll sampled its tick. Waiting
   * never spends the reply reserve or extends the original ACL. */
  const uint64_t wait_until=1000+RC_ADMISSION_REPLY_WAIT_TICKS;
  assert(rc_admission_reply_wait(999,wait_until,8001000));
  const uint64_t ample_deadline=wait_until+4000000;
  assert(rc_admission_reply_wait(wait_until-1,wait_until,ample_deadline));
  assert(!rc_admission_reply_wait(wait_until,wait_until,ample_deadline));
  assert(rc_admission_reply_wait(1000,wait_until,2401001));
  assert(!rc_admission_reply_wait(1000,wait_until,2401000));
  assert(!rc_admission_reply_wait(1000,wait_until,1000));
  struct rc7_control c={.type=RC7_CAPABILITY,.sender=22,.sender_boot=23,
    .next_challenge=24,.path={.source_epoch=3,.depth=1,
      .node={{.id=11,.boot=12,.train=1,.epoch=4,.role=0},
             {.id=22,.boot=23,.train=1,.epoch=4,.slot=1,.role=1}}}};
  routes.node[0].id=22;lt_phase=LT_CAP;timing.bound=true;
  lt_apply_read(&c);
  assert(lt_phase==LT_WRITE&&!lt_rejects&&!deferred&&!stops&&parent_known);
  assert(lt_request.target==22&&lt_request.target_boot==23&&lt_request.sender==self_identity);
  // A valid authenticated path can become a loop between discovery and read.
  // Refuse it, withdraw time, and defer its locator without forcing GM-only recovery.
  c.path.node[0].id=self_identity;lt_phase=LT_CAP;lt_deadline=100;
  assert(rc7_path_valid(&c.path));lt_apply_read(&c);
  assert(lt_rejects==1&&!lt_deadline&&!parent_known&&!timing.bound&&stops==1);
  assert(deferred==22&&deferral_at==mono_us()&&!faulted);
  // The idle RC2 capability produces a request carrying its authenticated path.
  c.path.node[0].id=11;c.path.node[1].id=33;c.path.node[1].boot=34;
  c.path.depth=2;c.path.node[2]=(struct rc7_node){.id=22,.boot=23,.train=1,.epoch=4,.slot=3,.role=1};
  parent_known=true;lt_phase=LT_CAP;deferred=0;read_signed_control(&c);
  assert(lt_phase==LT_WRITE&&lt_rejects==1&&!deferred&&parent_known);
  assert(!c.publishing&&lt_request.type==RC7_REQUEST&&lt_request.target==c.sender&&
         lt_request.challenge==c.next_challenge&&lt_request.lease_us==RC_DYNAMIC_LEASE_US&&
         rc7_path_same(&lt_request.path,&c.path));
  struct rc7_control offer=c;
  // PENDING grants no time and is handled within the parent's bounded trial.
  c=(struct rc7_control){.type=RC7_RESPONSE,.path=offer.path,.sender=lt_request.target,
    .target=self_identity,.sender_boot=lt_request.target_boot,.target_boot=local_boot,
    .challenge=lt_request.challenge,.nonce=lt_request.nonce,.sequence=lt_request.sequence};
  lt_phase=LT_REPLY;
#if defined(R2_HT1) && defined(R2_TZ_WIRE)
  c.tz=(struct r2_tz){.id=2,.offset_min=-360};
  c.next_challenge=lt_request.challenge+1;c.lease_us=lt_request.lease_us;
  read_signed_control(&c);
  assert(coarse_tz.value.id==2&&coarse_tz.value.offset_min==-360&&coarse_tz.until_us>mono_us());
#else
  lt_apply_read(&c);
#endif
  assert(pending==1&&!admissions&&!lt_bindings&&!timing.bound&&parent_known&&!faulted);
  check_reply_wait(offer);
  check_hop_floor(offer);
#ifdef R2_TZ_WIRE
  offer.path.depth=4;
  offer.path.node[3]=(struct rc7_node){.id=55,.boot=56,.train=1,.epoch=4,.slot=1,.role=1};
  offer.path.node[4]=(struct rc7_node){.id=66,.boot=67,.train=1,.epoch=4,.slot=2,.role=1};
  offer.sender=66;
  offer.sender_boot=67;
  check_reply_wait(offer);
#endif
  puts("PASS actual relay admission: loop refusal, PENDING, and same-offer wait for READY");
}
