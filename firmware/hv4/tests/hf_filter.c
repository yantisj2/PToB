/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#define LP_PROFILE_IMPLEMENTATION
#include <assert.h>
#include <stdlib.h>
#include "esp_lora/lora_passive_core.h"
#include "sx1262_profile.h"
#include "../main/hf_filter.h"

uint32_t lp_radio_setting;

/* A slow crystal warms, reverses its rate trend and settles. Generate
 * both HeaderValid edges on the same oscillator, with distinct capture
 * errors. Only the assertions see the true elapsed time. */
static void changing_rate(void){
 struct sr_observer o={0};
 struct lp_rx r={.have_pair=true,.last_epoch=1,.context={3}};
 int64_t drift=0;
 int32_t rate=10000;
 unsigned peak=0;
 for(unsigned i=1;i<=480;i++){
  rate+=i<100?0:i<180?20:i<300?-10:0;
  drift+=rate;
  const int sync=i%3?320:320-(int)(i*137%1060);
  const int follow=i%5<3?375:375-(int)(i*179%1060);
  r.accepted=i;r.highest=i*2;r.fit_count=i<11?i:11;r.trained=i>=8;
  r.last_tx_ns=1000000000ULL*i;
  r.last_tick=i*16000000ULL-2*(drift+sync)/125;
  uint64_t second=i*16000000ULL+4608000-2*(drift+rate*288/1000+follow)/125;
  hv4_hf_update(&o,&r,second);
  if(i<30)continue;
  int64_t correction=(int64_t)(i*16000000ULL-r.last_tick)*125/2+r.phase_offset_ns;
  unsigned error=(unsigned)llabs(correction-drift);
  if(error>peak)peak=error;
  assert(o.bank.history==16&&r.accepted==i&&!r.bounded&&!r.display_valid);
 }
 assert(peak<2000);
}

int main(void){
 struct sr_observer o={0};
 struct lp_rx r={.have_pair=true,.last_epoch=1,.context={3}};
 sx1262_select(11);
 changing_rate();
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
