// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "dual_clock.hpp"
#include "esp_lora/mr_recent_rate.h"
#include <cassert>

int main(){
 constexpr uint64_t t=240000000,ns=15000000000;
 int32_t rate=0;
 assert(w12_mr_rate(t,ns+3000,t,ns+1500,&rate)&&rate==15);
 assert(w12_mr_rate(t,ns-3000,t,ns-1500,&rate)&&rate==-15);
 assert(!w12_mr_rate(2*t,2*ns,t,ns,&rate)&&rate==-15);
 assert(!w12_mr_rate(t,ns,t,ns+3765,&rate));
 assert(!w12_mr_rate(t,ns+749985,t,ns+750000,&rate));
 assert(!w12_mr_rate(t,UINT64_MAX,t,ns,&rate));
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
