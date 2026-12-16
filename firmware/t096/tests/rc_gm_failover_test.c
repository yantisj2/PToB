/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Jonathan Yantis. Actual selector and signed-role ingress. */
#define R2_RC_PROFILE 1
#define main previous_selector_main
#include "rc_startup_selection_test.c"
#undef main
#include "role_announcement.h"
#include "rc_scan_ingress.h"
static struct r2_group_config group={.id=5,.epoch=1,.psk={1}};
static struct {bool authenticated;struct {uint64_t root_boot;uint32_t source_epoch;} source;} gm_context;
#define RC_DYNAMIC_CAPABILITY_BYTES 144u
#define BT_DATA_MANUFACTURER_DATA 255
struct bt_data {uint8_t type,data_len;const uint8_t *data;};
static uint32_t k_uptime_get_32(void){return (uint32_t)(fake_now/1000);}
#include "gm_role_under_test.h"
static struct discovery announcement(uint64_t id,uint64_t boot,uint32_t sequence,uint64_t at){
 struct r2_role_record r={.sender=id,.root=id,.sender_boot=boot,.root_boot=boot,
  .source_epoch=3,.sequence=sequence,.created_us=at,.valid_us=2000000,.flags=R2_ROLE_SERVING};
 uint8_t wire[R2_ROLE_AD_BYTES];assert(!r2_role_encode(wire,&r,&group));
 struct discovery d={0};struct bt_data ad={.type=255,.data_len=sizeof wire-2,.data=wire+2};
 fake_now=at;assert(!scan_data(&ad,&d));assert(d.len==sizeof wire-2&&d.role.received_ms==at/1000);
 assert(!memcmp(d.data,wire+2,sizeof wire-2));return d;
}
int main(void){
 /* Prefer a consistently heard direct GM with comparable signal. Retain the
  * already usable relay when the GM lacks either condition. */
 bind(true);prefer_rc1=true;sample(10,false);
 uint64_t heard=fake_now;
 seen(11,true,true,-55,heard);
 seen(22,false,false,-70,heard);
 struct discovery nearby=announcement(22,200,1,heard);
 gm_role_observed(&nearby,heard);assert(!choose(heard));
 nearby.role.received_ms=(uint32_t)(heard/1000)+1000;
 gm_role_observed(&nearby,heard+1000000);
 assert(!choose(heard+1000000)); /* A duplicate cannot meet the dwell. */
 for(unsigned elapsed=1;elapsed<=8;elapsed++){
  uint64_t at=heard+(uint64_t)elapsed*1000000;
  seen(11,true,true,-55,at);
  seen(22,false,false,-70,at);
  nearby=announcement(22,200,elapsed+1,at);
  gm_role_observed(&nearby,at);
  assert(!choose(at));
 }
 struct rc_stream_row *direct=rc_stream_obtain(&stream_history,22,false,fake_now);
 direct->usable_samples=RC_STREAM_WINDOW;direct->usable=950;
 assert(!choose(fake_now)); /* Prior direct timing cannot override weak signal. */
 struct candidate *relay=candidate_find(11,true);
 struct candidate *gm=candidate_find(22,false);
 relay->rssi=-80;gm->rssi=-71;
 assert(!choose(fake_now)); /* The minimum applies even with a weaker relay. */
 gm->rssi=-70;
 assert(choose(fake_now)==22);
 relay->rssi=-55;
 assert(!choose(fake_now)); /* Clearing the minimum cannot displace a stronger relay. */
 gm->rssi=-55;
 assert(choose(fake_now)==22);
 bt_addr_le_t changed={{1}};
 candidate_seen(&changed,22,false,false,false,-64,fake_now);
 assert(!choose(fake_now)); /* A G1 update cannot move an authenticated hint. */
 uint64_t endpoint_changed=fake_now+1000000;
 nearby=announcement(22,200,10,endpoint_changed);nearby.address=changed;
 gm_role_observed(&nearby,fake_now);assert(!choose(fake_now));
 for(unsigned elapsed=1;elapsed<=8;elapsed++){
  uint64_t at=endpoint_changed+(uint64_t)elapsed*1000000;
  seen(11,true,true,-55,at);
  candidate_seen(&changed,22,false,false,false,-48,at);
  nearby=announcement(22,200,10+elapsed,at);nearby.address=changed;
  gm_role_observed(&nearby,at);assert(choose(at)==(elapsed==8?22:0));
 }
 uint64_t tried=fake_now;
 rc_gm_attempted(&gm_failover,(uint32_t)(tried/1000),false);
 rc_stream_admission_failed(&stream_history,22,false,tried);
 rc_stream_admission_failed(&stream_history,22,false,tried);
 const unsigned after_s[]={59,60,61,118,119,120,121,122,123,124,125,126,127};
 for(unsigned i=0;i<sizeof after_s/sizeof after_s[0];i++){
  uint64_t at=tried+(uint64_t)after_s[i]*1000000;
  seen(11,true,true,-55,at);
  candidate_seen(&changed,22,false,false,false,-30,at);
  nearby=announcement(22,200,19+i,at);nearby.address=changed;
  gm_role_observed(&nearby,at);assert(choose(at)==(after_s[i]>=126?22:0));
 }
 /* A signed GM must leave the chosen relay's admission and clock retry
  * windows intact, including a failed PA create followed by another attempt. */
 bind(true);parent_admission=0;parent_synced=false;candidate_since=0;
 seen(22,false,false,-45,fake_now);struct discovery d=announcement(22,200,1,fake_now);
 gm_role_observed(&d,fake_now);assert(rc_gm_hint_fresh(&gm_failover,1000));
 assert(!choose(fake_now)&&!parent_failover_waiting());
 for(unsigned stage=1;stage<=3;stage++){
  uint64_t at=fake_now+1000000;
  parent_wait(stage);
  seen(22,false,false,-45,at);d=announcement(22,200,stage+1,at);
  gm_role_observed(&d,at);
  assert(parent_acquiring(at)&&!choose(at)&&!parent_failover_waiting());
 }
 assert(!upstream_usable&&!tracking); /* role reports grant no time */
 /* A settled direct GM survives another serving hint and a brief output gap. */
 bind(false);sample(10,false);assert(parent_locked&&upstream_usable);
 seen(22,false,false,-25,fake_now);d=announcement(22,200,1,fake_now);
 gm_role_observed(&d,fake_now);assert(!choose(fake_now));
 upstream_usable=false;assert(!choose(fake_now));
 parent_synced=false;assert(choose(fake_now)==22);
 /* No relays: an old HOT/non-root cooldown and failure history do not hide promotion. */
 bind(false);parent_admission=0;seen(11,false,false,-30,fake_now);candidate_nonroot(11,fake_now);
 rc_stream_admission_failed(&stream_history,11,false,fake_now);
 d=announcement(11,100,1,fake_now);gm_role_observed(&d,fake_now);assert(choose(fake_now)==11);
 assert(rc_stream_blocked(&stream_history,11,false,fake_now)); /* history preserved */
 /* Selected state reaches the start gate despite old-parent starts1s/21s. */
 clear();seen(22,false,false,-30,22000000);d=announcement(22,200,1,22000000);gm_role_observed(&d,22000000);
 assert(parent_failover_waiting());parent_known=true;parent_relay=false;routes.node[0].id=22;
 gm_failover.flags|=RC_GM_SELECTED;assert(parent_failover_start()&&!parent_failover_waiting());
 uint64_t starts[2]={UINT64_C(1000000)*16,UINT64_C(21000000)*16};
 assert(!rc_admission_start_allowed(starts,UINT64_C(22000000)*16));
 parent_failover_attempt(true);assert(!parent_failover_start());
 d=announcement(22,200,2,23000000);gm_role_observed(&d,23000000);assert(!(gm_failover.flags&RC_GM_PENDING));
 d=announcement(33,300,1,24000000);seen(33,false,false,-30,24000000);gm_role_observed(&d,24000000);
 gm_failover.flags|=RC_GM_SELECTED;assert(!rc_gm_expedited(&gm_failover,24000));
 assert(!rc_gm_reserve_available(&gm_failover,81999)&&rc_gm_reserve_available(&gm_failover,82000));
 /* A timed relay loses its root. Only a fresh, authenticated replacement
  * can trigger early selection or retry a short first ACCEPT. */
 bind(true);sample(10,false);assert(parent_locked&&upstream_usable);
 upstream_usable=false;
 current_origin.root=11;current_origin.boot=100;
 uint64_t loss=parent_usable_at;
 seen(22,false,false,-55,loss+1400000);
 d=announcement(22,200,1,loss+1400000);
 gm_role_observed(&d,fake_now);
 assert(!parent_failover_candidate(loss+1499999));
 assert(parent_failover_candidate(loss+1500000)==candidate_find(22,false));
 parent_relay=false;routes.node[parent_index].id=22;
 gm_failover.flags|=RC_GM_SELECTED;
 fake_now=loss+1500000;parent_failover_attempt(false);
 rc_gm_short_reply(&gm_failover,22,200,3,(uint32_t)(loss/1000)+1600);
 d=announcement(22,200,2,loss+2100000);
 d.data[20]^=1;gm_role_observed(&d,fake_now);
 assert(!parent_failover_start());
 d.data[20]^=1;gm_role_observed(&d,fake_now);
 assert(parent_failover_start()&&!gm_context.authenticated&&!upstream_usable);
 parent_failover_attempt(true);
 assert(!parent_failover_start());
 /* Stale queues, wrong endpoint/group/MAC, duplicate sequences, and overrides. */
 for(unsigned negative=0;negative<7;negative++){
  clear();seen(22,false,false,-30,1000000);d=announcement(22,200,1,1000000);
  if(negative==0)d.data[20]^=1;
  if(negative==1)d.address.bytes[0]=1;
  if(negative==2)group.epoch=2;
  if(negative==3)forced_parent=11;
  if(negative==4)exclude_direct=true;
  if(negative==5){gm_role_observed(&d,1000000);gm_failover.flags=RC_GM_TRIED;}
  gm_role_observed(&d,negative==6?3000000:1000000);
  assert(!(gm_failover.flags&RC_GM_PENDING));group.epoch=1;
 }
 /* Authenticated current direct scope and repeated old packets never retrigger. */
 clear();parent_known=true;routes.node[0].id=22;gm_context.authenticated=true;
 gm_context.source.root_boot=200;gm_context.source.source_epoch=3;
 seen(22,false,false,-30,1000000);d=announcement(22,200,1,1000000);gm_role_observed(&d,1000000);
 assert(!(gm_failover.flags&RC_GM_PENDING));
 gm_context.authenticated=false;
 /* Cooldown rollover remains bounded; an absent old locator cannot revive it. */
 clear();uint64_t start=(UINT64_C(1)<<32)*1000-2000000;
 seen(11,false,false,-30,start);candidate_defer(11,start);
 seen(11,false,false,-30,start+4000000);assert(candidates[0].cooling);
 seen(11,false,false,-30,start+5000000);assert(!candidates[0].cooling);
 assert(sizeof(struct candidate)==32&&sizeof(struct rc_gm_failover)==48);
 puts("PASS signed GM dwell, relay admission protection, RSSI floor and comparison, cooldown, overrides, and one reserve admission per minute");
}
