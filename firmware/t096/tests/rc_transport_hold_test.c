/* Copyright (c)2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include <assert.h>
#include <string.h>
#include <stdbool.h>
#include <stdint.h>
#include "rc_stream_quality.h"
#include <stdio.h>
#include "rc_dynamic.h"
#include "rc_transport_hold.h"
#include "rc_recovery_shadow.h"
static struct rc_pa_recovery pa_recovery;
static uint64_t parent_count0_at;
static struct rc_stream_sample stream_sample = {
 .count=RC_STREAM_WINDOW,.total=RC_STREAM_WINDOW*90u
};
#define RC_FIELD_HOLD_TICKS UINT64_C(8000000)
#define BT_DATA_MANUFACTURER_DATA 255
static bool running,phase_admitted;
static uint64_t phase_rx;
static bool transmitter=true,parent_known=true,parent_synced=true,holdover_expired;
static struct rc5_rate_fit fit={.valid=true};
static struct rc5_clock local_clock;
static struct rc5_state timing;
static struct rc5_routes routes;
static struct rc7_path upstream_path,publication_path;
static struct rc5_origin current_origin;
static struct rc7_packet published;
static uint8_t current_proof[16],wire[190];
static struct r2_group_config group={.id=7,.epoch=9,.psk={1,2,3}};
static uint64_t self_identity=5,local_boot=6,fake_tick,discipline_at,publish_ticks;
static uint32_t train=1,publication=1,capture_epoch=7;
static unsigned node=1,sent_count;
static struct rc5_correction sent[2];
static bool start_prepared,capture_available=true,upload_fails;
static unsigned upload_faults;
static void *pa=(void*)1;
struct r2_capture {uint64_t tick;};
static bool r2_capture_now(struct r2_capture *c){c->tick=fake_tick;return capture_available;}
static void holdover_poll(uint64_t t){if(t-discipline_at>=RC_FIELD_HOLD_TICKS)holdover_expired=true;}
static void check(bool ok,const char *why){if(!ok){assert(upload_fails&&!strcmp(why,"PA data"));++upload_faults;}}
struct bt_data {unsigned type,data_len;const uint8_t *data;};
static int bt_le_per_adv_set_data(void *p,const struct bt_data *d,unsigned n){
 assert(p&&n==1&&d->type==255&&d->data_len==188);
 if(upload_fails)return -1;
 wire[0]=189;wire[1]=255;memcpy(wire+2,d->data,188);return 0;
}
#include "rc_transport_publication_under_test.h"
static void map_at(uint64_t tick,uint64_t ns){
 local_clock=(struct rc5_clock){.count=1,.head=1,.hold_ticks=RC_FIELD_HOLD_TICKS,
  .root_boot=2,.root_epoch=3,.parent_boot=2,.parent_epoch=4,
  .map={{.effective=tick,.anchor_tick=tick,.anchor_ns=ns,.generation=1,
   .bound=RC5_UNKNOWN,.capture_bound=RC5_UNKNOWN,.rate_bound=RC5_UNKNOWN,.continuous=true}}};
 discipline_at=tick;holdover_expired=false;
}
static struct rc7_packet decode(void){
 struct rc7_packet p;assert(!rc7_decode(&p,wire,sizeof wire,&publication_path,&group));return p;
}
static void count0(struct rc7_receiver *child,uint16_t event,uint64_t until){
 publish();struct rc7_packet p=decode();assert(!p.count);
 // The canonical count0 packet retains the ORIGINAL signed provenance and
 // path/train. Both correction slots are actually zero on the wire.
 for(unsigned i=118;i<172;i++)assert(!wire[i]);
 assert(p.origin.root==current_origin.root&&p.origin.boot==current_origin.boot&&
  p.origin.epoch==current_origin.epoch&&p.origin.issued==current_origin.issued&&
  p.origin.expires==current_origin.expires&&p.origin.utc_offset==current_origin.utc_offset&&
  p.origin.frame==current_origin.frame&&p.origin.hold_us==current_origin.hold_us&&p.origin.hold_ns==current_origin.hold_ns);
 assert(!memcmp(p.proof,current_proof,16));
 assert(p.train==train&&p.epoch==capture_epoch&&p.sender==self_identity);
 uint32_t accepted=child->clock.accepted;
 assert(!rc7_receive(child,&p,fake_tick,event,2,fake_tick+1));
 assert(child->clock.accepted==accepted&&child->clock.context_until==until);
 // Canonical zeros and MAC are checked by the production decoder.
 wire[118]=1;assert(rc7_decode(&p,wire,sizeof wire,&publication_path,&group));
}
static void compare_established_recovery(void){
 struct rc_stream_sample history={0};struct r2_link_quality quality={0};
 struct rc_recovery_shadow shadow={0};
 uint64_t original=0,committed=0;
 unsigned strict_first=0,one_first=0,two_first=0;
 for(unsigned ms=1;ms<20000;++ms){
  const uint64_t tick=(uint64_t)ms*16000;
  const bool available=ms<10101||ms>=11001;
  const bool new_pair=(ms<10101&&ms%63==1)||ms==11064||ms==11127||
    (ms>11127&&(ms-11127)%63==0);
  if(new_pair){original=tick-16000;committed=tick;}
  if(ms%1000==0)quality.in_sample=16;
  rc_stream_observe(NULL,&history,&quality,1,true,available,true,(uint64_t)ms*1000);
  const bool strict=available&&rc_stream_settled(&history);
  rc_recovery_observe(&shadow,tick,original,committed,true,strict,available);
  if(ms==9500)rc_recovery_tx(&shadow,tick,original,strict,available);
  if(ms>=10101){
   rc_recovery_tx(&shadow,tick,original,false,available);
   if(strict&&!strict_first)strict_first=ms;
   if(shadow.stats.one_tx&&!one_first)one_first=ms;
   if(shadow.stats.two_tx&&!two_first)two_first=ms;
  }
  if(ms==11063)assert(!shadow.fresh&&!shadow.stats.one_tx); // Nonempty, no matched correction.
 }
 printf("Recovery first TX in ms: strict %u, one %u, two %u\n",strict_first,one_first,two_first);
 fflush(stdout);
 assert(strict_first==19001&&one_first==11065&&two_first==11128);
 assert(shadow.stats.established==1&&shadow.stats.lost_raw==1);
 struct rc_recovery_shadow cold={0};
 rc_recovery_observe(&cold,2000,1000,1100,true,false,true);
 rc_recovery_tx(&cold,2000,1000,false,true);
 assert(!cold.established&&!cold.stats.one_tx);
 rc_recovery_observe(&shadow,320000000,319996000,319998000,false,false,true);
 assert(!shadow.established&&shadow.stats.hard_fences==1);
 // Freshness or physical TX cannot reopen an expired lease or new scope.
 rc_recovery_observe(&shadow,321000000,320996000,320998000,true,false,true);
 rc_recovery_tx(&shadow,321000000,320996000,false,true);
 assert(!shadow.established&&shadow.stats.one_tx==1&&shadow.stats.two_tx==1);
 puts("PASS established recovery shadow: 900 ms loss, one/two new originals and physical TX before strict 8-second recovery; cold, unmatched and hard fence refused");
}
int main(void){
 compare_established_recovery();
 fake_tick=16000000;map_at(fake_tick,1000000000);
 upstream_path=(struct rc7_path){.source_epoch=3,.node={{.id=1,.boot=2,.train=1,.epoch=4}}};
 routes=(struct rc5_routes){.count=2,.node={{.id=1,.transmitter=true},
  {.id=5,.parent=0,.slot=1,.depth=1,.transmitter=true}}};
 timing=(struct rc5_state){.bound=true,.root_boot=2,.root_epoch=3,.parent_boot=2,
  .parent_epoch=4,.parent_train=1,.context_until=UINT64_MAX};
 current_origin=(struct rc5_origin){.root=1,.boot=2,.epoch=3,.issued=900000000,.expires=2550000000};
 assert(!rc7_origin_sign(current_proof,&current_origin,&group));
 assert(make_publication_path());
 struct rc5_admission admission={.parent_boot=6,.root_boot=2,.root_epoch=3,.parent_train=1,
  .parent_epoch=7,.now_tick=fake_tick,.root_lo_ns=999900000,.root_hi_ns=1000100000,.root_expires_ns=current_origin.expires};
 struct rc7_receiver child={0};assert(rc7_bind(&child,&publication_path,8,false,255,&admission));
 const uint64_t until=child.clock.context_until;
 // Actual production PA publication, codec and child matcher form one test.
 // Save original and correct it with a subsequent publication.
 sent_count=0;publish();struct rc7_packet p=decode();assert(p.publication==2&&!p.count);
 assert(!rc7_receive(&child,&p,fake_tick,10,2,fake_tick+1));
 sent[0]=(struct rc5_correction){.publication=2,.event=10,.channel=2,.generation=1,
  .tx_ns=1000000000,.bound=RC5_UNKNOWN};sent_count=1;
 fake_tick+=1000000;publish();p=decode();assert(p.count==1);
 assert(rc7_receive(&child,&p,fake_tick,11,2,fake_tick+1)&&child.clock.accepted==1);
 assert(child.clock.reference.bound==RC5_UNKNOWN);
 // PA may remain present during these independent refusals. Even a stale
 // populated history cannot publish a correction or extend child's lease.
 parent_synced=false;count0(&child,12,until);parent_synced=true;
 fit.valid=false;count0(&child,13,until);fit.valid=true;
 timing.context_until=fake_tick;count0(&child,14,until);timing.context_until=UINT64_MAX;
 timing.bound=false;count0(&child,15,until);timing.bound=true;
 holdover_expired=true;count0(&child,16,until);holdover_expired=false;
 local_clock.map[0].continuous=false;count0(&child,17,until);local_clock.map[0].continuous=true;
 // A continuous clock can already be HELD inside the local map deadline.
 fake_tick=discipline_at+4000000;count0(&child,18,until);
 fake_tick=discipline_at+RC_FIELD_HOLD_TICKS;count0(&child,18,until);
 map_at(fake_tick,current_origin.expires);count0(&child,19,until);
 // A fresh valid map does not reuse history in the actual owner: loss clears
 // sent_count and usable_tx_from. Only newly captured TX can correct again.
 map_at(fake_tick,1500000000);sent_count=0;publish();p=decode();assert(!p.count);
 assert(!rc7_receive(&child,&p,fake_tick,20,2,fake_tick+1));
 uint32_t original=p.publication;fake_tick+=1000000;
 sent_count=1;sent[0]=(struct rc5_correction){.publication=original,.event=20,.channel=2,
  .generation=2,.tx_ns=1500000000,.bound=RC5_UNKNOWN};publish();p=decode();
 assert(p.count==1&&rc7_receive(&child,&p,fake_tick,21,2,fake_tick+1)&&child.clock.accepted==2);
 assert(child.clock.context_until==until&&child.clock.reference.bound==RC5_UNKNOWN);
 // Neither child context expiry nor an old path becomes valid from transport.
 assert(!rc7_receive(&child,&p,until,22,2,until)&&child.clock.accepted==2);
 struct rc7_path other=publication_path;++other.node[1].train;
 assert(rc7_decode(&p,wire,sizeof wire,&other,&group));
 // A proven TX can ride through a sync report within the original age.
 running=phase_admitted=timing.reference.valid=true;
 phase_rx=discipline_at-100;
 assert(pa_time_at(fake_tick,fake_tick,true)&&pa_recovery.active);
 parent_synced=false;stream_sample=(struct rc_stream_sample){0};
 assert(!precision_synced_at(fake_tick)&&publish()&&decode().count==1);
 fake_tick=discipline_at+4000000;
 assert(publish()&&!decode().count&&!pa_recovery.active);
 parent_synced=true;
 for(unsigned i=1;i<=2;++i){
  fake_tick+=1000000;map_at(fake_tick,1800000000+i*62500000);
  phase_rx=discipline_at-100;
  assert(!pa_time_at(fake_tick,0,false));
  assert(!pa_time_at(fake_tick,discipline_at,false));
  assert(pa_recovery.fresh==i);
  ++fake_tick;
  assert(pa_time_at(fake_tick,fake_tick,false)==(i==2));
 }
 assert(publish()&&decode().count==1&&!precision_synced_at(fake_tick));
 parent_count0_at=fake_tick;assert(!pa_time_at(fake_tick,0,false));
 parent_count0_at=0;assert(!pa_time_at(fake_tick,fake_tick,false));
 parent_count0_at=UINT64_MAX;assert(!pa_time_at(fake_tick,0,false)&&!pa_recovery.original);
 parent_count0_at=0;assert(!pa_time_at(fake_tick,fake_tick,true));
 struct rc_pa_recovery warm={0};
 assert(rc_pa_allowed(&warm,10,10,8,9,20,30,true,true,10,true));
 rc_pa_gap(&warm,8);
 assert(!rc_pa_allowed(&warm,20,20,18,19,40,50,true,false,20,false)&&!warm.original);
 assert(rc_pa_allowed(&warm,10,10,8,9,40,20,true,true,10,true));
 assert(!rc_pa_allowed(&warm,20,20,18,19,40,50,true,false,20,false)&&!warm.original);
 running=false;
 puts("PASS established PA sync loss, strict clients, exact age, two fresh pairs and TX, count0 and expiry fences");
 // Preparation must correspond to a controller-accepted upload for this train.
 sent_count=0;
 assert(prepare_start()&&decode().train==train);
 unsigned ready_publication=publication;
 assert(prepare_start()&&publication==ready_publication);
 ++train;capture_available=false;
 assert(!prepare_start()&&!start_prepared);
 capture_available=true;upload_fails=true;
 assert(!prepare_start()&&upload_faults==1&&!start_prepared);
 upload_fails=false;
 assert(prepare_start()&&decode().train==train);
 puts("PASS actual PA publisher + RC7 codec/receiver: canonical count0, preserved provenance/train, precision/source/auth/hold refusal, recovery and original child deadline; no hardware");
}
