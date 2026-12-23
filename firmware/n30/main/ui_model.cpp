// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Jonathan Yantis.
#include "ui.hpp"
#include "dual_time.hpp"
#include <cstring>
namespace n30 {
bool current(const Model& m,uint64_t now){return now>=m.sampled_us&&now-m.sampled_us<SnapshotMaxUs;}
bool time(const Model& m,uint64_t now,uint64_t& utc){
 if(!current(m,now)||!m.valid||now<m.utc_at_us||now>=m.until_us||m.state==State::Fault||m.state==State::Off||now-m.utc_at_us>UINT64_MAX-m.utc_us)return false;
 utc=m.utc_us+(now-m.utc_at_us);return true;
}
bool saver_time(const Model& m,uint64_t now,uint64_t& utc){return time(m,now,utc)&&m.state==State::Follow&&m.source!=Source::None;}
bool analog_time(const Model& m,uint64_t now,uint64_t& utc){if(m.source==Source::LoRa&&m.state==State::Acquire&&m.lora.metadata_known&&m.lora.watch_valid&&
    m.lora.watch_prediction_n&&m.lora.watch_rms_ns<10000&&m.lora.watch_age_ms<n30_gap_ms(&m.lora))
  return time(m,now,utc);
 return saver_time(m,now,utc)&&(m.locked||m.source==Source::Rc9||corrected_face(m,now));}
bool pps_on(const Model& m,uint64_t now){uint64_t utc;return (!m.mode_pending||m.source==Source::LoRa)&&(m.locked||m.source==Source::Rc9)&&analog_time(m,now,utc)&&utc%1000000<250000;}
bool precision_current(const Model& m,uint64_t now){return current(m,now)&&m.precision.valid&&now<m.precision.until_us;}
void LockTimer::update(Model& m,uint64_t now){
 auto& p=m.precision;
 const bool live=precision_current(m,now)&&p.locked&&p.scope;
 if(!live){active_=false;since_=scope_=0;}
 if(!live||(active_&&(now<last_||now-last_>=SnapshotMaxUs||scope_!=p.scope||boot_!=p.root_boot||epoch_!=p.source_epoch||quality_!=p.quality_scope)))active_=false;
 if(live&&!active_){since_=now;scope_=p.scope;boot_=p.root_boot;epoch_=p.source_epoch;quality_=p.quality_scope;active_=true;}
 p.lock_since_us=since_;p.lock_age_valid=active_;last_=now;
}
void ClockHold::update(const Model& m,View& v,uint64_t now,bool saver_due){
 v.clock_frozen=false;
 if(m.ble_parked&&saved_source_!=Source::LoRa)reset();
 if(v.help||v.blank||v.menu.open||(seen_&&now<observed_)){reset();return;}
 if(saved_&&(!same_zone(m,now)||!same_source(m)))reset();
 // Real user navigation/wake wins immediately. A quality dip may retain an
 // already displayed saver only while the original idle timer still wants it.
 if(saved_&&(v.page!=page_||(saver_&&!saver_due)||(!saver_&&v.saver)))reset();
 if(v.page!=0&&!v.saver&&!(saved_&&saver_&&saver_due)){reset();return;}
 seen_=true;observed_=now;uint64_t utc;
 const bool saver_surface=v.saver||(saved_&&saver_&&saver_due);
 if(saver_surface?saver_time(m,now,utc):analog_time(m,now,utc)){losing_=false;return;}
 if(!saved_)return;
 if(!losing_){losing_=true;loss_at_=now;}
 if(!active(now)){saved_=false;return;}
 v.clock_frozen=true;
 if(saver_){v.saver=true;v.saver_position=position_;}
}
void ClockHold::presented(const Model& m,const View& v,uint64_t now,const uint8_t frame[FrameBytes]){
 uint64_t utc;
 if(v.clock_frozen&&!v.saver&&time(m,now,utc)){
  // A subsequent total loss must retain the last displayed digits. This does
  // not rearm the original grace timer or change the source of time.
  std::memcpy(image_,frame,FrameBytes);return;
 }
 if(!v.help&&!v.blank&&!v.menu.open&&(v.saver||v.page==0)&&!v.clock_frozen&&(v.saver?saver_time(m,now,utc):analog_time(m,now,utc))){
  saved_tz_=m.tz;saved_tz_until_=m.tz_until_us;saved_source_=m.source;
  saved_generation_=m.lora.generation;saved_epoch_=m.lora.capture_epoch;std::memcpy(saved_context_,m.lora.context,16);
  saved_local_=r2_tz_valid(m.tz)&&now<m.tz_until_us;
  std::memcpy(image_,frame,FrameBytes);saved_=true;losing_=false;saver_=v.saver;page_=v.page;position_=v.saver_position;
 }
}
const char* source_name(Source source){
 switch(source){
  case Source::Ble:return "BLE";
  case Source::Rc1:return "RC1";
  case Source::Rc2:return "RC2";
  case Source::Rc3:return "RC3";
  case Source::Rc4:return "RC4";
  case Source::LoRa:return "LOR";
  case Source::Rc9:return "RC9";
  case Source::None:return "--";
 }
 return "--";
}
const char* source_label(const Model& m,uint64_t now){
 uint64_t utc;if((m.mode_pending&&m.source!=Source::LoRa)||!time(m,now,utc))return "WAIT";
 if(m.state==State::Hold)return "HOLD";
 return source_name(m.source);
}
void rotate(uint8_t out[FrameBytes],const uint8_t in[FrameBytes],bool cw){
 std::memset(out,0,FrameBytes);
 for(unsigned y=0;y<Height;y++)for(unsigned x=0;x<Width;x++)if(in[y*8+x/8]&(0x80u>>(x%8))){
  const unsigned nx=cw?127-y:y,ny=cw?x:63-x;
  out[(ny/8)*128+nx]|=uint8_t(1u<<(ny%8));
 }
}
Action Input::update(bool pressed,uint64_t now,View& v){
 Action action=Action::None;
 if(stable_&&armed_&&(v.page!=press_page_||now<down_))cancelled_=true;
 // Classify against the raw edges. A release at1999999us must remain short
 // even though its40ms debounce can finish after the hold threshold.
 const auto hold=[&](){
  consumed_=true;v.help=false;v.menu.hold_percent=0;
  if(!v.menu.open){v.menu.open=true;v.menu.item=uint8_t(menu_next(unsigned(MenuItem::Count)-1,v.menu.enabled));return Action::None;}
  if(!(v.menu.enabled&(1u<<v.menu.item)))return Action::None;
  switch(MenuItem(v.menu.item)){
   case MenuItem::Parent:return Action::ToggleRelayOnly;
   case MenuItem::Power:v.menu.open=false;v.blank=true;return Action::PowerOff;
   case MenuItem::Ble:return Action::ToggleBle;
   case MenuItem::LoRa:return Action::ToggleLoRa;
   case MenuItem::Exit:v.menu.open=false;return Action::None;
   case MenuItem::Count:break;
  }
  return Action::None;
 };
 if(pressed!=raw_){
  // update_saver runs before the debounced press. Preserve the original wake
  // gesture now, before its raw edge makes the saver ineligible.
  if(pressed&&!stable_&&armed_)wake_=wake_||v.saver||v.blank;
  raw_=pressed;changed_=now;if(!pressed)v.menu.hold_percent=0;
 }
 if(now>=changed_&&now-changed_>=40000&&raw_!=stable_){
  stable_=raw_;
  if(stable_){
   if(armed_){down_=changed_;idle_=now;press_page_=v.page;cancelled_=consumed_=false;wake_=wake_||v.saver||v.blank;v.saver=v.blank=false;}
  }else{
   if(armed_&&!consumed_&&!cancelled_){
    if(changed_>=down_&&changed_-down_>=MenuHoldUs)action=hold();
    else if(v.menu.open)v.menu.item=uint8_t(menu_next(v.menu.item,v.menu.enabled));
    else if(!wake_){if(v.help)v.help=false;else v.page=(v.page+1)%PageCount;}
   }
   armed_=true;consumed_=wake_=false;down_=0;idle_=now;
  }
 }
 if(raw_||stable_){idle_=now;v.menu.activity_us=now;}
 else if(now==idle_)v.menu.activity_us=now;
 if(raw_&&stable_&&armed_&&!cancelled_&&!consumed_&&now>=down_){
  const auto duration=now-down_;
  if(v.menu.open)v.menu.hold_percent=uint8_t(duration>=MenuHoldUs?100:duration*100/MenuHoldUs);
  if(duration>=MenuHoldUs)action=hold();
 }
 if(v.menu.open&&!(v.menu.enabled&(1u<<v.menu.item)))v.menu.item=uint8_t(menu_next(v.menu.item,v.menu.enabled));
 const auto idle=now>=v.menu.activity_us?now-v.menu.activity_us:0;
 if(v.menu.open&&!raw_&&!stable_&&idle>=MenuIdleUs)v.menu.open=false;
 v.menu.seconds=uint8_t(idle>=MenuIdleUs?0:(MenuIdleUs-idle+999999)/1000000);
 return action;
}
bool Input::saver_due(uint64_t now,const View& v)const{return !v.blank&&!raw_&&!stable_&&!v.help&&!v.menu.open&&now>=idle_&&now-idle_>=IdleUs;}
void Input::idle(uint64_t now,bool eligible,View& v)const{
 v.saver=eligible&&saver_due(now,v);
 if(saver_due(now,v))v.saver_position=uint8_t(((now-idle_-IdleUs)/MoveUs)%3);
}
void update_saver(Input& input,ClockHold& hold,SaverTimer& timer,const Model& m,View& v,uint64_t now){
 uint64_t utc;input.idle(now,analog_time(m,now,utc),v);
 const bool due=input.saver_due(now,v);
 hold.update(m,v,now,due);
 // A precision dip is not total sync loss. Either live following input keeps
 // this one session alive; raw local HOLD never counts as synchronization.
 const bool synchronized=saver_time(m,now,utc)||(m.ble.following&&ble_time(m,now,utc))||lora_time(m.lora,now,utc);
 timer.update(now,v,synchronized,due);
}
void Activity::update(Model& m,const uint32_t c[8],uint64_t root,uint64_t boot,uint64_t now,bool enabled,bool tx){
 if(!seen_||root!=root_||boot!=boot_||now<last_||!enabled){
  std::memcpy(counts_,c,sizeof counts_);std::memset(until_,0,sizeof until_);seen_=true;
 }
 for(unsigned i=0;i<8;i++){
  // Baseline/reset never animates old history. A snapshot cannot create RF.
  if(enabled&&c[i]>counts_[i])until_[i]=now;
  counts_[i]=c[i];
  m.lamps[i]=enabled&&until_[i]&&now>=until_[i]&&now-until_[i]<250000&&!(now/125000%2)?uint8_t(i==5&&tx?2:1):0;
 }
 root_=root;boot_=boot;last_=now;
}
}
