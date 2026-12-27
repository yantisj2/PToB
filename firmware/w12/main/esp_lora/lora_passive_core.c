/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
/* ESP receive path from firmware/t096/src/lora_passive_core.c at 42f3da2a.
 * Preserve ESP clock fits independently of Nordic timing calibration. */
#include "lora_passive_core.h"
#include "holdover.h"
#ifdef PTOB_W12_MR_DELAY_NS
#include "mr_recent_rate.h"
#endif
#ifdef PTOB_W12_SR_DELAY_NS
#include "sr_recent_rate.h"
#endif
#include <limits.h>
#include <string.h>
static bool add(uint64_t a,uint64_t b,uint64_t *out){if(a>UINT64_MAX-b)return false;*out=a+b;return true;}
bool lp_replay_admit(const struct lp_replay *r,const struct lp_packet *p){
 if(!r||!p||p->kind!=LP_META||!p->scope.boot||!p->serial)return false;
 if(!r->boot)return true;
 if(p->utc_ns<=r->meta_ns)return false;
 if(p->scope.boot==r->boot)return p->scope.seed==r->seed&&p->serial>r->serial&&p->cursor>=r->cursor;
 for(unsigned i=0;i<LP_RETIRED_BOOTS;i++)if(p->scope.boot==r->retired[i])return false;
 return true;
}
void lp_replay_commit(struct lp_replay *r,const struct lp_packet *p){
 if(r->boot&&r->boot!=p->scope.boot){r->retired[r->next]=r->boot;r->next=(r->next+1)%LP_RETIRED_BOOTS;}
 r->boot=p->scope.boot;r->meta_ns=p->utc_ns;r->seed=p->scope.seed;r->cursor=p->cursor;r->serial=p->serial;
}
void lp_rx_clear(struct lp_rx *r){if(r)memset(r,0,sizeof *r);}
bool lp_age_admit(const struct lp_age *a,uint64_t event,uint64_t now,uint64_t *age){
 if(!a||!age||!a->source_bound_known||now>=a->valid_until_us||a->lower_ns>a->upper_ns||
 event<a->source_error_ns||event>UINT64_MAX-a->source_error_ns||
 event+a->source_error_ns>a->lower_ns||a->upper_ns<event-a->source_error_ns)return false;
 uint64_t ns=a->upper_ns-(event-a->source_error_ns);if(ns>UINT64_C(10000000000))return false;
 *age=(ns+999)/1000;return true;
}
static void pending_clear(struct lp_rx *r){r->pending=r->hint=r->prediction=false;}
static void withdraw(struct lp_rx *r,bool keep_display){
 if(!keep_display)r->display_valid=r->display_acquiring=false;
 pending_clear(r);r->have_pair=r->trained=r->bounded=r->hold_selected=false;r->physical_deadline_us=0;r->model_accepted=0;
 r->fit_count=0;r->meta_deadline_us=r->tz_deadline_us=0;
}
bool lp_rx_meta(struct lp_rx *r,const struct lp_packet *p,const struct r2_group_config *g,const struct lp_age *a,uint64_t event,uint64_t now){
 if(!r||!p||p->kind!=LP_META||!p->serial||event>UINT64_MAX-LP_LEASE_US||
 now<event||now-event>LP_META_PROCESS_US||p->schedule!=LP_SCHEDULE)return false;
 uint8_t context[16];if(lp_context(context,&p->scope,p->schedule,g))return false;
 bool same=r->cached&&memcmp(context,r->context,16)==0;
 /* Within one physical boot the public seed/cursor cannot roll back.
  * Unknown-age new contexts remain observational and cannot replace a live grant. */
 uint64_t age=0;bool bounded=lp_age_admit(a,p->utc_ns,now,&age);
 if(r->cached&&(!same&&r->bounded&&!bounded))return false;
 if(same&&p->serial<=r->serial)return false;
 if(r->cached&&(p->scope.emitter!=r->scope.emitter||p->scope.seed!=r->scope.seed||p->cursor<r->highest||p->utc_ns<=r->last_meta_ns)){
#ifdef R2_LORA_PASSIVE_SLOW
  if(p->scope.emitter==r->scope.emitter&&p->scope.boot==r->scope.boot)return false;
#else
  if(p->scope.emitter!=r->scope.emitter||p->scope.boot==r->scope.boot)return false;
#endif
 }
 if(r->cached&&!same&&p->scope.emitter==r->scope.emitter&&p->scope.boot==r->scope.boot&&
    (p->scope.stream<=r->scope.stream||(p->scope.root_boot==r->scope.root_boot&&p->scope.epoch<r->scope.epoch)))return false;
 if(same&&p->cursor<r->highest)return false;
 if(!same){withdraw(r,
#ifdef R2_LORA_PASSIVE_SLOW
  r->cached&&p->time_valid&&p->scope.emitter==r->scope.emitter&&p->scope.boot==r->scope.boot
#else
  false
#endif
 );r->last_tick=r->last_tx_ns=r->last_epoch=0;r->highest=p->cursor;r->scope=p->scope;memcpy(r->context,context,16);
#if !defined(R2_LORA_FIXED500_EXPERIMENT) || defined(R2_LORA_LR62)
  if(lp_hop_order(r->order,p->scope.seed))return false;
#endif
 }
 r->cached=true;r->serial=p->serial;r->bounded=bounded;r->last_meta_ns=p->utc_ns;
#ifdef R2_LORA_FIXED500_EXPERIMENT
 r->meta_cursor=p->cursor;
#endif
 if(!add(event,LP_LEASE_US,&r->observed_deadline_us))return false;
 r->meta_deadline_us=r->tz_deadline_us=0;
 if(bounded){
  if(age>=LP_LEASE_US||!add(now,LP_LEASE_US-age,&r->meta_deadline_us))return false;
  if(r->meta_deadline_us>a->valid_until_us)r->meta_deadline_us=a->valid_until_us;
  r->tz_deadline_us=r->meta_deadline_us;
 }
 r->tz=p->tz;
 if(!p->time_valid)withdraw(r,false);
 return true;
}
bool lp_rx_hint(struct lp_rx *r,const struct lp_packet *p,uint64_t end,uint64_t now){
 if(!r||!p||!r->cached||(p->kind!=LP_META&&p->kind!=LP_DISC)||p->schedule!=LP_SCHEDULE||
 now<end||now-end>LP_CONTROL_PROCESS_US||now>=r->observed_deadline_us||p->cursor<r->highest)return false;
 pending_clear(r);
 if(!p->time_valid){withdraw(r,false);return true;}
 if(!p->has_pair)return true;
 uint64_t at;if(!add(end,(uint64_t)p->delay_10ms*10000,&at)||at<250000||now>UINT64_MAX-25000||now+25000>at-250000)return false;
 r->hint=true;r->hint_cursor=p->cursor;r->hint_us=at;return true;
}
bool lp_rx_sync(struct lp_rx *r,uint32_t cursor,uint64_t tick,uint64_t epoch,uint64_t event,uint64_t now){
#ifdef R2_LORA_FIXED500_EXPERIMENT
 /* Continuous fixed-channel RX reacquires a lost pair without a hint.
  * Authentication precedes this call; the existing META lease is not renewed. */
 if(!r||!r->cached||!epoch||event>UINT64_MAX-LP_HOLD_US||cursor<r->highest||
    ((uint64_t)cursor-r->highest>32&&(cursor<r->meta_cursor||(uint64_t)cursor-r->meta_cursor>32))||
    now<event||now-event>LP_SYNC_PROCESS_US||!lp_tracking(r,now,epoch)){
  if(r)pending_clear(r);
  return false;
 }
#else
 uint64_t window=r&&r->prediction?LP_PREDICT_HEADER_WINDOW_US:LP_HEADER_WINDOW_US;
 if(!r||!r->cached||!r->hint||!epoch||event>UINT64_MAX-LP_HOLD_US||cursor!=r->hint_cursor||cursor<r->highest||
 event+window<r->hint_us||event>r->hint_us+window||now<event||now-event>LP_SYNC_PROCESS_US||now>=r->observed_deadline_us){
  if(r)pending_clear(r);
  return false;
 }
#endif
 r->pending=true;r->hint=false;
#ifdef R2_LORA_PASSIVE_SLOW
 r->prediction=false;
#endif
 r->pending_cursor=cursor;r->pending_tick=tick;
 r->pending_epoch=epoch;r->pending_us=event;r->pending_deadline_us=event+LP_PENDING_US;
 return true;
}
#ifdef R2_LORA_PASSIVE_SLOW
/* Sparse LoRa adaptation of the shared HOLD selector. Pair slopes use real
 * physical observations and at least60s separation. Select medians by bounded
 * repeated scans rather than allocating a120-slope array on the2KiB worker.
 * Frequency is local-minus-remote ppb, opposite the LoRa correction multiplier.
 * These internal agreement guards are not independently measured uncertainty. */
