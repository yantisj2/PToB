// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "rc9_source_policy.hpp"
#include <cassert>
int main(){
 using w12::rc9_source;constexpr uint64_t at=1000000,lease=at+360000000;
 auto d=rc9_source(false,true,0,at);assert(d.select_rc8&&d.admit_rc9);
 d=rc9_source(true,true,lease,at);assert(d.select_rc8&&!d.admit_rc9);
 d=rc9_source(true,false,lease,at+100);assert(d.select_rc8&&!d.admit_rc9);
 d=rc9_source(true,true,lease,lease-1);assert(d.select_rc8&&!d.admit_rc9);
 d=rc9_source(true,true,lease,lease);assert(!d.select_rc8&&!d.admit_rc9);
 d=rc9_source(false,false,0,at);assert(!d.select_rc8&&!d.admit_rc9);
 d=rc9_source(false,false,lease,at);assert(d.select_rc8&&!d.admit_rc9);
 d=rc9_source(false,true,lease,at,false);assert(!d.select_rc8&&!d.admit_rc9);

 w12::Rc9AdvertisingHoldoff startup;
 assert(startup.blocked(0,false));
 assert(startup.blocked(w12::Rc9AdvertisingHoldoff::DelayUs-1,false));
 assert(!startup.blocked(w12::Rc9AdvertisingHoldoff::DelayUs,false));

 w12::Rc9AdvertisingHoldoff roaming;
 assert(!roaming.blocked(at-1,true));
 assert(roaming.blocked(at,false));
 const auto retry_at=at+w12::Rc9AdvertisingHoldoff::DelayUs;
 d=rc9_source(false,true,lease,retry_at-1,!roaming.blocked(retry_at-1,false));
 assert(!d.select_rc8&&!d.admit_rc9);
 d=rc9_source(false,true,0,retry_at,!roaming.blocked(retry_at,false));
 assert(d.select_rc8&&d.admit_rc9);
 assert(!roaming.blocked(retry_at+1,true));
 assert(roaming.blocked(retry_at+2,false));
 assert(roaming.blocked(retry_at+3,true));
 assert(roaming.blocked(retry_at+4,false));
 assert(roaming.blocked(retry_at+4+w12::Rc9AdvertisingHoldoff::DelayUs-1,false));
 assert(!roaming.blocked(retry_at+4+w12::Rc9AdvertisingHoldoff::DelayUs,false));
}
