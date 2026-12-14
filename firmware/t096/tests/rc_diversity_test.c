/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Jonathan Yantis.
 */
#include "rc_dynamic.h"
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
static void burst(void) {
 struct rc7_path path={.source_epoch=3,.node={{.id=1,.boot=2,.train=1,.epoch=4}}};
 struct rc5_admission a={.parent_boot=2,.root_boot=2,.root_epoch=3,
    .parent_train=1,.parent_epoch=4,.now_tick=100000,
    .root_lo_ns=999900000,.root_hi_ns=1000100000,.root_expires_ns=2500000000};
 struct r2_group_config g={.psk={1},.id=7,.epoch=1};
 struct rc7_packet p={.origin={.root=1,.boot=2,.epoch=3,.issued=1000000000,
    .expires=2500000000,.utc_offset=-100},.sender=1,.boot=2,.train=1,.epoch=4,.publication=1};
 struct rc7_receiver s={0};
 assert(rc7_bind(&s,&path,5,true,1,&a));
 assert(!rc7_origin_sign(p.proof,&p.origin,&g));
 struct rc7_packet decoded;
 uint8_t wire[190];
 assert(!rc7_encode(wire,&p,&path,&g));
 assert(!rc7_decode(&decoded,wire,sizeof wire,&path,&g));
 assert(!rc7_receive(&s,&decoded,100000,65535,36,100001));
 p.publication=5;
 for(unsigned i=0;i<RC7_REFERENCES;i++){
  p.correction[i]=(struct rc5_correction){.publication=4-i,.event=(uint16_t)(2-i),
   .channel=36,.generation=UINT32_MAX-i,.tx_ns=1000000000+(3-i)*31250000,
   .age_us=249999-i,.bound=RC5_UNKNOWN};
  ++p.count;
  assert(!rc7_encode(wire,&p,&path,&g));
  assert(!rc7_decode(&decoded,wire,sizeof wire,&path,&g));
  assert(decoded.count==i+1 && decoded.origin.utc_offset==-100);
  assert(decoded.correction[i].age_us==249999-i);
 }
 struct rc7_path wrong=path;
 ++wrong.node[0].train;
 assert(rc7_decode(&decoded,wire,sizeof wire,&wrong,&g));
 for(unsigned i=0;i<sizeof wire;i++){
  wire[i]^=1;
  assert(rc7_decode(&decoded,wire,sizeof wire,&path,&g));
  wire[i]^=1;
 }
 assert(!rc7_decode(&decoded,wire,sizeof wire,&path,&g));
 bool recovered=rc7_receive(&s,&decoded,2100000,3,1,2100001);
#ifdef R2_RC_DIVERSITY
 assert(recovered && s.clock.reference.rx==100000 && s.clock.reference.age_us==249996);
 assert(s.clock.reference.parent_tx_ns==1000000000 && s.clock.reference.bound==RC5_UNKNOWN);
 assert(s.clock.reference.generation==UINT32_MAX-3);
 assert(!rc7_receive(&s,&decoded,2100000,3,1,2100002));
 p.correction[3].age_us=250000;
 assert(rc7_encode(wire,&p,&path,&g));
 p.correction[3]=p.correction[2];
 assert(rc7_encode(wire,&p,&path,&g));
#else
 assert(!recovered);
#endif
}
int main(void){
 burst();
 assert(RC5_LOCK_US==250000);
 assert(RC_RELAY_PERIOD_TICKS*125/2==RC_RELAY_PERIOD_NS);
 assert(4*RC_RELAY_SLOT_NS==RC_RELAY_PERIOD_NS);
 run(16,0);run(16,5);
#ifdef R2_RC_DIVERSITY
 assert(RC_RELAY_SID==14 && RC_RELAY_PA_UNITS==25);
 run(32,0);run(32,5);run(32,2);
#else
 assert(RC_RELAY_SID==12 && RC_RELAY_PA_UNITS==50);
#endif
 puts("PASS rate span, loss, replay, cadence and endpoint guards");
}
