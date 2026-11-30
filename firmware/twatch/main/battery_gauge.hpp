// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>

namespace watch {
struct BatteryReading {
 int percent=-1, millivolts=-1, raw_percent=-1;
 int status=-1, power=-1, modules=-1, adc=-1, reset=-1;
 unsigned recoveries=0;
};

class BatteryGauge {
 unsigned recoveries=0;
public:
 template<class Read,class Write>
 BatteryReading sample(Read read,Write write) {
  BatteryReading b;
  auto get=[&](uint8_t reg){uint8_t value;return read(reg,value)?int(value):-1;};
  auto enable=[&](uint8_t reg,int mask){
   const int old=get(reg);
   if(old<0||(old&mask))return old;
   return write(reg,uint8_t(old|mask))?get(reg):-1;
  };
  b.recoveries=recoveries;
  b.status=get(0x00); b.power=get(0x01);
  if(b.status<0||!(b.status&8))return b;
  b.modules=enable(0x18,8);
  b.adc=enable(0x30,1);
  b.reset=get(0x17);
  if(b.adc<0||!(b.adc&1))return b;
  // Read high then low to use one latched battery conversion.
  const int hi=get(0x34),lo=get(0x35),ts=get(0x36);
  if(hi<0||lo<0||ts<0)return b;
  // REG34[7:6] and REG36[6] force all ADC slots onto one input.
  // Preserve the power-off sample mode in REG36[7]. Discard pre-repair data.
  if((hi&0xc0)||(ts&0x40)){
   if((hi&0xc0)&&!write(0x34,uint8_t(hi&0x3f)))return b;
   if((ts&0x40)&&!write(0x36,uint8_t(ts&~0x40)))return b;
   const int verify_hi=get(0x34),verify_ts=get(0x36);
   if(verify_hi>=0&&verify_ts>=0&&!(verify_hi&0xc0)&&!(verify_ts&0x40))b.recoveries=++recoveries;
   return b;
  }
  const int mv=((hi&0x3f)<<8)|lo;
  if(mv<2500||mv>4500)return b;
  b.millivolts=mv;
  if(b.modules<0||!(b.modules&8)||b.power<0)return b;
  b.raw_percent=get(0xa4);
  if(b.raw_percent>=0&&b.raw_percent<=100)b.percent=b.raw_percent;
  return b;
 }
};
}
