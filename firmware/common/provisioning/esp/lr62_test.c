/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "lora_core.h"
#include "lora_passive.h"
#include "lora_discovery.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#if defined(PTOB_HV4) || defined(TEST_W12)
#define rx(name) w12_rc8_##name
static struct w12_lora_view view;
#else
#define rx(name) n30_rc8_##name
static struct n30_lora_view view;
#endif
static struct r2_group_config key={.id=11,.epoch=1,.psk={1,2,3}};
static uint32_t gen;
static const uint64_t base=UINT64_C(1700000000000000000);
static uint8_t ctx[16],wire[112],order[64];
static void sample(uint64_t at){
 rx(clock)(at*16,7,at);rx(snapshot)(&view,at);
 assert(!view.authority&&!view.assurance);
}
static void send(struct lp_packet *p,uint64_t at,bool corrupt){
 assert(!lp_encode(wire,sizeof wire,p,ctx,&key));
 size_t size=p->kind==LP_META?112:p->kind==LP_SYNC?24:32;
 if(corrupt)wire[size-1]^=1;
 rx(receive)(wire,size,at*16,7,at,at+200000,gen);
 sample(at+200000);
}
static void rescan(unsigned lost,bool heard_hint){
 bool retry=false;
 uint64_t now=10000000;
 sx1262_select(lost);
 esp_scan_admit(now);
 assert(esp_scan_step(esp_scan.until-1,&retry)==0&&!retry);
 now=esp_scan.until;
 unsigned next=esp_scan_step(now,&retry);
 assert(next==11);
 const unsigned passes=lost>=10&&!heard_hint?2:1;
 for(unsigned pass=0;pass<passes;pass++){
  for(unsigned profile=11;profile>=9;profile--){
   assert(next==profile);
   sx1262_select(next);
   esp_scan=(struct esp_lora_scan){0}; // a complete radio drain
   now+=100000;
   assert(!esp_scan_step(now,&retry));
   if(heard_hint&&profile==10)esp_scan.meta_limit=esp_scan.until+1;
   assert(!esp_scan_step(esp_scan.until-1,&retry));
   now=esp_scan.until;
   next=esp_scan_step(now,&retry);
  }
 }
 assert(next==8&&!retry);
 sx1262_select(next);
 esp_scan=(struct esp_lora_scan){0};
 assert(!esp_scan_step(now,&retry));
 assert(!esp_scan_step(now+180000000,&retry));
 assert(esp_scan_step(esp_scan.until,&retry)==11);
 esp_scan=(struct esp_lora_scan){0};
}
int main(void){
 for(unsigned lost=8;lost<=11;lost++){
  rescan(lost,false);
  rescan(lost,true);
 }
 puts("PASS bounded fast-source recovery, hint cancellation and full LR62 dwell");
 for(unsigned fixed=9;fixed<=11;fixed++){
  sx1262_select(fixed);
  assert(!LP_LR62&&LP_SCHEDULE==fixed);
  if(fixed==11){
   assert(LP_FIXED_EVENT_DELAY_NS==SX1262_HF_DELAY_NS);
#if defined(PTOB_TWATCH) && defined(PTOB_ESP_P1)
   assert(LP_FIXED_EVENT_DELAY_NS==1763830);
   assert(!strcmp(SX1262_HF_CALIBRATION,"HV4_PRIOR_UNQUALIFIED"));
#elif defined(PTOB_HV4) && defined(PTOB_ESP_P1)
   assert(!strcmp(SX1262_HF_CALIBRATION,"SX1262_PPS_FIT_UNQUALIFIED"));
#elif !defined(PTOB_W12_HF_DELAY_NS)
   assert(LP_FIXED_EVENT_DELAY_NS==LP_HF_DELAY_NS);
#endif
  }
 }
 sx1262_select(8);
 assert(LP_SCHEDULE==12&&LP_FIXED_EVENT_DELAY_NS==SX1262_LR_DELAY_NS);
 assert(rx(init)(99,0,key.id,key.epoch,key.psk));
 gen=rx(switch)(true);
 const uint64_t start=10000000;
 struct lp_packet m={.kind=LP_META,.schedule=12,.serial=1,.time_valid=true,.has_pair=true,
  .delay_10ms=622,.utc_ns=base,.tz={1,0},
  .scope={.emitter=1,.boot=2,.root=1,.root_boot=2,.epoch=1,.stream=1,.seed=17,.kind=1}};
 assert(!lp_context(ctx,&m.scope,12,&key)&&!lp_hop_order(order,m.scope.seed));
 assert(!esp_scan_next(start)&&esp_scan.until>start+180000000);
 send(&m,start-1000000,true);assert(!view.metadata);
 send(&m,start,false);assert(view.metadata==1);
 unsigned expected=0;
 for(unsigned i=0;i<120;i++){
  const uint64_t at=start+7000000+i*LP_BEAT_US;
  sample(at-2000000);
  unsigned ch=esp_lr_target(at-2000000);
  assert(ch==lp_channel(order,2*i)+1);
  struct lp_packet p={.kind=LP_SYNC,.schedule=12,.cursor=2*i};
  if(!i){
   esp_lr_tuned(ch==1?2:1);
   send(&p,at-500000,false);
   assert(esp_lr_target(at-250000)==ch);
  }
  esp_lr_tuned(ch);
  send(&p,at,i==42);
  if(i!=42){
   ch=esp_lr_target(at+200000);
   assert(ch==lp_channel(order,2*i+1)+1);
   esp_lr_tuned(ch);
   p.kind=LP_FOLLOW;p.utc_ns=base+at*1000-SX1262_LR_DELAY_NS;
   send(&p,at+2800000,i==60);
   if(i!=60)expected++;
  }
  sample(at+8000000);
  assert(!esp_lr_target(at+8000000)&&view.accepted==expected);
  assert(view.trained==(i>=3));
  if(i>=3){
   assert(view.metadata_known&&view.time_valid&&view.model_valid&&view.metadata_us==start);
   assert(view.state==2&&view.utc_us==base/1000+at+8000000);
  }
 }
 sample(start+7000000+119*LP_BEAT_US+LP_HOLD_US);
 assert(!view.metadata_known&&!view.time_valid);
 assert(!view.trained&&view.state!=2&&!esp_lr_target(start+7000000+124*LP_BEAT_US));
 // A lost LR source must release the scanner without resetting the receiver
 // or its replay floors. Simulate each radio drain between automatic retunes.
 uint64_t now=esp_scan.until;
 for(unsigned expected_profile=11;expected_profile>=9;--expected_profile){
  assert(!esp_scan_next(now-1));
  unsigned next=esp_scan_next(now);
  assert(next==expected_profile);
  assert(rx(switch)(false));
  sx1262_select(next);
  gen=rx(switch)(true);
  now+=100000;
  assert(gen&&!esp_scan_next(now));
  sample(now);
  assert(!view.trained&&!view.metadata_known&&!view.time_valid);
  if(next!=9)now=esp_scan.until;
 }
 assert(LP_SCHEDULE==9);
 m.schedule=9;m.cursor=240;m.delay_10ms=600;m.utc_ns=base+now*1000;
 assert(!lp_context(ctx,&m.scope,9,&key));
 send(&m,now,false);
 assert(!view.metadata_known&&!esp_scan.admitted); // reused serial
 ++m.serial;m.utc_ns+=1000000000;
 send(&m,now+1000000,false);
 assert(view.metadata_known&&esp_scan.admitted);
 for(unsigned i=0;i<10;i++){
  uint64_t at=now+7000000+i*LP_BEAT_US;
  struct lp_packet p={.kind=LP_SYNC,.schedule=9,.cursor=240+2*i};
  assert(!esp_scan_next(at));
  send(&p,at,false);
  p.kind=LP_FOLLOW;p.utc_ns=base+at*1000-LP_FIXED_EVENT_DELAY_NS;
  send(&p,at+2800000,false);
  assert(view.accepted==i+1);
 }
 assert(view.trained&&view.time_valid&&view.model_valid);
 puts("PASS same-boot LR loss, HF/SR search, MR replay fence and reacquisition");
 puts("PASS authenticated LR62, pair four, single META, wrong hop, corrupt data, hop recovery, expiry");
}
