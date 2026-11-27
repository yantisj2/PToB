// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>

namespace v12 {
// A PENDING reply is useful backpressure, not permission to keep polling GATT.
// Keep it by relay across owner changes. Normal successful renewals are unchanged.
class WatchRc7Retry {
 struct Entry {uint64_t id=0,boot=0,until=0;uint8_t streak=0;};
 Entry peers_[4]{};
 public:
 bool allowed(uint64_t id,uint64_t now)const{
  for(const auto& p:peers_)if(p.id==id)return now>=p.until;
  return true;
 }
 uint64_t pending(uint64_t id,uint64_t boot,uint64_t now,bool incumbent){
  auto* slot=&peers_[0];
  for(auto& p:peers_){
   if(p.id==id){slot=&p;break;}
   if(p.until<slot->until)slot=&p;
  }
  if(slot->id!=id||slot->boot!=boot||(now>=slot->until&&now-slot->until>=60000000))
   *slot={id,boot,0,0};
  const auto delay=(incumbent?UINT64_C(5000000):UINT64_C(1000000))<<slot->streak;
  if(slot->streak<4)++slot->streak;
  slot->until=now+(delay<16000000?delay:16000000);
  return slot->until;
 }
 void accepted(uint64_t id){
  for(auto& p:peers_)if(p.id==id){p={};break;}
 }
};
}
