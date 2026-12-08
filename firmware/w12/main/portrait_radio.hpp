// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
namespace w12 {
enum class PacketLamp : uint8_t { OriginalRx,OriginalTx,CorrectionRx,CorrectionTx,JoinRx,JoinTx,GrantRx,GrantTx };
struct PacketLamps {
 // The display samples every 20 ms. Both edges must survive a normal poll.
 static constexpr uint64_t OnUs=30000, OffUs=25000;
 uint64_t started[8]{};
 void mark(PacketLamp lamp,uint64_t now){
  auto& start=started[unsigned(lamp)];
  if(!start||(now>=start&&now-start>=OnUs+OffUs))start=now;
 }
 uint8_t mask(uint64_t now)const{
  uint8_t bits=0;
  for(unsigned i=0;i<8;++i)
   if(started[i]&&now>=started[i]&&now-started[i]<OnUs)bits|=uint8_t(1u<<i);
  return bits;
 }
};
struct ParentSignal {
 uint64_t peer=0,at=0;
 uint32_t epoch=0;
 int16_t dbm=127;
 void observe(uint64_t id,uint32_t gen,int level,uint64_t sample,uint64_t now){
  if(!id||!gen||!sample||sample>now||now-sample>=50000||level< -127||level>20)return;
  if(peer==id&&epoch==gen){
   if(sample<=at)return;
   if(sample-at<2000000)level=(3*dbm+level)/4;
  }
  peer=id;epoch=gen;at=sample;dbm=int16_t(level);
 }
 uint8_t bars(uint64_t id,uint32_t gen,uint64_t now)const{
  if(!at||id!=peer||gen!=epoch||now<at||now-at>=2000000)return 0;
  return 1+(dbm>=-85)+(dbm>=-70)+(dbm>=-55);
 }
};
}
