// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include "native_r2.hpp"

namespace n30 {
// Main-owner journal. Record exactly one row at each qualified RC1 loss,
// before the public source fields disappear or recovery replaces the route.
class Rc1Loss {
 public:
  static constexpr unsigned Capacity=32, Batch=4;
  struct Scope {
    uint64_t peer=0,peer_boot=0,root=0,root_boot=0;
    uint32_t source=0,capture=0,train=0;
    static Scope from(const v12::R2Status& s,const v12::Rc1Receive& rx){
      return {s.joined_peer,s.joined_boot,s.root_identity,s.root_boot,s.source_epoch,
        s.rx_capture.epoch,rx.train};
    }
  };
  struct Deadlines {
    uint64_t coarse=0,corrected=0,hold=0,replay=0,lease=0;
    static Deadlines from(const v12::R2Status& s,const v12::Rc1Snapshot& rc1){
      return {s.service_until_us,s.g1_corrected_until_us,rc1.mapped_hold_until_us,
        s.g1_anchor_deadline_us,s.rc7_lease_until_us};
    }
  };
  struct Event {
    Scope scope{};
    Deadlines last_good{}, loss{};
    v12::Rc1Receive rx{};
    uint64_t at=0,qualified_at=0,owner_at=0;
    uint32_t sequence=0,refusal=0,observed_epoch=0,pa_since_map=0,drops=0,missed=0,ambiguous=0;
    bool same_rx=false,synced=false,bound=false;
  };

  void observe(const v12::R2Status& s,const v12::Rc1Snapshot& rc1,uint64_t now,uint32_t refusal){
    if(!refusal&&s.rc7_bound&&s.rc7_depth==1){
      scope_=Scope::from(s,rc1.rx);
      last_good_=Deadlines::from(s,rc1);
      qualified_at_=now;
    }else if(qualified_at_){
      if(refusal&&sequence_!=UINT32_MAX){
        auto& e=records_[sequence_%Capacity];
        e.scope=scope_;e.last_good=last_good_;e.loss=Deadlines::from(s,rc1);
        e.at=now;e.qualified_at=qualified_at_;e.owner_at=rc1.owner_us;
        e.sequence=++sequence_;e.refusal=refusal;e.observed_epoch=s.rx_capture.epoch;
        e.bound=s.rc7_bound&&s.rc7_depth==1;e.synced=s.synced;
        e.same_rx=e.bound&&scope_.peer==s.joined_peer&&scope_.peer_boot==s.joined_boot&&
          scope_.capture&&scope_.capture==s.rx_capture.epoch&&scope_.capture==rc1.rx.capture_epoch&&
          scope_.train==rc1.rx.train;
        e.rx=e.same_rx?rc1.rx:v12::Rc1Receive{};
        e.pa_since_map=e.rx.last_map_us&&s.pa_reports>=e.rx.pa_at_map?s.pa_reports-e.rx.pa_at_map:0;
        e.drops=s.drops;e.missed=s.rx_capture.missed;e.ambiguous=s.rx_capture.ambiguous;
      }
      qualified_at_=0;
    }
  }
  uint32_t sequence()const{return sequence_;}
  uint32_t overwritten()const{return sequence_>Capacity?sequence_-Capacity:0;}
  const Event* next(uint32_t after)const{
    if(after>=sequence_)return nullptr;
    return &records_[(after<overwritten()?overwritten():after)%Capacity];
  }
 private:
  Scope scope_{};
  Deadlines last_good_{};
  uint64_t qualified_at_=0;
  uint32_t sequence_=0;
  Event records_[Capacity]{};
};
}
