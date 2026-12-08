// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>

namespace w12 {
class PortraitSaver {
public:
 enum Clock:uint8_t { None, Ble, LoRa };
 struct Source {
  Clock clock=None;
  uint64_t parent=0,parent_boot=0,root=0,root_boot=0,session=0;
  uint32_t epoch=0;
  bool operator==(const Source& b)const{
   return clock==b.clock&&parent==b.parent&&parent_boot==b.parent_boot&&
          root==b.root&&root_boot==b.root_boot&&session==b.session&&epoch==b.epoch;
  }
 };
 bool active()const{return position_>=0;}
 int8_t position()const{return position_;}
 Clock clock()const{return source_.clock;}
 void reset(){source_={};position_=-1;}
 int8_t frame(uint64_t now,const Source& source){
  constexpr uint64_t idle=300000000,move=30000000;
  if(source.clock==None){reset();return -1;}
  if(!(source==source_)||now<since_){source_=source;since_=now;}
  const auto elapsed=now-since_;
  position_=elapsed<idle?-1:int8_t(((elapsed-idle)/move)%4);
  return position_;
 }
private:
 Source source_{};
 uint64_t since_=0;
 int8_t position_=-1;
};
}
