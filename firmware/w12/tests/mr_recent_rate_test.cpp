// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "dual_clock.hpp"
struct lp_pair {uint64_t tick,tx_ns;};
#include "esp_lora/mr_recent_rate.h"
#include "esp_lora/sr_recent_rate.h"
#include "esp_lora/lr_recent_rate.h"
#include <cassert>

int main(){
 constexpr uint64_t t=240000000,ns=15000000000;
 int32_t rate=0,phase=0;
 lp_pair lr[W12_LR_POINTS];
 for(int sign:{1,-1}){
  for(unsigned i=0;i<W12_LR_POINTS;i++)
   lr[i]={480000000ULL*(i+1),1700000000000000000ULL+i*30000000000ULL+sign*3000LL*i};
  assert(w12_lr_rate(lr,&rate,&phase)&&rate==sign*100&&phase==0);
  for(unsigned i=0;i<W12_LR_POINTS;i++){
   lr[i].tx_ns+=sign*16000;
   assert(w12_lr_rate(lr,&rate,&phase)&&rate==sign*100&&phase==(i==5?-sign*16000:0));
   lr[i].tx_ns-=sign*16000;
  }
  int32_t before=phase;
  lr[5].tx_ns+=sign*32000;
  assert(!w12_lr_rate(lr,&rate,&phase)&&rate==sign*100&&phase==before);
  lr[5].tx_ns-=sign*32000;
  lr[5].tick+=480000000;
  assert(!w12_lr_rate(lr,&rate,&phase)&&phase==before);
  lr[5].tick=lr[4].tick;
  assert(!w12_lr_rate(lr,&rate,&phase));
  lr[5].tick+=480000000;lr[5].tx_ns=lr[4].tx_ns;
  assert(!w12_lr_rate(lr,&rate,&phase));
 }
 lp_pair sr[W12_SR_POINTS];
 for(int sign:{1,-1}){
  for(unsigned i=0;i<W12_SR_POINTS;i++){
   const int64_t x=(int64_t(i)-6)*5;
   sr[i]={80000000ULL*(i+1),1700000000000000000ULL+i*5000000000ULL+sign*(100*x+2*x*x)};
  }
  assert(w12_sr_rate(sr,&rate,&phase)&&rate==sign*108&&phase==0);
  for(unsigned i=0;i<W12_SR_POINTS;i++){
   sr[i].tx_ns+=sign*2000;
   assert(!w12_sr_rate(sr,&rate,&phase)&&rate==sign*108&&phase==0);
   sr[i].tx_ns-=sign*2000;
  }
  sr[6].tick+=80000000;
  assert(!w12_sr_rate(sr,&rate,&phase));
 }

 lp_pair p[W12_MR_POINTS];
 for(unsigned i=0;i<W12_MR_POINTS;i++){
  // Linear frequency drift, 100 ppb at the final point, 4 ppb/s.
  int64_t x=(int64_t(i)-5)*15;
  p[i]={t*(i+1),1700000000000000000ULL+ns*i+100*x+2*x*x};
 }
 assert(w12_mr_rate(p,&rate,&phase)&&rate==121&&phase==0);
 // Every sign and impulse position, including the two endpoints.
 for(unsigned i=0;i<6;i++)for(int d:{-2000,2000}){
  p[i].tx_ns+=d;
  assert(w12_mr_rate(p,&rate,&phase)&&rate==121&&phase==(i==5?-d:0));
  p[i].tx_ns-=d;
 }
 // A real rate reversal can look like a partial chip. A 93 ppb
 // change in interval slope must not inject a full timestamp shift.
 p[5].tx_ns+=1395;
 assert(w12_mr_rate(p,&rate,&phase)&&phase==0);
 p[5].tx_ns-=1395;
 p[2].tx_ns-=2000;
 p[5].tx_ns+=2000;
 assert(w12_mr_rate(p,&rate,&phase)&&rate==121&&phase==-2000);
 p[5].tx_ns+=10000;
 assert(!w12_mr_rate(p,&rate,&phase)&&rate==121&&phase==-2000);
 p[5].tx_ns-=12000;
 p[5].tick+=t;
 assert(!w12_mr_rate(p,&rate,&phase));
 for(unsigned i=0;i<W12_MR_POINTS;i++)p[i]={t*(i+1),i*(ns+800000)};
 assert(!w12_mr_rate(p,&rate,&phase));
 for(bool trial:{false,true}){
  w12::DualClock clk;
  constexpr uint64_t epoch=1700000000000000000,beat=300000000;
  clk.update(1,{},{epoch,3*beat,1,1,0,trial});
  clk.update(beat+1,{},{epoch+ns+200,3*beat,2,1,100,trial});
  auto seg=clk.segment(beat+1);
  assert(seg.rate==(trial?100:25)&&seg.at(beat+1)==epoch+ns);
  assert(seg.at(beat+20000001)==epoch+ns+1000000200+seg.rate);
  clk.update(2*beat+1,{},{epoch+2*ns,3*beat,3,1,-50000,trial});
  assert(clk.segment(2*beat+1).rate==seg.rate-250);
  assert(clk.segment(3*beat).mode_at(3*beat)==w12::ClockMode::Hold);
 }
}
