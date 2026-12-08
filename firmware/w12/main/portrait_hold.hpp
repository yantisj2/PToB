// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>

namespace w12 {
// Display time only. Radio permission and clock selection retain their own deadlines.
struct PortraitHold {
 static constexpr uint64_t GraceUs=250000;
 uint64_t since=0;
 bool active=false,visible=false;

 void observe(uint64_t now,bool holding,uint64_t elapsed=0){
  if(!holding){active=visible=false;return;}
  const auto onset=elapsed<=now?now-elapsed:now;
  if(!active||now<since||onset<since)since=onset;
  active=true;visible=now-since>GraceUs;
 }
 bool due(uint64_t now)const{return active&&!visible&&now>=since&&now-since>GraceUs;}
};
}
