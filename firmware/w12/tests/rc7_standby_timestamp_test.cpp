// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "rc7_relay_estimate.hpp"
#include <cassert>
using namespace v12;
int main(){
  const r2_group_config group={{1,2,3},7,9};
  rc7_path parent{};parent.source_epoch=9;parent.depth=1;
  parent.node[0]={11,22,1,1,0,0};parent.node[1]={33,44,1,1,1,1};
  rc5_origin origin={11,22,9,1000000000,2650000000,1700000000000000000,1000000000,0,0};
  G1ClockPrediction map={20000100,1000005000,0,0,origin.utc_offset};
  Rc7RelayEstimate relay;uint8_t wire[190];
  auto input=[&](uint64_t at,unsigned incarnation){
    map.epoch+=int64_t(at-map.tick)*50;map.tick=at;
    assert(relay.input(parent,origin,nullptr,map,at,incarnation,at+20,5,100,200,group));
    relay.confirm_activation(at+100);
  };
  // A queued packet carrying an older correction can be a new original
  // after a local age interruption. No prior timing authority survives.
  input(20000200,1);
  assert(relay.packet(wire,20100000,group));
  assert(relay.selected(wire,1,7,20200000,20201000,group));
  assert(relay.packet(wire,20300000,group));
  assert(relay.withdraw_on_poll(30100000,true)&&!relay.ready(30100000));
  assert(!relay.selected(wire,2,8,30200000,30201000,group));
  input(30300000,1);
  assert(!relay.selected(wire,2,8,30400000,30401000,group,Rc7TxReference::Ble1MPhy,30300100));
  assert(relay.selected(wire,2,8,30400000,30401000,group,Rc7TxReference::Ble1MPhy,30300101));
  assert(relay.selected_after_age_gap()&&relay.sent[0].age_us==5045&&!relay.sent[1].publication);
  assert(relay.withdraw_on_poll(40400000,true));
  assert(!relay.withdraw_on_poll(40400001,false)); // Hard parent loss invalidates retained banks.
  input(40500000,1);
  assert(!relay.selected(wire,3,9,40600000,40601000,group,Rc7TxReference::Ble1MPhy,40500101));
  relay.fence();map={20000100,1000005000,0,0,origin.utc_offset};
  input(20000200,1);assert(relay.withdraw_time());
  assert(relay.packet(wire,21000000,group));
  rc7_packet p{};assert(!rc7_decode(&p,wire,sizeof wire,&relay.path,&group)&&!p.count);
  auto selected=[&](uint64_t first,uint64_t event){
    return relay.selected(wire,1,7,event,event+1000,group,Rc7TxReference::Ble1MPhy,first);
  };
  assert(!selected(21100000,21100010));
  input(21200000,1);
  assert(!selected(21200100,21300000)); // Install coincident with earliest projection.
  assert(!selected(21300100,21300000)); // Invalid projection ordering.
  assert(selected(21200101,21300000)&&relay.selected_newer());
  assert(relay.sent[0].age_us==5045); // Fresh actual parent age + nominal ADDRESS offset.
  assert(relay.withdraw_time());input(21400000,1);
  assert(!selected(21401000,21500000));
  assert(relay.selected_reason()==Rc7RelayEstimate::SelectionReason::WithdrawnPublication);
  assert(relay.withdraw_time());assert(relay.packet(wire,21600000,group));
  input(21700000,2);assert(!selected(21701000,21800000)); // New RX incarnation.
  assert(relay.withdraw_time());assert(relay.packet(wire,21900000,group));
  origin.issued+=1000000;origin.expires+=1000000;input(22000000,2);
  assert(!selected(22001000,22100000)); // Changed signed grant.
  assert(relay.withdraw_time());assert(relay.packet(wire,22200000,group));
  input(22300000,2);
  assert(!selected(32300000,32301000)); // 500 ms forwarding age is exhausted.
  // Exercise each of the 20 sub-microsecond positions around the shared
  // age boundary. Each iteration runs on a fresh signed cohort.
  for(uint64_t fraction=0;fraction<20;++fraction){
    relay.fence();map={20000100,1000005000,0,0,origin.utc_offset};
    input(20000200,1);assert(relay.packet(wire,20100000,group));
    const auto cutoff=20000200+uint64_t(500000-5)*20-19;
    assert(relay.live(cutoff-1)&&!relay.live(cutoff));
    assert(relay.withdraw_on_poll(cutoff+fraction,true));
    input(cutoff+10000,1);
    assert(selected(cutoff+49000,cutoff+50000)&&relay.selected_after_age_gap());
  }
  // A qualification dip can occur before the forwarding age expires. Keep
  // only bank identity through the existing same-scope transport hold.
  relay.fence();map={20000100,1000005000,0,0,origin.utc_offset};
  input(20000200,1);assert(relay.packet(wire,20100000,group));
  assert(relay.selected(wire,1,7,20200000,20201000,group));
  assert(relay.packet(wire,20300000,group));
  assert(relay.withdraw_on_poll(20400000,false,true));
  assert(!relay.ready(20400000)&&!relay.sent[0].publication);
  assert(!selected(20410000,20420000));
  input(20500000,1);
  assert(!selected(20500099,20520000));
  assert(selected(20500101,20520000)&&relay.selected_after_age_gap());
  assert(relay.sent[0].age_us==1045&&!relay.sent[1].publication);
  assert(relay.withdraw_on_poll(20600000,false,true));
  assert(!relay.withdraw_on_poll(20600001,false,false));
  input(20700000,1);
  assert(!selected(20700101,20720000));
  assert(relay.selected_reason()==Rc7RelayEstimate::SelectionReason::WithdrawnPublication);

  relay.fence();map={20000100,1000005000,0,0,origin.utc_offset};
  input(20000200,1);assert(relay.withdraw_on_poll(30100000,true));
  assert(relay.packet(wire,30101000,group));  // Queued during soft suspension.
  assert(!relay.withdraw_on_poll(30102000,false));
  input(30200000,1);
  assert(!selected(30249000,30250000));
  assert(relay.selected_reason()==Rc7RelayEstimate::SelectionReason::WithdrawnPublication);

}