static bool hold_slope(const struct lp_rx *r,unsigned i,unsigned j,int32_t *rate){
 uint64_t dt=r->fit[j].tick-r->fit[i].tick;
 if(dt<LP_ESTIMATE_INTERVAL(60000000)*16)return false;
 uint64_t nominal=dt*125/2,remote=r->fit[j].tx_ns-r->fit[i].tx_ns;
 if(!remote||remote>INT64_MAX)return false;
 int64_t error=(int64_t)nominal-(int64_t)remote;
 if(r2_hold_abs(error)>nominal/10000)return false;
 int64_t ppb=error*INT64_C(1000000000)/(int64_t)remote;
 if(ppb< -100000||ppb>100000)return false;
 *rate=(int32_t)ppb;return true;
}
static int32_t hold_order(const struct lp_rx *r,unsigned first,unsigned rank,int32_t center,bool deviation){
 int32_t lo=deviation?0:-100000,hi=deviation?200000:100000;
 while(lo<hi){
  int32_t middle=lo+(hi-lo)/2;unsigned count=0;
  for(unsigned i=first;i<r->fit_count;i++)for(unsigned j=i+1;j<r->fit_count;j++){
   int32_t rate;if(!hold_slope(r,i,j,&rate))continue;
   int32_t value=deviation?(int32_t)r2_hold_abs((int64_t)rate-center):rate;
   if(value<=middle)++count;
  }
  if(count>rank)hi=middle;else lo=middle+1;
 }
 return lo;
}
static struct r2_hold_fit hold_sparse_fit(const struct lp_rx *r,unsigned seconds){
 struct r2_hold_fit f={.guard=UINT32_MAX};unsigned first=0,n=r->fit_count;
 while(first<n&&r->fit[n-1].tick-r->fit[first].tick>(uint64_t)seconds*R2_CAPTURE_HZ)++first;
 if(first==n)return f;
 f.points=(uint16_t)(n-first);f.span_ms=(uint32_t)((r->fit[n-1].tick-r->fit[first].tick)/16000);
 if(f.points<4||f.span_ms<seconds*850)return f;
 for(unsigned i=first;i<n;i++)for(unsigned j=i+1;j<n;j++){
  int32_t rate;if(hold_slope(r,i,j,&rate))++f.pairs;
 }
 if(f.pairs<8)return f;
 f.rate=hold_order(r,first,(f.pairs-1)/2,0,false);
 uint32_t spread=(uint32_t)hold_order(r,first,(f.pairs-1)/2,f.rate,true);
 f.guard=3*spread+1;return f;
}
static void hold_sparse_select(struct lp_rx *r){
 struct r2_hold_fit short_fit=hold_sparse_fit(r,LP_TRAIN_US/1000000),long_fit=hold_sparse_fit(r,LP_WINDOW_US/1000000);
 r->hold_short_ppb=short_fit.rate;r->hold_long_ppb=long_fit.rate;
 r->hold_short_guard=short_fit.guard;r->hold_long_guard=long_fit.guard;
 struct rc5_map baseline;
 if(!r2_hold_from_lora(r->last_tick,r->last_tx_ns,r->baseline_rate_ppb,&baseline))return;
 uint64_t span=(r->fit[r->fit_count-1].tick-r->fit[0].tick)/16;
 uint64_t guard=((uint64_t)r->rms_ns*3000000+span-1)/span;
 int32_t selected=r2_hold_consensus(baseline.ppb,guard<UINT32_MAX?(uint32_t)guard:UINT32_MAX,
  &short_fit,&long_fit,&r->hold_selected);
 if(r->hold_selected){
  int64_t correction=-(int64_t)selected*INT64_C(1000000000)/(INT64_C(1000000000)+selected);
  if(correction< -100000||correction>100000)r->hold_selected=false;
  else r->rate_ppb=(int32_t)correction;
 }
}
static int64_t hold_phase_residual(const struct lp_rx *r,unsigned i){
 uint64_t predicted;
 if(!r2_hold_lora_project(r->last_tick,r->fit[i].tick,r->fit[i].tx_ns,r->rate_ppb,0,&predicted))return INT64_MAX;
 return predicted>=r->last_tx_ns?(int64_t)(predicted-r->last_tx_ns):-(int64_t)(r->last_tx_ns-predicted);
}
static void hold_phase_fit(struct lp_rx *r){
 int32_t lo=INT32_MIN,hi=INT32_MAX;
 while(lo<hi){
  int32_t middle=(int32_t)((int64_t)lo+((int64_t)hi-lo)/2);unsigned count=0;
  for(unsigned i=0;i<r->fit_count;i++)if(hold_phase_residual(r,i)<=middle)++count;
  if(count>(r->fit_count-1u)/2)hi=middle;else lo=middle+1;
 }
 r->phase_offset_ns=lo;
}
#ifdef R2_LORA_FIXED500_RX_REFINEMENT
/* Four contiguous Fixed500 samples cover 90 s on LR or 45 s on MR. Long secants
 * limit timestamp noise, and the two prior one-step predictions test the
 * short fit before it can replace the ordinary phase and rate. */
