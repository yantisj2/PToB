// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "face_feedback.hpp"
#include <cassert>
#include <vector>

int main(){
 using namespace watch;
 constexpr char Relay[]="N3-2";
 Model model{};
 model.ble_state=model.lora_state=RadioState::On;
 model.utc_us=1800000000000000;model.time_valid=model.common_clock=true;
 FaceFeedback state;
 const auto update=[&](uint64_t now,Source source){
  model.sampled_us=model.rms_sampled_us=model.ble_rx_sampled_us=model.hold_sampled_us=now;
  model.until_us=model.rms_until_us=model.ble_rx_until_us=model.hold_until_us=now+250000;
  model.source=source;model.local_time=model.holding=source==Source::None;
  model.locked=source==Source::RC2;
  model.ble_rx=model.locked?Source::RC2:Source::None;
  model.ble_rx_name=model.locked?Relay:nullptr;
  model.rms_ns=model.locked?140:source==Source::LOR?600000:UINT32_MAX;
  model.rms_source=source;
  model.hold_valid=model.locked;model.hold_trials=100;
  model.hold_ms=model.locked?43000:0;
  state.observe(model,now);
  return state.readout();
 };
 auto initial=update(1000000,Source::RC2);
 assert(initial.pll==FacePll::Lock&&initial.receiver.name==Relay);
 std::vector<uint16_t> original(Width*Height),frame(Width*Height);
 render(original.data(),model,{},1000000,nullptr,&initial);
 for(unsigned i=0;i<5;++i){
  const auto start=1100000+uint64_t(i)*1400000;
  update(start,Source::None);
  auto held=update(start+950000,Source::None);
  assert(!receiver_rms_current(model,start+950000)&&model.holding);
  assert(held.pll==FacePll::Lock&&held.receiver.name==Relay&&held.rms_ns==140&&held.hold_ms==43000);
  render(frame.data(),model,{},start+950000,nullptr,&held);
  for(int y=316;y<432;++y)
   for(int x=32;x<378;++x)assert(frame[y*Width+x]==original[y*Width+x]);
  update(start+1100000,Source::LOR);
  assert(update(start+1300000,Source::RC2).rms_source==Source::RC2);
 }
 update(9000000,Source::None);
 auto held=update(9000000+FaceFeedback::SettleUs,Source::None);
 assert(held.pll==FacePll::Hold&&held.receiver.source==Source::None&&held.rms_ns==UINT32_MAX&&held.hold_ms==0);
 update(10600000,Source::LOR);
 auto coarse=update(10600000+FaceFeedback::SettleUs,Source::LOR);
 assert(coarse.pll==FacePll::LoRa&&coarse.rms_ns==600000&&coarse.receiver.source==Source::LOR);
 update(12000000,Source::RC2);
 assert(update(12000000+FaceFeedback::SettleUs,Source::RC2).pll==FacePll::Lock);
 model.ble_state=RadioState::Off;
 assert(update(13400000,Source::None).pll==FacePll::Hold);
 assert(state.readout().receiver.source==Source::None&&state.readout().rms_ns==UINT32_MAX);
 // A new UI timebase resets all stale visual feedback.
 model.ble_state=RadioState::On;
 assert(update(1,Source::RC2).pll==FacePll::Lock);
 // Standalone LoRa can have a trained fit. It still has no BLE PLL.
 model.common_clock=false;
 model.lora_receiving=true;model.lora_lock_s=3723;
 update(100000,Source::LOR);model.locked=true;
 state.observe(model,100000);
 assert(state.readout().pll==FacePll::LoRa&&lora_lock_seconds(model,100000)==3723);
 model.lora_p95={2,99,0,0,true,false};
 assert(!lora_hold_current(model,100000));
 model.lora_p95.trials=100;
 assert(lora_hold_current(model,100000)&&hold_dial(model,100000)==1.0/59);
 assert(!lora_hold_current(model,350000)&&lora_lock_seconds(model,350000)==UINT32_MAX);
 model.holding=true;
 assert(lora_lock_seconds(model,100000)==UINT32_MAX);
 model.holding=false;model.lora_receiving=false;
 assert(lora_lock_seconds(model,100000)==UINT32_MAX);
 assert(update(150000,Source::RC2).pll==FacePll::Lock);
 assert(!lora_hold_current(model,150000)&&lora_lock_seconds(model,150000)==UINT32_MAX);
}
