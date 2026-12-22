// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cstdint>

namespace watch {
// Timing evidence belongs to one admitted RC1 train and one local counter.
// Keep eight completed one-second buckets, matching the Nordic usability
// test. A permission gap earns no time but does not discard earlier samples.
struct RelayWindow {
 static constexpr uint64_t Untrained=300000, Trained=500000, Model=1500000;
 uint64_t since=0,last=0,original=0,through=0;
 uint32_t capture=0,scope=0,elapsed=0,good=0;
 uint16_t total=0;
 uint8_t buckets[8]{},cursor=0,count=0;
 bool admitted=false,settled=false,previous=false;

 static uint64_t deadline(uint64_t model_until,uint64_t permission,bool trained){
  const auto delta=Model-(trained?Trained:Untrained);
  return model_until<=delta?0:std::min(model_until-delta,permission);
 }
 // Never allow a poll, replay or renewal of the same physical original
 // to re-arm the longer deadline after a withdrawal or observer pause.
 void withdraw(uint64_t mapped){
  const auto fence=std::max(mapped,original);
  *this={};original=fence;
 }
 bool ready()const{return count==8&&total>=720;}
 void sample(uint32_t span,uint32_t credit){
  while(span){
   const auto dt=std::min(span,1000000u-elapsed);
   const auto used=std::min(dt,credit);
   elapsed+=dt;good+=used;span-=dt;credit-=used;
   if(elapsed==1000000){
    total-=buckets[cursor];buckets[cursor]=uint8_t(good/10000);
    total+=buckets[cursor];cursor=(cursor+1)%8;
    if(count<8)++count;
    elapsed=good=0;
   }
  }
 }
 // Called on the receiver owner, before publishing a snapshot. Only a
 // fresh mapped physical observation can obtain the trained age budget.
 // The rolling service window describes sustained recovery separately.
 // Both acquisition and settled operation use the same 500 ms ceiling
 // when the receiver has actually trained and locked on this stream.
 void observe(uint64_t now,uint32_t epoch,uint32_t generation,uint64_t mapped,
              bool listening,bool locked,uint64_t strict,uint64_t extended){
  if(!listening||!epoch||!generation||!now||!mapped){withdraw(mapped);return;}
  if(last&&(epoch!=capture||generation!=scope||now<last||now-last>250000||mapped<original))
   withdraw(original);
  if(mapped<original)return;
  if(!last){capture=epoch;scope=generation;last=now;since=now;}
  const bool fresh=mapped!=original;
  const bool uninterrupted=previous&&now<through;
  admitted=locked&&now<extended&&(fresh||(admitted&&uninterrupted));
  const bool allowed=locked&&now<(admitted?extended:strict);
  // Clip elapsed time at the previous deadline, even if a new map
  // arrives between polls. Do not bridge gaps with the successor.
  const auto end=std::min(now,through);
  const auto credit=previous&&allowed&&end>last?uint32_t(end-last):0;
  sample(uint32_t(now-last),credit);
  settled=ready()&&admitted;
  through=admitted?extended:strict;
  previous=locked&&now<through;
  last=now;original=mapped;
 }
};
}