struct lp_recent_fit {uint64_t tick,ns;int32_t rate;};
static int32_t recent_slope(const struct lp_pair *a,const struct lp_pair *b){
 int64_t ticks=(int64_t)(b->tick-a->tick);
 uint64_t elapsed=b->tx_ns-a->tx_ns;
 if(elapsed>INT64_MAX)return INT32_MAX;
 int64_t error=(int64_t)elapsed-ticks*125/2;
 if(r2_hold_abs(error)>(uint64_t)ticks/160)return INT32_MAX;
 int64_t scaled=error*(int64_t)R2_CAPTURE_HZ;
 return (int32_t)((scaled+(scaled<0?-ticks/2:ticks/2))/ticks);
}
static bool recent_fit(const struct lp_pair *p,struct lp_recent_fit *fit){
 for(unsigned i=1;i<4;i++){
  uint64_t gap=p[i].tick-p[i-1].tick;
  if(gap<LP_ESTIMATE_INTERVAL(25000000)*16||gap>LP_ESTIMATE_INTERVAL(35000000)*16)return false;
 }
 int32_t a=recent_slope(p,p+2),b=recent_slope(p,p+3),c=recent_slope(p+1,p+3);
 int32_t minimum=a<b?a:b,maximum=a>b?a:b;
 if(c<minimum)minimum=c;
 if(c>maximum)maximum=c;
 if(maximum>100000||minimum< -100000||maximum-minimum>90)return false;
 int32_t rate=a+b+c-minimum-maximum;
 uint64_t projection[4];
 for(unsigned i=0;i<4;i++){
  uint64_t value;
  if(!r2_hold_lora_project(p[3].tick,p[i].tick,p[i].tx_ns,rate,0,&value))return false;
  unsigned j=i;
  while(j&&projection[j-1]>value){projection[j]=projection[j-1];--j;}
  projection[j]=value;
 }
 *fit=(struct lp_recent_fit){p[3].tick,projection[1]+(projection[2]-projection[1])/2,rate};
 return true;
}
static uint64_t recent_distance(uint64_t a,uint64_t b){return a>=b?a-b:b-a;}
static void hold_recent_select(struct lp_rx *r){
 if(r->fit_count<6)return;
 const struct lp_pair *p=r->fit+r->fit_count-6;
 struct lp_recent_fit current,prior;
 if(!recent_fit(p+2,&current)||r2_hold_abs(current.rate-r->rate_ppb)>150)return;
 uint64_t past_error=0;
 for(unsigned i=0;i<2;i++){
  uint64_t prediction;
  if(!recent_fit(p+i,&prior)||
     !r2_hold_lora_project(p[4+i].tick,prior.tick,prior.ns,prior.rate,0,&prediction))return;
  uint64_t error=recent_distance(prediction,p[4+i].tx_ns);
  if(error>2500)return;
  if(error>past_error)past_error=error;
 }
 uint64_t phase=recent_distance(current.ns,r->last_tx_ns);
 if(phase>10000)return;
 uint64_t horizon=current.tick+LP_BEAT_US*16,standard,short_term;
 if(horizon<current.tick||
    !r2_hold_lora_project(horizon,r->last_tick,r->last_tx_ns,r->rate_ppb,0,&standard)||
    !r2_hold_lora_project(horizon,current.tick,current.ns,current.rate,0,&short_term))return;
 int64_t difference=short_term>=standard?(int64_t)(short_term-standard):-(int64_t)(standard-short_term);
 uint64_t separation=r2_hold_abs(difference-r->phase_offset_ns);
 if(separation<1200||separation<2*past_error)return;
 r->rate_ppb=current.rate;
 r->phase_offset_ns=current.ns>=r->last_tx_ns?(int32_t)phase:-(int32_t)phase;
 r->adaptive_hold_selected=true;
}
#endif
#endif
#ifdef R2_LORA_LR62
#include "lr62_fit.h"
#ifdef PTOB_W12_LR_TRIM_HZ
#include "lr_recent_rate.h"
#endif
#endif
static void fit(struct lp_rx *r,uint64_t tick,uint64_t ns){
 /* Spacing of 20 s (LR) or 10 s (MR) bounds the fit to 16 points. Every
  * physical pair is still counted; discarding a fit candidate never renews it. */
 unsigned n=r->fit_count;
 if(LP_LR62&&n&&tick-r->fit[n-1].tick>=LP_HOLD_US*16){
  n=r->fit_count=r->model_accepted=0;
 }
 if(n&&(tick<=r->fit[n-1].tick||ns<=r->fit[n-1].tx_ns)){r->fit_count=0;n=0;}
 uint64_t window=LP_WINDOW_US;
#ifdef R2_T096_TIMING_TRIAL
 /* A gap cannot extend a history that the ordinary fit would retire. */
 if(LP_SR)for(unsigned i=0;i<n;i++){
  uint64_t next=i+1<n?r->fit[i+1].tick:tick;
  if(next-r->fit[i].tick>LP_CADENCE_BOUND_US*16){window=10*LP_BEAT_US;break;}
 }
#endif
 while(n&&tick-r->fit[0].tick>window*16){memmove(r->fit,r->fit+1,(n-1)*sizeof r->fit[0]);--n;}
 if(n&&tick-r->fit[n-1].tick<LP_ESTIMATE_INTERVAL(20000000)*16){
  r->fit_count=(uint8_t)n;
#ifdef R2_LORA_PASSIVE_SLOW
  /* FOLLOW has advanced the raw anchor even when this physical pair is too
   * close to enter history. Express the retained fit at that new anchor. */
#ifdef R2_LORA_FIXED500_RX_REFINEMENT
  if(r->trained&&r->adaptive_hold_selected){
   r->adaptive_hold_selected=false;r->rate_ppb=r->baseline_rate_ppb;r->hold_selected=false;
   hold_sparse_select(r);
  }
#endif
  if(r->trained)hold_phase_fit(r);
#endif
  return;
 }
 if(n==LP_FIT_CAPACITY){memmove(r->fit,r->fit+1,(--n)*sizeof r->fit[0]);}
 r->fit[n++]=(struct lp_pair){tick,ns};r->fit_count=(uint8_t)n;r->trained=r->hold_selected=false;
#ifdef R2_LORA_FIXED500_RX_REFINEMENT
 r->adaptive_hold_selected=false;
#endif
#ifdef R2_LORA_LR62
 if(LP_LR62){
  r->trained=lr62_fit(r,r->fit+(n>5?n-5:0),n);
  if(r->trained)r->baseline_rate_ppb=r->rate_ppb;
#ifdef PTOB_W12_LR_TRIM_HZ
  // Keep training, acquisition, long-fit RMS and expiry unchanged.
  if(r->trained&&n>=W12_LR_POINTS)
   (void)w12_lr_rate(r->fit+n-W12_LR_POINTS,&r->rate_ppb,&r->phase_offset_ns);
#endif
  return;
 }
#endif
 if(n<4||tick-r->fit[0].tick<LP_TRAIN_US*16)return;
 double sx=0,sy=0,sxx=0,sxy=0;
 for(unsigned i=0;i<n;i++){
  double x=(double)(r->fit[i].tick-r->fit[0].tick)/16.0;
  double y=(double)(r->fit[i].tx_ns-r->fit[0].tx_ns)-x*1000.0;
  sx+=x;sy+=y;sxx+=x*x;sxy+=x*y;
 }
 double d=n*sxx-sx*sx;if(d<=0)return;
 double slope=(n*sxy-sx*sy)/d,rate=slope*1000000.0;
 if(rate < -100000.0||rate>100000.0)return;
 double intercept=(sy-slope*sx)/n,variance=0;
 for(unsigned i=0;i<n;i++){
  double x=(double)(r->fit[i].tick-r->fit[0].tick)/16.0;
  double error=(double)(r->fit[i].tx_ns-r->fit[0].tx_ns)-x*1000.0-intercept-slope*x;
  variance+=error*error;
 }
 variance/=n;
 /* Integer ceiling square root: consistency diagnostic only. */
 if(variance>UINT32_MAX*(double)UINT32_MAX)return;
 uint32_t lo=0,hi=UINT32_MAX;
 while(lo<hi){uint32_t mid=lo+(uint32_t)(((uint64_t)hi-lo+1)/2);
  if((double)mid*mid<=variance)lo=mid;else hi=mid-1;}
 r->rms_ns=lo==UINT32_MAX?lo:lo+1;r->rate_ppb=r->baseline_rate_ppb=(int32_t)rate;r->trained=true;
#ifdef R2_LORA_PASSIVE_SLOW
 hold_sparse_select(r);
#ifdef R2_T096_TIMING_TRIAL
 /* Use the fitted endpoint only for a full contiguous SR history. Retain
  * the robust phase on noisy fits, sparse rates and after missed pairs. */
 if(LP_SR&&window==LP_WINDOW_US&&n==LP_FIT_CAPACITY&&!r->hold_selected&&r->rms_ns<=1000){
  double x=(double)(tick-r->fit[0].tick)/16.0;
  double phase=intercept+slope*x-((double)(ns-r->fit[0].tx_ns)-x*1000.0);
  r->phase_offset_ns=(int32_t)phase;
 }else
#endif
 hold_phase_fit(r);
#ifdef R2_LORA_FIXED500_RX_REFINEMENT
 hold_recent_select(r);
#endif
#ifdef PTOB_W12_SR_DELAY_NS
 if(LP_SCHEDULE==10&&n>=W12_SR_POINTS&&
    w12_sr_rate(r->fit+n-W12_SR_POINTS,&r->rate_ppb,&r->phase_offset_ns)){
  r->hold_selected=false;
#ifdef R2_LORA_FIXED500_RX_REFINEMENT
  r->adaptive_hold_selected=false;
#endif
 }
#endif
#ifdef PTOB_W12_MR_DELAY_NS
 /* Keep the original training gate and long-fit RMS diagnostic. The
  * delivered phase still slews in lp_rx_discipline. */
 if(LP_SCHEDULE==9&&n>=W12_MR_POINTS&&
    w12_mr_rate(r->fit+n-W12_MR_POINTS,&r->rate_ppb,&r->phase_offset_ns)){
  r->hold_selected=false;
#ifdef R2_LORA_FIXED500_RX_REFINEMENT
  r->adaptive_hold_selected=false;
#endif
 }
#endif
#endif
}
bool lp_rx_follow(struct lp_rx *r,const struct lp_packet *p,const struct lp_age *a,uint64_t epoch,uint64_t now){
 if(!r||!p||p->kind!=LP_FOLLOW||p->schedule!=LP_SCHEDULE||!r->pending||p->cursor!=r->pending_cursor||epoch!=r->pending_epoch||
 now<r->pending_us||now>=r->pending_deadline_us||!lp_tracking(r,now,epoch)){if(r){++r->rejected;pending_clear(r);}return false;}
 uint64_t age;bool bounded=lp_age_admit(a,p->utc_ns,now,&age);
 uint64_t model_ns=p->utc_ns;
#ifdef R2_LORA_FIXED500_EXPERIMENT
 /* Apply the independently frozen prior to the actual model input, before
  * fitting or delivered-map publication. Authentication/freshness use the
  * original packet; the correction creates no new source authority. */
 if(LP_FIXED_EVENT_DELAY_NS<0){
  uint64_t magnitude=(uint64_t)-LP_FIXED_EVENT_DELAY_NS;
  if(model_ns<magnitude){++r->rejected;pending_clear(r);return false;}
  model_ns-=magnitude;
 }else if(!add(model_ns,(uint64_t)LP_FIXED_EVENT_DELAY_NS,&model_ns)){
  ++r->rejected;pending_clear(r);return false;
 }
#endif
 if(r->last_tick&&(p->cursor<=r->highest||model_ns<=r->last_tx_ns||
    (epoch==r->last_epoch&&r->pending_tick<=r->last_tick))){++r->rejected;pending_clear(r);return false;}
 r->physical_deadline_us=r->pending_us+LP_HOLD_US;
 if(now>=r->physical_deadline_us){pending_clear(r);return false;}
 if(epoch!=r->last_epoch){r->fit_count=0;if(epoch!=r->display_epoch)r->display_valid=r->display_acquiring=false;}
 r->last_tick=r->pending_tick;r->last_tx_ns=model_ns;r->last_us=r->pending_us;
 r->highest=p->cursor;r->have_pair=true;r->bounded=r->bounded&&bounded;r->last_epoch=epoch;
 fit(r,r->last_tick,r->last_tx_ns);
 if(r->trained){
#ifndef R2_LORA_PASSIVE_SLOW
  r->display_tick=r->last_tick;r->display_ns=r->last_tx_ns;
  r->display_us=r->last_us;r->display_epoch=r->last_epoch;r->display_rate_ppb=r->rate_ppb;r->display_valid=true;r->display_acquiring=false;}
#else
  /* The native owner commits this causal fit at an actual current capture.
   * Do not step the delivered phase to the newest noisy raw observation. */
 }
