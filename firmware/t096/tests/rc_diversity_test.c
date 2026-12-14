/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Jonathan Yantis.
 */
#include "rc_boundary.h"
#include "rc_phase_policy.h"
#include <assert.h>
#include <stdio.h>
static void run(unsigned hz, unsigned skip) {
 struct rc5_rate_fit fit={0};
 struct rc5_reference r={.valid=true};
 uint64_t delta=1000000000/hz;
 unsigned pairs=0;
 for(unsigned i=0;i<512;i++){
  if(skip && i%skip==1)continue;
  r.parent_tx_ns=1000000000+delta*i;
  r.rx=r.parent_tx_ns*2/125;
  bool valid=rc5_rate_add(&fit,&r);
  ++pairs;
  assert(valid==(i*delta>=500000000));
  assert(fit.count<=16 && fit.ns[(fit.head+15)%16]==r.parent_tx_ns);
  if(!valid)continue;
  assert(!fit.ppb);
  uint32_t rms=1;
  assert(rc5_rate_rms(&fit,&rms)&&!rms);
  if(pairs>40)assert(r.parent_tx_ns-fit.ns[fit.head]>=875000000);
  assert(!rc5_rate_add(&fit,&r));
 }
 r.rx+=16000000;
 r.parent_tx_ns+=delta;
 assert(!rc5_rate_add(&fit,&r)&&!fit.valid);
}
int main(void){
 assert(RC5_LOCK_US==250000);
 assert(RC_RELAY_PERIOD_TICKS*125/2==RC_RELAY_PERIOD_NS);
 assert(4*RC_RELAY_SLOT_NS==RC_RELAY_PERIOD_NS);
 run(16,0);run(16,5);
#ifdef R2_RC_DIVERSITY
 assert(RC_RELAY_SID==15 && RC_RELAY_PA_UNITS==25);
 run(32,0);run(32,5);run(32,2);
#else
 assert(RC_RELAY_SID==12 && RC_RELAY_PA_UNITS==50);
#endif
 puts("PASS rate span, loss, replay, cadence and endpoint guards");
}
