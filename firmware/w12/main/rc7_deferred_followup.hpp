// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include "rc7_tx_reference.hpp"
extern "C" {
#include "r2/rc7/protocol/rc_dynamic.h"
}
namespace v12 {
// Owned by a single RC2 train and signed grant. The caller clears the entire
// object at each scope fence. All times below are on this W12's 20 MHz timer.
class Rc7DeferredFollowup {
  static constexpr uint64_t MaxPairWait = 5000000, MaxRateAge = 10000000;
  struct Rate { uint64_t installed=0; double ppb=0; int32_t receiver_ns=0; };
  struct Parent {
    uint64_t original=0, verified=0, tx_ns=0;
    uint32_t age_us=0;
    Rate rate{};
  } parent_;
  struct Event {
    uint64_t first=0,tick=0,last=0;
    uint32_t publication=0,train=0;
    uint16_t event=0;
    uint8_t channel=0;
  } pending_[4]{};
  struct Completed { rc5_correction correction{}; uint64_t until=0; } completed_[2]{};
  Rate rates_[8]{};
  unsigned rate_head_=0,event_head_=0;
  void resolve(const Event& event,uint64_t now,const rc5_origin& grant,
               bool calibrated,int32_t calibration_ns){
    const auto& p=parent_;
    if(!p.original || p.original>=event.first || event.last>=p.verified ||
       p.verified>now || now-event.first>=MaxPairWait || p.tx_ns>INT64_MAX ||
       !p.rate.installed || p.age_us>=500000)return;
    const auto age_until=p.original+uint64_t(500000-p.age_us)*20;
    if(age_until<=p.original || now>=age_until || (age_until-now)<=19)return;
    G1ClockPrediction interval{};
    interval.tick=p.original;interval.epoch=int64_t(p.tx_ns);
    interval.rate=p.rate.ppb;interval.receiver_phase_ns=p.rate.receiver_ns;
    Rc7TxReference::Projection ref;
    if(!Rc7TxReference::project(interval,event.tick,now,Rc7TxReference::Ble1MPhy,
                                calibrated,calibration_ns,ref))return;
    const auto within=[&](int64_t ns){
      return ns>0 && uint64_t(ns)>=grant.issued && uint64_t(ns)<grant.expires;
    };
    if(p.tx_ns<grant.issued || p.tx_ns>=grant.expires || !within(ref.raw_ns) ||
       !within(ref.address_ns) || !within(ref.emitted_ns) || !within(interval.relative_at(now)))return;
    const auto age=p.age_us+(ref.address20-p.original+19)/20;
    for(const auto& c:completed_)if(c.correction.publication==event.publication &&
        c.correction.event==event.event && c.correction.channel==event.channel)return;
    if(ref.emitted_ns<=0 || uint64_t(ref.emitted_ns)<=completed_[1].correction.tx_ns)return;
    if(formed!=UINT32_MAX)++formed;
    Completed candidate{{event.publication,event.event,event.channel,event.train,
                          uint32_t(age),uint64_t(ref.emitted_ns),UINT32_MAX},
                         std::min(event.first+MaxPairWait,age_until-19)};
#ifndef PTOB_N30_DEFERRED_FOLLOWUPS
    if(!(event.event&15u))sampled=candidate.correction;
#endif
    for(auto& c:completed_)if(candidate.correction.tx_ns>c.correction.tx_ns)
      std::swap(c,candidate);
  }
 public:
  uint32_t formed=0;
#ifndef PTOB_N30_DEFERRED_FOLLOWUPS
  rc5_correction sampled{};
#endif
  bool ready(uint32_t train,uint64_t now)const{
    for(const auto& entry:completed_)if(entry.correction.publication &&
        entry.correction.generation==train && now<entry.until)return true;
    return false;
  }
  void clear(){const auto count=formed;*this={};formed=count;}
  void withdraw_output(){for(auto& c:completed_)c={};}
  void rate(uint64_t installed,double ppb,int32_t receiver_ns){
    if(installed && std::isfinite(ppb) && std::abs(ppb)<=50000)
      rates_[rate_head_++%8]={installed,ppb,receiver_ns};
  }
  void verified(uint64_t original,uint64_t now,uint64_t parent_tx_ns,uint32_t age_us,
                const rc5_origin& grant,bool calibrated,int32_t calibration_ns){
    if(!original || original>=now || !parent_tx_ns || original<=parent_.original)return;
    Rate prior{};
    for(const auto& r:rates_)if(r.installed>prior.installed && r.installed<original &&
        original-r.installed<MaxRateAge)prior=r;
    parent_={original,now,parent_tx_ns,age_us,prior};
    for(const auto& e:pending_)resolve(e,now,grant,calibrated,calibration_ns);
  }
  void selected(uint64_t first,uint64_t tick,uint64_t last,uint64_t now,
                uint32_t publication,uint16_t event,uint8_t channel,uint32_t train,
                const rc5_origin& grant,bool calibrated,int32_t calibration_ns){
    if(!first || first>tick || tick>last || last>now || now-last<Rc7TxReference::AddressDelta20 ||
       now-first>=MaxPairWait || !publication || !train || channel>36)return;
    auto& e=pending_[event_head_++%4];
    e={first,tick,last,publication,train,event,channel};
    resolve(e,now,grant,calibrated,calibration_ns);
  }
  void append(rc7_packet& packet,uint64_t now)const{
    for(const auto& entry:completed_){
      auto c=entry.correction;
      if(!c.publication || c.generation!=packet.train || now>=entry.until)continue;
      bool duplicate=false;
      for(unsigned i=0;i<packet.count;++i){
        const auto& q=packet.correction[i];
        duplicate|=c.publication==q.publication && c.event==q.event && c.channel==q.channel;
      }
      if(duplicate)continue;
      for(unsigned i=0;i<packet.count;++i)if(c.tx_ns>packet.correction[i].tx_ns)
        std::swap(c,packet.correction[i]);
      if(packet.count<2)packet.correction[packet.count++]=c;
    }
  }
};
}