#endif
#ifdef R2_LORA_PASSIVE_SLOW
 else if(!r->display_valid){
  r->display_tick=r->last_tick;r->display_ns=r->last_tx_ns;r->display_us=r->last_us;
  r->display_epoch=r->last_epoch;r->display_rate_ppb=0;r->display_valid=r->display_acquiring=true;
 }
#endif
 ++r->accepted;
 r->pending=false;r->prediction=true;r->hint=true;r->hint_cursor=p->cursor+2;r->hint_us=r->pending_us+LP_BEAT_US;
 return true;
}
#if defined(R2_LORA_PASSIVE_SLOW) && defined(R2_LORA_FIXED500_EXPERIMENT)
/* This second receiver belongs only to the human watch. The live receiver
 * above retains its original META/physical deadlines and all callers. */
bool lp_rx_watch_sync(struct lp_rx *r,uint32_t cursor,uint64_t tick,uint64_t epoch,uint64_t event,uint64_t now){
 if(!r||!r->cached||!epoch||!tick||event>UINT64_MAX-LP_HOLD_US||cursor<r->highest||
    ((uint64_t)cursor-r->highest>32&&(cursor<r->meta_cursor||(uint64_t)cursor-r->meta_cursor>32))||
    now<event||now-event>LP_SYNC_PROCESS_US){if(r)pending_clear(r);return false;}
 r->pending=true;r->hint=r->prediction=false;r->pending_cursor=cursor;
 r->pending_tick=tick;r->pending_epoch=epoch;r->pending_us=event;r->pending_deadline_us=event+LP_PENDING_US;
 return true;
}
bool lp_rx_watch_follow(struct lp_rx *r,const struct lp_packet *p,uint64_t epoch,uint64_t now){
 if(!r||!p||p->kind!=LP_FOLLOW||p->schedule!=LP_SCHEDULE||!r->pending||p->cursor!=r->pending_cursor||epoch!=r->pending_epoch||
 now<r->pending_us||now>=r->pending_deadline_us){if(r){++r->rejected;pending_clear(r);}return false;}
 /* An observation cannot issue an independently bounded source grant. */
 bool bounded=false;
 uint64_t model_ns=p->utc_ns;
#ifdef R2_LORA_FIXED500_EXPERIMENT
 /* Apply the independently frozen prior to the actual model input, before
  * fitting or delivered-map publication. Authentication/freshness use the
  * original packet; the correction creates no new source authority. */
 if(LP_FIXED_EVENT_DELAY_NS<0){
  uint64_t magnitude=(uint64_t)-LP_FIXED_EVENT_DELAY_NS;
  if(model_ns<magnitude){++r->rejected;pending_clear(r);return false;}
  model_ns-=magnitude;
 }else if(!add(model_ns,(uint64_t)LP_FIXED_EVENT_DELAY_NS,&model_ns)){
  ++r->rejected;pending_clear(r);return false;
 }
#endif
 if(r->last_tick&&(p->cursor<=r->highest||model_ns<=r->last_tx_ns||
    (epoch==r->last_epoch&&r->pending_tick<=r->last_tick))){++r->rejected;pending_clear(r);return false;}
 r->physical_deadline_us=r->pending_us+LP_HOLD_US;
 if(now>=r->physical_deadline_us){pending_clear(r);return false;}
 if(epoch!=r->last_epoch){r->fit_count=0;if(epoch!=r->display_epoch)r->display_valid=r->display_acquiring=false;}
 r->last_tick=r->pending_tick;r->last_tx_ns=model_ns;r->last_us=r->pending_us;
 r->highest=p->cursor;r->have_pair=true;r->bounded=r->bounded&&bounded;r->last_epoch=epoch;
 fit(r,r->last_tick,r->last_tx_ns);
 if(r->trained){
#ifndef R2_LORA_PASSIVE_SLOW
  r->display_tick=r->last_tick;r->display_ns=r->last_tx_ns;
  r->display_us=r->last_us;r->display_epoch=r->last_epoch;r->display_rate_ppb=r->rate_ppb;r->display_valid=true;r->display_acquiring=false;}
#else
  /* The native owner commits this causal fit at an actual current capture.
   * Do not step the delivered phase to the newest noisy raw observation. */
 }
