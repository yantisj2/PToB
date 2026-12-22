/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Jonathan Yantis.
 */
#include "rc_boundary.h"
#include "rc_age_shadow.h"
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
static void delivery(bool relay, unsigned hz, unsigned delivered) {
 struct rc_stream_history history={0};
 struct rc_stream_sample sample={0};
 struct r2_link_quality q={0};
 r2_link_quality_bind(&q,11,22,33);
 rc_stream_observe(&history,&sample,&q,11,relay,true,true,0);
 for(unsigned i=1;i<=hz*8;i++){
  uint64_t now=i*(1000000/hz);
  if((i-1)%hz<delivered)assert(r2_link_quality_rx(&q,1,i,now));
  rc_stream_observe(&history,&sample,&q,11,relay,true,true,now);
 }
 const struct rc_stream_row *r=rc_stream_find(&history,11,relay,8000000);
 assert(r && r->delivery_samples==8 && r->delivery==1000*delivered/hz);
 assert(q.view.samples==8 && q.view.delivery_per_mille==r->delivery);
 assert(q.view.poor==(delivered*1000/hz<R2_LINK_LOW));
 /* The independent usable-time gate does not count radio packets. */
 assert(rc_stream_settled(&sample));
}
static void shadow(void) {
 struct rc_age_shadow trial={0};
 struct rc_stream_sample live={0};
 struct rc_stream_history history={0};
 struct r2_link_quality q={0};
 r2_link_quality_bind(&q,1,2,3);
 for(unsigned i=0;i<=16*9;i++){
  struct r2_link_quality copy=q;
  rc_stream_observe(NULL,&trial.window,&copy,1,true,true,true,62500*i);
  assert(!history.clock_seen || history.at<62500*i);
  rc_stream_observe(&history,&live,&q,1,true,i%4!=0,true,62500*i);
 }
 assert(!rc_stream_settled(&live) && rc_stream_settled(&trial.window));
 rc_age_sample(&trial,&live,1,true,249999,RC5_LOCK_US,275000u);
 assert(trial.stats.flags==6);
 live=trial.window;
 rc_age_sample(&trial,&live,10,true,249999,RC5_LOCK_US,275000u);
 assert(trial.stats.flags==7);
 rc_age_sample(&trial,&live,20,true,250000,RC5_LOCK_US,275000u);
 assert(trial.stats.flags==6);
 rc_age_sample(&trial,&live,30,true,274999,RC5_LOCK_US,275000u);
 assert(trial.stats.flags==6);
 rc_age_sample(&trial,&live,40,true,275000,RC5_LOCK_US,275000u);
 assert(trial.stats.flags==4 && trial.stats.live_drops==1 && trial.stats.shadow_drops==1);
 assert(trial.stats.live_us==10 && trial.stats.shadow_us==39 && trial.stats.extra_us==29);
 rc_age_sample(&trial,&live,50,false,100000,RC5_LOCK_US,275000u);
 assert(!trial.stats.flags);
 rc_age_sample(&trial,&live,300000,true,100000,RC5_LOCK_US,275000u);
 assert(trial.stats.skipped==1 && trial.stats.observed_us==49);
 struct rc_age_shadow extended={.window=live};
 rc_age_sample(&extended,&live,1,true,299999,RC5_LOCK_US,300000u);
 assert(extended.stats.flags==6 && extended.stats.shadow_limit==300000);
 rc_age_sample(&extended,&live,2,true,300000,RC5_LOCK_US,300000u);
 assert(extended.stats.flags==4 && extended.stats.shadow_drops==1);
 rc_age_sample(&extended,&live,3,false,200000,RC5_LOCK_US,300000u);
 assert(!extended.stats.flags && !extended.stats.live_us);
}
static void limits(void) {
 struct rc5_state s={.bound=true,.self=2,.routes={.dynamic=true,.count=3}};
 s.routes.node[1]=(struct rc5_node){.depth=1,.transmitter=true};
 s.routes.node[2].parent=1;
 assert(rc_control_limit(RC_TRIAL_275,300000)==275000);
 assert(rc_control_limit(RC_TRIAL_300,300000)==250000);
 assert(rc_control_limit(RC_TRIAL_300,250000)==300000);
#if defined(R2_HT1) && defined(R2_RC_PROFILE)
 assert(rc5_lock_limit(&s)==500000);
#else
 assert(rc5_lock_limit(&s)==250000);
#endif
#if defined(R2_RC_PROFILE)
 struct rc5_clock c={.count=1,.head=1};
 c.map[0]=(struct rc5_map){.anchor_ns=1000000000,.effective=16,.anchor_tick=16,
                           .age_us=200000,.continuous=true};
 struct rc5_stamp st;
#ifdef R2_HT1
 for (unsigned settled=0; settled<2; ++settled) {
  s.continuity=settled;
  assert(rc5_clock_capture(&c,&s,16+299999*16,&st)&&st.age_us==499999&&st.state==RC5_LOCKED);
  assert(rc5_clock_capture(&c,&s,16+300000*16,&st)&&st.age_us==500000&&st.state==RC5_HELD);
  s.self=3;s.routes.count=4;
  s.routes.node[2].depth=2;s.routes.node[2].transmitter=true;
  s.routes.node[3].parent=2;
  assert(rc5_clock_capture(&c,&s,16+424999*16,&st)&&st.age_us==624999&&st.state==RC5_LOCKED);
  assert(rc5_clock_capture(&c,&s,16+425000*16,&st)&&st.age_us==625000&&st.state==RC5_HELD);
  s.routes.node[2].transmitter=false;
  assert(rc5_lock_limit(&s)==(settled?375000:250000));
  s.self=2;s.routes.count=3;
 }
 s.self=1;s.routes.count=2;s.continuity=false;
 assert(rc5_lock_limit(&s)==250000);
#else
 assert(rc5_clock_capture(&c,&s,16+50000*16,&st)&&st.state==RC5_HELD);
#endif
 s.continuity=true;
 assert(rc5_lock_limit(&s)==375000);
 assert(rc5_clock_capture(&c,&s,16+174999*16,&st)&&st.age_us==374999&&st.state==RC5_LOCKED);
 assert(rc5_clock_capture(&c,&s,16+175000*16,&st)&&st.age_us==375000&&st.state==RC5_HELD);
 s.bound=false;assert(rc5_lock_limit(&s)==250000);
 s.continuity=false;
#endif
 s.bound=false;assert(rc5_lock_limit(&s)==250000);
 s.bound=true;s.self=1;assert(rc5_lock_limit(&s)==250000);
 s.self=2;s.routes.count=4;assert(rc5_lock_limit(&s)==250000);
 s.routes.count=3;s.routes.dynamic=false;assert(rc5_lock_limit(&s)==250000);
}
int main(void){
 limits();
 shadow();
 delivery(false,16,16);
 delivery(false,16,8);
 assert(RC5_LOCK_US==250000);
 assert(RC_RELAY_PERIOD_TICKS*125/2==RC_RELAY_PERIOD_NS);
 assert(4*RC_RELAY_SLOT_NS==RC_RELAY_PERIOD_NS);
 run(16,0);run(16,5);
#ifdef R2_RC_DIVERSITY
 assert(RC_RELAY_SID==15 && RC_RELAY_PA_UNITS==25);
 delivery(true,32,16);delivery(true,32,32);delivery(true,32,24);
 run(32,0);run(32,5);run(32,2);
#else
 delivery(true,16,16);delivery(true,16,8);
 assert(RC_RELAY_SID==12 && RC_RELAY_PA_UNITS==50);
#endif
 puts("PASS rate span, loss, replay, cadence and endpoint guards");
}
