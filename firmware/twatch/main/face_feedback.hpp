// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include "watch.hpp"

namespace watch {
enum class FacePll:uint8_t {Wait,Acquire,Lock,Hold,LoRa};
struct FaceReceiver {
 Source source=Source::None;
 const char* name=nullptr;
 bool operator==(const FaceReceiver& other)const{return source==other.source&&name==other.name;}
};
struct FaceReadout {
 FaceReceiver receiver{};
 Source rms_source=Source::None;
 uint32_t rms_ns=UINT32_MAX,hold_ms=0;
 FacePll pll=FacePll::Wait;
};
inline FaceReadout face_readout(const Model& m,uint64_t now){
 const bool live=m.time_valid&&metric_fresh(m.sampled_us,m.until_us,now);
 const auto pll=!live?FacePll::Wait:m.source==Source::LOR?FacePll::LoRa:
   m.holding?FacePll::Hold:m.locked?FacePll::Lock:FacePll::Acquire;
 const bool rms=receiver_rms_current(m,now);
 return {{receiver_source(m,now,live),ble_rx_current(m,now)?m.ble_rx_name:nullptr},
   rms?rms_receiver(m):Source::None,rms?m.rms_ns:UINT32_MAX,sampled_hold(m,now)?m.hold_ms:0,pll};
}

// The Digital face changes its status only after a sustained transition.
// This state is owned by the renderer and supplies no timing or RF authority.
class FaceFeedback {
 public:
 static constexpr uint64_t SettleUs=1250000;
 private:
 template<class T> struct Field {
  T shown{},pending{};
  uint64_t since=0;
  void observe(T incoming,uint64_t now,bool immediate){
   if(immediate){shown=pending=incoming;since=now;return;}
   if(incoming==shown||!(incoming==pending)){pending=incoming;since=now;return;}
   if(now-since>=SettleUs)shown=incoming;
  }
 };
 Field<FaceReceiver> receiver_;
 Field<Source> rms_;
 Field<bool> hold_;
 Field<FacePll> pll_;
 uint32_t rms_value_=UINT32_MAX,hold_value_=0;
 uint64_t last_=0;
 bool seen_=false;
 static bool unavailable(const Model& m,Source s){
  const auto radio=ble_source(s)||s==Source::RC9?m.ble_state:s==Source::LOR?m.lora_state:RadioState::On;
  return radio==RadioState::Off||radio==RadioState::Fault;
 }
 public:
 void observe(const Model& m,uint64_t now){
  auto next=face_readout(m,now);
  const bool first=!seen_||now<last_;
  const bool off=unavailable(m,receiver_.shown.source);
  const bool ble_off=unavailable(m,Source::BLE);
  if(unavailable(m,next.receiver.source))next.receiver={};
  if(unavailable(m,next.rms_source)){next.rms_source=Source::None;next.rms_ns=UINT32_MAX;}
  if(ble_off)next.hold_ms=0;
  receiver_.observe(next.receiver,now,first||off);
  rms_.observe(next.rms_source,now,first||unavailable(m,rms_.shown));
  hold_.observe(next.hold_ms!=0,now,first||ble_off);
  // Never carry a BLE PLL indication into the LoRa timer or vice versa.
  pll_.observe(next.pll,now,first||off||next.pll==FacePll::Wait||
               next.pll==FacePll::LoRa||pll_.shown==FacePll::LoRa);
  if(rms_.shown==next.rms_source)rms_value_=next.rms_ns;
  if(hold_.shown==(next.hold_ms!=0))hold_value_=next.hold_ms;
  last_=now;seen_=true;
 }
 FaceReadout readout()const{return {receiver_.shown,rms_.shown,rms_value_,hold_value_,pll_.shown};}
};
}