#endif
#ifdef R2_LORA_PASSIVE_SLOW
 else if(!r->display_valid){
  r->display_tick=r->last_tick;r->display_ns=r->last_tx_ns;r->display_us=r->last_us;
  r->display_epoch=r->last_epoch;r->display_rate_ppb=0;r->display_valid=r->display_acquiring=true;
 }
#endif
 ++r->accepted;
 r->pending=false;r->prediction=true;r->hint=true;r->hint_cursor=p->cursor+2;r->hint_us=r->pending_us+LP_BEAT_US;
 return true;
}
#endif

bool lp_rx_discipline(struct lp_rx *r,uint64_t tick,uint64_t epoch,uint64_t now){
 if(!r||!r->trained||!r->have_pair||epoch!=r->last_epoch||tick<r->last_tick||
    now<r->last_us||now>=r->physical_deadline_us||r->model_accepted==r->accepted)return false;
 uint64_t phase,target,previous;
 if(r->phase_offset_ns<0){uint64_t offset=(uint64_t)(-(int64_t)r->phase_offset_ns);if(r->last_tx_ns<offset)return false;phase=r->last_tx_ns-offset;}
 else{if(r->last_tx_ns>UINT64_MAX-(uint32_t)r->phase_offset_ns)return false;phase=r->last_tx_ns+(uint32_t)r->phase_offset_ns;}
 if(!r2_hold_lora_project(tick,r->last_tick,phase,r->rate_ppb,0,&target))return false;
 int32_t slew=0;
 if(r->display_valid&&!r->display_acquiring&&r->display_epoch==epoch&&
    r2_hold_lora_project(tick,r->display_tick,r->display_ns,r->display_rate_ppb,r->display_phase_ns,&previous)){
  int64_t difference=target>=previous?(int64_t)(target-previous):-(int64_t)(previous-target);
  /* Larger discontinuities reacquire rather than hiding a clock error in an
   * unbounded slew. This threshold does not filter measurements or tails. */
  if(r2_hold_abs(difference)<=1000000){slew=(int32_t)difference;target=previous;}
 }
 r->display_tick=tick;r->display_ns=target;r->display_rate_ppb=r->rate_ppb;r->display_phase_ns=slew;
 r->display_epoch=epoch;r->display_us=r->last_us;r->display_valid=true;r->display_acquiring=false;
 r->model_accepted=r->accepted;return true;
}
void lp_rx_expire(struct lp_rx *r,uint64_t now){
 if(!r)return;
 if(r->pending&&now>=r->pending_deadline_us){++r->missing;pending_clear(r);}
 if(r->hint&&now>r->hint_us+(r->prediction?LP_PREDICT_HINT_RETIRE_US:LP_HINT_RETIRE_US)){++r->missing;pending_clear(r);}
 if(r->have_pair&&now>=r->physical_deadline_us){r->have_pair=r->trained=false;
#ifndef R2_LORA_PASSIVE_SLOW
 r->fit_count=0;
#endif
 }
 if(r->cached&&!lp_tracking(r,now,r->last_epoch))withdraw(r,
#ifdef R2_LORA_PASSIVE_SLOW
 true /* META loss expires authority, not the explicitly stale human watch. */
#else
 false
#endif
 ); /* Keep replay/context floors. */
 if(r->bounded&&now>=r->meta_deadline_us){r->bounded=false;r->meta_deadline_us=r->tz_deadline_us=0;}
}
bool lp_rx_estimate(const struct lp_rx *r,uint64_t tick,uint64_t epoch,uint64_t now,uint64_t *ns){
 if(!r||!ns||!r->have_pair||!r->trained||epoch!=r->last_epoch||now>=r->physical_deadline_us||
 !lp_tracking(r,now,epoch)||tick<r->last_tick||tick-r->last_tick>LP_HOLD_US*16)return false;
#ifdef R2_LORA_PASSIVE_SLOW
 return r->display_valid&&!r->display_acquiring&&r->display_epoch==epoch&&r->model_accepted==r->accepted&&
  r2_hold_lora_project(tick,r->display_tick,r->display_ns,r->display_rate_ppb,r->display_phase_ns,ns);
#else
 uint64_t delta=tick-r->last_tick;
 int64_t nominal=(int64_t)(delta*125/2),correction=(int64_t)delta*r->rate_ppb/16000000;
 if(correction<0&&nominal< -correction)return false;
 return add(r->last_tx_ns,(uint64_t)(nominal+correction),ns);
#endif
}
bool lp_rx_display_estimate(struct lp_rx *r,uint64_t tick,uint64_t epoch,uint64_t now,uint64_t *ns){
 if(!r||!ns||!r->display_valid)return false;
 if(epoch!=r->display_epoch||tick<r->display_tick||now<r->display_us){r->display_valid=r->display_acquiring=false;return false;}
 /* Divide before multiplying: no32-bit uptime wrap or unchecked long-hold
  * tick/rate product. Numeric exhaustion expires presentation only. */
 if(!r2_hold_lora_project(tick,r->display_tick,r->display_ns,r->display_rate_ppb,r->display_phase_ns,ns)){
  r->display_valid=r->display_acquiring=false;return false;}
 return true;
}
bool lp_rx_envelope_current(const struct lp_rx *r,const struct lp_age *a,uint64_t now){
 return r&&a&&r->bounded&&r->trained&&r->have_pair&&now<r->physical_deadline_us&&
 now<r->meta_deadline_us&&now<a->valid_until_us;
}
