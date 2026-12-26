// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Jonathan Yantis.
#include "lora_policy.hpp"
#include "w12_lora_board.hpp"
#include <cassert>
int main(){
 using w12::lora_board::lr_mhz;
 static_assert(lr_mhz(0,20000)==922.4f);
 for(unsigned ch=0;ch<64;ch++){
  // RadioLib programs integer Hz after a single-precision MHz conversion.
  const int hz=int(lr_mhz(ch+1,20000)*1000000.f);
  const int delta=hz-int(902420000+400000*ch);
  assert(delta>=-100&&delta<=100);
 }
 w12::LoRaPolicy p;
 for(unsigned i=0;i<1000;i++){p.update(i%2,i*1000000);assert(p.requested()&&p.remaining_ms(i*1000000)==0);}
 p.set(w12::LoRaMode::KeepOff);p.update(false,0,true);assert(!p.requested());
 p.toggle();assert(p.mode()==w12::LoRaMode::Auto&&p.requested());
 p.toggle();assert(p.mode()==w12::LoRaMode::KeepOff&&!p.requested());
 p.set(w12::LoRaMode::KeepOn);p.update(true,1);assert(p.requested());p.toggle();assert(!p.requested());
}
