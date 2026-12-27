// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Synthetic HF pairs on a drifting oscillator. One damaged FOLLOW must
// interrupt reception even though the clock can coast across that gap.
#include "lora_shadow_input.h"
#include "lora_core.h"
#include "lora_passive.h"
#include "lora_discovery.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
static struct n30_lora_view view;
static struct r2_group_config key={.id=11,.epoch=1,.psk={1,2,3}};
static uint32_t gen;
static const uint64_t base=UINT64_C(1700000000000000000);
static uint8_t ctx[16],wire[112];
static void sample(uint64_t at,uint64_t tick){
 n30_rc8_clock(tick,7,at);n30_rc8_snapshot(&view,at);
 assert(!view.authority&&!view.assurance);
}
static void send(struct lp_packet *p,uint64_t at,uint64_t tick,bool corrupt){
 assert(!lp_encode(wire,sizeof wire,p,ctx,&key));
 size_t size=p->kind==LP_META?112:p->kind==LP_SYNC?24:32;
 if(corrupt)wire[size-1]^=1;
 n30_rc8_receive(wire,size,tick,7,at,at+10000,gen);
 sample(at+10000,tick+160000);
}
static double rnd(void){
 static uint32_t state=1;
 state=1664525u*state+1013904223u;
 return state/4294967296.;
}
static double noise(void){double n=0;for(int i=0;i<6;i++)n+=rnd()-.5;return n*100+(rnd()<.55?0:-1060*rnd());}
int main(void){
 struct lor_bin bin={0};
 for(unsigned i=0;i<99;++i)lor_add(&bin,i<5?LorFail:LorPass);
 assert(lor_result(&bin,95)==LorUnknown);
 lor_add(&bin,LorPass);
 assert(lor_result(&bin,95)==LorPass&&lor_result(&bin,99)==LorFail);
 lor_add(&bin,LorUnknown);
 assert(lor_result(&bin,95)==LorUnknown);
 lor_add(&bin,LorFail);assert(lor_result(&bin,95)==LorFail);
 for(unsigned i=0;i<128;++i)lor_add(&bin,LorPass);
 assert(bin.n==128&&!bin.bad&&!bin.unknown&&lor_result(&bin,99)==LorPass);
 sx1262_select(11);
 assert(LP_HF&&LP_FIXED_EVENT_DELAY_NS==1763830);
 assert(n30_rc8_init(99,0,key.id,key.epoch,key.psk));
 gen=n30_rc8_switch(true);
 const uint64_t start=10000000;
 struct lp_packet m={.kind=LP_META,.schedule=11,.serial=1,.time_valid=true,.has_pair=true,
  .delay_10ms=10,.utc_ns=base,.tz={1,0},
  .scope={.emitter=1,.boot=2,.root=1,.root_boot=2,.epoch=1,.stream=1,.seed=17,.kind=1}};
 assert(!lp_context(ctx,&m.scope,11,&key));
 send(&m,start,start*16,true);assert(!view.metadata);
 double drift=0,rate=10000;
 uint64_t tick=0,at=0;
 double ss=0,peak=0,mean=0;unsigned n=0,accepted=0;
 for(unsigned i=0;i<480;i++){
  at=start+1000000+i*1000000ULL;
  rate+=i<100?0:i<180?20:i<300?-10:0;
  drift+=rate;
  tick=at*16-llround(drift/62.5);
  if(i%60==0){
   m.cursor=i*2;m.serial++;m.utc_ns=base+at*1000-100000000;
   send(&m,at-100000,tick-1600000,false);assert(view.metadata==i/60+1);
  }
  struct lp_packet p={.kind=LP_SYNC,.schedule=11,.cursor=2*i};
  send(&p,at,tick-llround((320+noise())/62.5),false);
  p.kind=LP_FOLLOW;p.utc_ns=base+at*1000-1763830;
  send(&p,at+288000,tick+4608000-llround((.288*rate+375+noise())/62.5),i==245);
  if(i!=245)accepted++;
  if(view.accepted!=accepted){fprintf(stderr,"i %u got %u expected %u reject %u missing %u\n",i,view.accepted,accepted,view.rejected,view.unmatched);return 1;}
  if(i<6)assert(view.state!=2);
  sample(at+800000,tick+12800000-llround(.8*rate/62.5));
  const uint64_t since=watch_lora_history_evidence_read().lock_since_us;
  const struct lor_hold_view hold=watch_lora_history_evidence_read().p95;
  if(i<100)assert(!hold.ready);
  if(i==246)assert(hold.unknown||hold.bad);
  if(i==479)assert(hold.ready&&hold.seconds>=2&&hold.trials==128&&!hold.unknown);
  if(i<245)assert(since==start+1298000);
  else if(i==245){
   sample(at+900000,tick+14400000-llround(.9*rate/62.5));
   assert(!watch_lora_history_evidence_read().lock_since_us);
   continue;
  }else assert(since==start+1298000+246000000);
  if(i>=60&&view.state==2&&view.model_valid){
   double dt=(double)(tick+12800000-llround(.8*rate/62.5)-view.model_tick16)/16000000.;
   double e=(int64_t)(view.model_ns-(base+at*1000+800000000))+dt*1e9+view.model_rate_milli_ppb*.001*dt+view.model_phase_ns*fmin(1.,dt);
   e+=view.model_slow_accel_micro_ppb_s*1e-6*120*(dt-120*(1-exp(-dt/120)))+view.model_fast_accel_micro_ppb_s*1e-6*30*(dt-30*(1-exp(-dt/30)));
   mean+=e;ss+=e*e;peak=fmax(peak,fabs(e));n++;
  }
 }
 assert(n==419&&sqrt(ss/n)<300&&peak<2000&&fabs(mean/n)<100);
 puts("PASS watch HF tracking, isolated lost FOLLOW and timer restart");
 sample(at+LP_HOLD_US,tick+LP_HOLD_US*16);
 assert(view.state!=2&&!watch_lora_history_evidence_read().lock_since_us);
 assert(n30_rc8_switch(false));gen=n30_rc8_switch(true);
 sample(at+LP_HOLD_US+1,tick+LP_HOLD_US*16+16);assert(!view.metadata_known&&!view.model_valid);
 assert(!watch_lora_history_evidence_read().p95.trials);
}
