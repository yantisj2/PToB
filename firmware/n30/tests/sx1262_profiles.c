// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Exercise both actual SX1262 receiver cores against the authenticated codec.
#include "lora_core.h"
#include "lora_passive.h"
#include "lora_discovery.h"
#include <assert.h>
#ifdef PTOB_HV4
#define CORE(name) w12_rc8_##name
#define VIEW w12_lora_view
#else
#define CORE(name) n30_rc8_##name
#define VIEW n30_lora_view
#endif

static void hints(uint64_t at,uint32_t gen){
 const unsigned next=LP_SCHEDULE==8?10:LP_SCHEDULE-1;
 const uint64_t dwell=at+LP_CADENCE_BOUND_US+LP_PENDING_US;
 assert(!esp_scan_next(at)&&esp_scan.until==dwell);
 assert(!esp_scan_next(dwell-1)&&esp_scan_next(dwell)==next);
 uint8_t sync[24]={'L',LP_VERSION,LP_SYNC,LP_SCHEDULE,6};
 uint8_t follow[32]={'L',LP_VERSION,LP_FOLLOW,LP_SCHEDULE,6};
 const uint64_t end=at+LP_FOLLOW_OFFSET_US;
 assert(!CORE(receive)(sync,sizeof sync,at*16,1,at,at,gen));
 assert(!CORE(receive)(follow,sizeof follow,end*16,1,end,end,gen)); // zero UTC
 follow[8]=1;
 assert(!CORE(receive)(follow,sizeof follow,end*16,2,end,end,gen)); // epoch
 follow[4]++;
 assert(!CORE(receive)(follow,sizeof follow,end*16,1,end,end,gen)); // cursor
 follow[4]--;follow[3]++;
 assert(!CORE(receive)(follow,sizeof follow,end*16,1,end,end,gen)); // profile
 follow[3]--;
 assert(!CORE(receive)(follow,sizeof follow,at*16,1,at,at,gen));
 const uint64_t late=at+LP_PENDING_US;
 assert(!CORE(receive)(follow,sizeof follow,late*16,1,late,late,gen));
 assert(esp_scan.until==dwell&&!esp_scan.meta_limit);
 const uint64_t cap=end+LP_BEAT_US*LP_META_BEATS+LP_CADENCE_BOUND_US;
 for(unsigned i=0;i<=LP_META_BEATS;i++){
  const uint64_t a=at+i*LP_BEAT_US,b=end+i*LP_BEAT_US;
  assert(!CORE(receive)(sync,sizeof sync,a*16,1,a,a,gen));
  assert(!CORE(receive)(follow,sizeof follow,b*16,1,b,b,gen));
  assert(!esp_scan.admitted&&esp_scan.meta_limit==cap&&esp_scan.until==a+SX1262_GAP_MS*1000);
  if(!i)assert(esp_scan_next(esp_scan.until)==next);
 }
 assert(!esp_scan_next(cap-1)&&esp_scan_next(cap)==next);
 struct VIEW view;
 CORE(snapshot)(&view,cap);
 assert(!view.metadata_known&&!view.utc_us&&!view.trained&&!view.accepted);
}

