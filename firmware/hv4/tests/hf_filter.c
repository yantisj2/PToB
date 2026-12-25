/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#define LP_PROFILE_IMPLEMENTATION
#include <assert.h>
#include "esp_lora/lora_passive_core.h"
#include "sx1262_profile.h"
#include "../main/hf_filter.h"

uint32_t lp_radio_setting;

int main(void){
 struct sr_observer o={0};
 struct lp_rx r={.have_pair=true,.last_epoch=1,.context={3}};
 sx1262_select(11);
 assert(LP_HF&&LP_FIXED_EVENT_DELAY_NS==1763830);
 for(unsigned i=1;i<=40;i++){
  r.accepted=i;r.highest=i*2;r.fit_count=i<16?i:16;r.trained=i>=16;
  r.last_tick=16000000ULL*i;r.last_tx_ns=1000000000ULL*i;
  r.phase_offset_ns=7000;r.rate_ppb=5000;
  hv4_hf_update(&o,&r,r.last_tick+4608000);
  if(!r.trained)assert(r.phase_offset_ns==7000&&r.rate_ppb==5000);
  else assert(r.phase_offset_ns<1000&&r.phase_offset_ns>-1000&&r.rate_ppb<100&&r.rate_ppb>-100);
  assert(!r.display_valid&&!r.bounded&&r.accepted==i&&r.last_tick==16000000ULL*i);
 }
 assert(o.bank.history>=16&&o.bank.tick==r.last_tick+4608000);
 assert(!sr_follow(&o,o.bank.tick+4608064));
 r.context[0]++;r.accepted++;r.highest+=2;r.last_tick+=16000000;r.last_tx_ns+=1000000000;
 hv4_hf_update(&o,&r,0);
 assert(o.bank.history==1);
 r.last_epoch++;r.accepted++;r.highest+=2;r.last_tick+=16000000;r.last_tx_ns+=1000000000;
 hv4_hf_update(&o,&r,0);
 assert(o.bank.history==1);
 sx1262_select(10);
 r.rate_ppb=412;
 hv4_hf_update(&o,&r,0);
 assert(!o.bank.used&&r.rate_ppb==412);
 return 0;
}
