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
 rc_age_sample(&trial,&live,1,true,249999,rc_trial_limit[RC_TRIAL_275]);
 assert(trial.stats.flags==6);
 live=trial.window;
 rc_age_sample(&trial,&live,10,true,249999,rc_trial_limit[RC_TRIAL_275]);
 assert(trial.stats.flags==7);
 rc_age_sample(&trial,&live,20,true,250000,rc_trial_limit[RC_TRIAL_275]);
 assert(trial.stats.flags==6);
 rc_age_sample(&trial,&live,30,true,274999,rc_trial_limit[RC_TRIAL_275]);
 assert(trial.stats.flags==6);
 rc_age_sample(&trial,&live,40,true,275000,rc_trial_limit[RC_TRIAL_275]);
 assert(trial.stats.flags==4 && trial.stats.live_drops==1 && trial.stats.shadow_drops==1);
 assert(trial.stats.live_us==10 && trial.stats.shadow_us==39 && trial.stats.extra_us==29);
 rc_age_sample(&trial,&live,50,false,100000,rc_trial_limit[RC_TRIAL_275]);
 assert(!trial.stats.flags);
 rc_age_sample(&trial,&live,300000,true,100000,rc_trial_limit[RC_TRIAL_275]);
 assert(trial.stats.skipped==1 && trial.stats.observed_us==49);
 struct rc_age_shadow extended={.window=live};
 rc_age_sample(&extended,&live,1,true,299999,rc_trial_limit[RC_TRIAL_300]);
 assert(extended.stats.flags==6 && extended.stats.shadow_limit==300000);
 rc_age_sample(&extended,&live,2,true,300000,rc_trial_limit[RC_TRIAL_300]);
 assert(extended.stats.flags==4 && extended.stats.shadow_drops==1);
 rc_age_sample(&extended,&live,3,false,200000,rc_trial_limit[RC_TRIAL_300]);
 assert(!extended.stats.flags && !extended.stats.live_us);
}
int main(void){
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
