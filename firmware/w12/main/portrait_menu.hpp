// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
namespace w12 {
class PortraitMenu {
public:
 enum Item:uint8_t { Parent, Power, Ble, LoRa, Exit, Profile, Closed=255 };
 enum class Action:uint8_t { None, Page, Parent, Power, Ble, LoRa, Profile };
 Item item=Closed;
 uint8_t progress=0;
 const char* feedback="";
 void reset(bool pressed){*this={};armed_=!pressed;stable_=raw_=pressed;}
 bool busy()const{return raw_||stable_||item!=Closed;}
 void cancel(){item=Closed;progress=0;feedback="";consumed_=true;if(raw_)armed_=false;}
 Action update(bool pressed,uint64_t now,bool lora){
  if(raw_!=pressed){raw_=pressed;edge_=now;}
  if(stable_!=raw_&&now>=edge_&&now-edge_>=40000){
   stable_=raw_;
   if(stable_){down_=edge_;consumed_=!armed_;activity_=now;feedback="";}
   else{
    const bool fire=armed_&&!consumed_;
    armed_=true;consumed_=false;progress=0;activity_=now;
    if(fire){
     if(edge_>=down_&&edge_-down_>=2000000)return select();
     if(item==Closed)return Action::Page;
#ifdef PTOB_HV4_GM
     if(item==Profile)item=Parent;
     else if(item==Exit)item=Profile;
     else
#endif
     item=Item((item+1)%5);
     if(item==LoRa&&!lora)item=Exit;
    }
   }
  }
  if(raw_&&stable_&&armed_&&!consumed_&&now>=down_){
   const auto age=now-down_;
   if(age>=2000000){consumed_=true;progress=0;return select();}
   if(item!=Closed)progress=uint8_t((age/200000)*10);
  }
  if(item!=Closed&&!stable_&&!raw_&&now>=activity_&&now-activity_>=5000000)cancel();
  return Action::None;
 }
private:
 Action select(){
  switch(item){
#ifdef PTOB_HV4_GM
   case Closed:item=Profile;return Action::None;
#else
   case Closed:item=Parent;return Action::None;
#endif
   case Profile:item=Closed;return Action::Profile;
   case Exit:item=Closed;return Action::None;
   case Parent:return Action::Parent;
   case Power:item=Closed;return Action::Power;
   case Ble:return Action::Ble;
   case LoRa:return Action::LoRa;
  }
  return Action::None;
 }
 bool stable_=false,raw_=false,armed_=true,consumed_=false;
 uint64_t edge_=0,down_=0,activity_=0;
};
}
