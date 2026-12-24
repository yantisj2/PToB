// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Exercise both actual SX1262 receiver cores against the authenticated codec.
#include "lora_core.h"
#include "lora_passive.h"
#include "sx1262_profile.h"
#include <assert.h>
#ifdef PTOB_HV4
#define CORE(name) w12_rc8_##name
#define VIEW w12_lora_view
#else
#define CORE(name) n30_rc8_##name
#define VIEW n30_lora_view
#endif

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
  const uint32_t gen=CORE(switch)(true);
  struct VIEW view;
  if(run){
   assert(!CORE(receive)(prior,112,at*16,run+1,at,at,gen));
   CORE(snapshot)(&view,at);
   assert(!view.metadata_known&&!view.utc_us&&!view.trained);
  }
  struct lp_packet meta={.kind=LP_META,.schedule=LP_SCHEDULE,.serial=run+1,.cursor=run*20,
    .scope={.emitter=1,.boot=22,.root=1,.root_boot=22,.epoch=5,.stream=run+1,.seed=7,.kind=1},
    .utc_ns=base+at*1000,.tz={2,-360},.time_valid=true};
  assert(!lp_context(context,&meta.scope,LP_SCHEDULE,&group));
  assert(!lp_encode(prior,112,&meta,context,&group));
  assert(!CORE(receive)(prior,112,at*16,run+1,at,at,gen));
  at+=1000000;
  for(unsigned i=0;i<9;i++,at+=LP_BEAT_US){
   struct lp_packet packet={.kind=LP_SYNC,.schedule=LP_SCHEDULE,.cursor=meta.cursor+2*i};
   assert(!lp_encode(wire,112,&packet,context,&group));
   assert(!CORE(receive)(wire,24,at*16,run+1,at,at,gen));
   packet.kind=LP_FOLLOW;packet.utc_ns=base+at*1000-(sr?expected_sr:mr?expected_mr:99328000);
   assert(!lp_encode(wire,112,&packet,context,&group));
   const uint64_t now=at+LP_FOLLOW_OFFSET_US;
   assert(CORE(receive)(wire,32,now*16,run+1,now,now,gen));
   CORE(clock)(now*16,run+1,now);CORE(snapshot)(&view,now);
   assert(view.sr==sr&&view.mr==mr&&view.metadata_known&&view.event_ns==base+at*1000);
   assert(view.trained==(i>=6)&&!view.authority&&!view.assurance);
   if(i>=6)assert(view.model_valid&&view.utc_us==base/1000+now);
#ifdef PTOB_HV4
   if(i>=2)assert(view.predictions&&view.prediction_rms<=1);
#else
   if(i>=2)assert(view.watch_prediction_n&&view.watch_rms_ns<=1);
   if(i>=7)assert(view.prediction_n);
#endif
  }
  assert(CORE(switch)(false));CORE(snapshot)(&view,at);
  assert(!view.utc_us&&!view.metadata_known&&!view.trained);
 }
}
