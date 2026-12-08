// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "rc7_relay_estimate.hpp"
#include <cassert>
using namespace v12;
int main(){
  const r2_group_config group={{1,2,3},7,9};
  rc7_path root{}; root.source_epoch=9; root.node[0]={11,22,1,1,0,0};
  const rc5_origin origin={11,22,9,1000000000,2650000000,1700000000000000000,1000000000,0,0};
  G1ClockPrediction map={20000100,1000005000,0,0,origin.utc_offset};
  Rc7RelayEstimate relay;
  assert(relay.input(root,origin,nullptr,map,20000000,1,20000100,0,100,200,group));
  uint8_t wire[190];rc7_packet carrier{};
  uint64_t now=20400000;
  auto packet=[&](){
    assert(relay.packet(wire,now,group));
    assert(!rc7_decode(&carrier,wire,sizeof wire,&relay.path,&group));
  };
  auto select=[&](uint16_t event){
    assert(relay.selected(wire,event,12,now+1000,now+2000,group));
    now+=1250000;
  };
  packet();assert(!carrier.count);select(65533);
  packet();assert(carrier.count==1&&carrier.correction[0].event==65533);select(65534);
  packet();assert(carrier.count==2);select(65535);
  packet();assert(carrier.count==2&&carrier.correction[0].event==65534&&carrier.correction[1].event==65533);
  select(0);packet();assert(carrier.correction[0].event==65535&&carrier.correction[1].event==65534);
  select(3);packet(); // Neither requested event has a verified correction.
  assert(carrier.count==2&&carrier.correction[0].event==3&&carrier.correction[1].event==0);
  relay.withdraw_time();packet();assert(!carrier.count);
  assert(relay.input(root,origin,nullptr,map,now,1,now+100,0,100,200,group));
  now+=1000;packet();assert(!carrier.count);
}