int main(void){
 const struct r2_group_config group={.id=11,.epoch=1,.psk={1,2,3}};
#ifdef PTOB_HV4_MR_DELAY_NS
 const uint32_t expected_mr=PTOB_HV4_MR_DELAY_NS;
#else
 const uint32_t expected_mr=49664000;
#endif
#ifdef PTOB_HV4_SR_DELAY_NS
 const uint32_t expected_sr=PTOB_HV4_SR_DELAY_NS;
#else
 const uint32_t expected_sr=12416000;
#endif
 const uint64_t base=UINT64_C(1700000000000000000);
 uint8_t context[16],wire[112],prior[112];
 assert(CORE(init)(2,0,group.id,group.epoch,group.psk));
 uint64_t at=1000000;
 for(unsigned run=0;run<4;run++){
  const bool mr=run==1,sr=run==2;
  sx1262_select(sr?10:mr?9:8);
  assert(LP_SCHEDULE==(sr?10u:mr?9u:8u)&&LP_BEAT_US*LP_META_BEATS==(sr?180000000:360000000));
  assert(LP_TRAIN_US==(sr?30000000:mr?90000000:180000000)&&LP_WINDOW_US==(sr?50000000:mr?150000000:300000000));
  assert(SX1262_GAP_MS==(sr?13510:mr?42410:72410));
  hints(at,CORE(switch)(true));
  assert(CORE(switch)(false));
  const uint32_t gen=CORE(switch)(true);
  assert(!esp_scan.admitted&&!esp_scan.until&&!esp_scan.sync_us&&!esp_scan.meta_limit);
  struct VIEW view;
  if(run){
   assert(!CORE(receive)(prior,112,at*16,run+1,at,at,gen));
   CORE(snapshot)(&view,at);
   assert(!view.metadata_known&&!view.utc_us&&!view.trained);
  }
  struct lp_packet meta={.kind=LP_META,.schedule=LP_SCHEDULE,.serial=run*2+1,.cursor=run*20,
    .scope={.emitter=1,.boot=22,.root=1,.root_boot=22,.epoch=5,.stream=run+1,.seed=7,.kind=1},
    .utc_ns=base+at*1000,.tz={2,-360},.time_valid=true};
  assert(!lp_context(context,&meta.scope,LP_SCHEDULE,&group));
  assert(!lp_encode(prior,112,&meta,context,&group));
  assert(!CORE(receive)(prior,112,at*16,run+1,at,at,gen));
  const uint64_t four=sr?23510000:mr?72410000:132410000;
  assert(esp_scan.admitted&&esp_scan.until==at+four);
  at+=1000000;
  for(unsigned i=0;i<9;i++,at+=LP_BEAT_US){
   struct lp_packet packet={.kind=LP_SYNC,.schedule=LP_SCHEDULE,.cursor=meta.cursor+2*i};
   assert(!lp_encode(wire,112,&packet,context,&group));
   assert(!CORE(receive)(wire,24,at*16,run+1,at,at,gen));
   packet.kind=LP_FOLLOW;packet.utc_ns=base+at*1000-(sr?expected_sr:mr?expected_mr:99328000);
   assert(!lp_encode(wire,112,&packet,context,&group));
   const uint64_t now=at+LP_FOLLOW_OFFSET_US;
   assert(CORE(receive)(wire,32,now*16,run+1,now,now,gen));
   assert(esp_scan.until==at+four&&!esp_scan_next(at+four-1)&&esp_scan_next(at+four)==10);
   CORE(clock)(now*16,run+1,now);CORE(snapshot)(&view,now);
   assert(view.sr==sr&&view.mr==mr&&view.metadata_known&&view.event_ns==base+at*1000);
   assert(view.trained==(i>=6)&&!view.authority&&!view.assurance);
   if(i>=6)assert(view.model_valid&&view.utc_us==base/1000+now);
#ifdef PTOB_HV4
   if(i==1)assert(view.predictions==1&&view.prediction_rms==UINT32_MAX);
   if(i>=2)assert(view.predictions&&view.prediction_rms<=1);
#else
   if(i>=2)assert(view.watch_prediction_n&&view.watch_rms_ns<=1);
   if(i>=7)assert(view.prediction_n);
#endif
  }
  const uint64_t expiry=esp_scan.until;
  meta.serial++;meta.utc_ns=base+at*1000;meta.cursor+=18;
  assert(!lp_encode(prior,112,&meta,context,&group));
  assert(!CORE(receive)(prior,112,at*16,run+1,at,at,gen));
  CORE(snapshot)(&view,at);
  assert(view.diagnostic_sequence==meta.serial&&esp_scan.until==expiry);
  assert(CORE(switch)(false));CORE(snapshot)(&view,at);
  assert(!view.utc_us&&!view.metadata_known&&!view.trained);
  const uint32_t restart=CORE(switch)(true);
  assert(!CORE(receive)(prior,112,at*16,run+2,at,at,restart));
  assert(!esp_scan.admitted);
  CORE(snapshot)(&view,at);assert(!view.metadata_known&&view.replayed);
  assert(CORE(switch)(false));
  at+=1000000;
 }
}
