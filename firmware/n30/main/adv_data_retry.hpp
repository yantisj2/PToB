// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
namespace n30 {
// A failed controller data command never becomes a successful publication.
// Retry only transient controller capacity at the paused capability owner;
// the estimated-relay owner may then cool down the paused advertiser.
class AdvDataRetry {
 uint64_t started_=0,retry_at_=0;unsigned attempts_=0;
 public:
 void reset(){started_=retry_at_=0;attempts_=0;}
 bool expired(uint64_t now)const{return attempts_&&(now<started_||now-started_>=500000);}
 bool ready(uint64_t now)const{return !retry_at_||expired(now)||now>=retry_at_;}
 bool cool_down(uint64_t now){
  if(now>UINT64_MAX-1000000)return false;
  reset();retry_at_=now+1000000;return true;
 }
 bool defer(int result,uint64_t now){
  if(!result){reset();return false;}
  if(result!=0x207||now>UINT64_MAX-100000)return false;
  if(!attempts_)started_=now;
  if(now<started_||now-started_>=500000||++attempts_>=3)return false;
  retry_at_=now+100000;return true;
 }
};
}
