/* Copyright 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "ptp_shadow.h"
#include <assert.h>
int main(void){
 struct shadow_map m={0};
 uint64_t t=UINT32_MAX-1000000,ns=1800000000000000000ULL,utc;
 for(int i=1;i<=16;++i){
  assert(shadow_observe(&m,t,t+160000,ns,42));
  assert(shadow_utc(&m,t,&utc)==(i==16));
  t+=3200000;ns+=200000000;
 }
 assert(utc==ns-200000000-37000000000ULL);
 assert(shadow_utc(&m,m.tick+SHADOW_TTL-1,&utc));
 assert(!shadow_utc(&m,m.tick+SHADOW_TTL,&utc));
 assert(shadow_observe(&m,t,t+1,ns,43)&&m.count==1&&m.epoch==2);
 assert(!shadow_observe(&m,t,t+1,ns,43)&&!m.count);
 t+=3200000;ns+=200000000;
 assert(!shadow_observe(&m,t,t+2000000,ns,43));
 assert(shadow_observe(&m,t,t+1000,ns,43));
 assert(!shadow_observe(&m,t+3200000,t+3200001,ns+201000000,43));
 assert(!shadow_utc(&m,t,&utc));
}
