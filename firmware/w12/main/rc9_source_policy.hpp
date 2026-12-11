// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
namespace w12 {
struct Rc9SourceDecision {
 bool select_rc8=false,admit_rc9=false;
};

class Rc9AdvertisingHoldoff {
 uint64_t loss_us_=0;
 bool was_locked_=true,holding_=false;

public:
 static constexpr uint64_t DelayUs=90000000;

 bool blocked(uint64_t now,bool ble_lock){
  // Start the same quiet interval if normal BLE is unavailable at startup.
  if(was_locked_&&!ble_lock){
   loss_us_=now;
   holding_=true;
  }
  was_locked_=ble_lock;
  return holding_&&(now<loss_us_||now-loss_us_<DelayUs);
 }
};

// A demand deadline is a real authenticated lease, never a display cache or a
// fresh-now extension. Existing RC9 children retain their source class through
// BLE recovery and RC8 gaps. Qualified normal BLE takes the local display and
// stops new admissions/renewals, allowing the original child leases to drain.
inline Rc9SourceDecision rc9_source(bool ble_lock,bool rc8_current,
 uint64_t client_until,uint64_t now,bool permit=true){
 if(!permit)return {};
 const bool admit=rc8_current&&!ble_lock;
 return {admit||client_until>now,admit};
}
}
