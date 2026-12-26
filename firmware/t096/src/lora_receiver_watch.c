/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "lora_receiver_watch.h"
#include "holdover.h"
#include <limits.h>
#include <math.h>
#include <string.h>
#if defined(R2_LORA_PASSIVE_SLOW) && defined(R2_LORA_FIXED500_EXPERIMENT)

static void inc(uint32_t *n){if(*n<UINT32_MAX)++*n;}
static uint32_t rms(double square,uint32_t n){
 if(!n)return UINT32_MAX;
 const double value=sqrt(square/n);if(!(value<UINT32_MAX))return UINT32_MAX;
 const uint32_t floor=(uint32_t)value;return floor+(value>floor);
}
uint32_t lp_receiver_watch_age(uint64_t now,uint64_t event){
 if(!event||now<event)return UINT32_MAX;
 const uint64_t ms=(now-event)/1000;return ms>UINT32_MAX?UINT32_MAX:(uint32_t)ms;
}
void lp_receiver_watch_fence(struct lp_receiver_watch *w,uint8_t reason){
 if(!w)return;
 w->admitted=false;w->reason=reason;w->rx.pending=w->rx.hint=w->rx.prediction=false;
 w->rx.have_pair=w->rx.trained=w->rx.display_valid=w->rx.display_acquiring=false;
 w->rx.fit_count=0;w->rx.model_accepted=0;w->rx.physical_deadline_us=0;
 w->predictions=w->recent_count=w->recent_head=0;w->error_us=0;
 /* Keep authenticated descriptive META/TZ and replay floors for this boot. */
}
bool lp_receiver_watch_meta(struct lp_receiver_watch *w,const struct lp_packet *p,const struct r2_group_config *g,uint64_t epoch,uint64_t event,uint64_t now){
 if(!w||!p||!g||p->kind!=LP_META)return false;
 uint8_t context[16];if(!epoch||lp_context(context,&p->scope,p->schedule,g))return false;
 const bool same=w->rx.cached&&!memcmp(context,w->rx.context,16);
 if(w->admitted&&w->admission_epoch!=epoch)lp_receiver_watch_fence(w,4);
 if(!lp_rx_meta(&w->rx,p,g,NULL,event,now))return false;
 if(!same){
  w->square=0;w->total_predictions=w->maximum=w->over1us=0;w->last_error=0;w->last_clipped=false;
  lp_receiver_watch_fence(w,2);
 }
 if(!p->time_valid){lp_receiver_watch_fence(w,3);return true;}
 w->admission_epoch=epoch;w->admitted=true;w->reason=0;return true;
}
bool lp_receiver_watch_sync(struct lp_receiver_watch *w,uint32_t cursor,uint64_t tick,uint64_t epoch,uint64_t event,uint64_t now){
 if(!w)return false;
 if(!w->admitted||epoch!=w->admission_epoch){w->rx.pending=false;return false;}
 return lp_rx_watch_sync(&w->rx,cursor,tick,epoch,event,now);
}
static void record(struct lp_receiver_watch *w,uint64_t actual,uint64_t predicted,uint64_t event,bool rate_known){
 const uint64_t magnitude=actual>=predicted?actual-predicted:predicted-actual;
 const uint32_t value=magnitude>UINT32_MAX?UINT32_MAX:(uint32_t)magnitude;
 if(w->total_predictions==UINT32_MAX)return;
 inc(&w->total_predictions);w->square+=(double)value*value;
 if(value>w->maximum)w->maximum=value;
 if(value>=1000)inc(&w->over1us);
 const int32_t signed_value=value>INT32_MAX?INT32_MAX:(int32_t)value;
 w->last_error=actual>=predicted?signed_value:-signed_value;w->last_clipped=magnitude>INT32_MAX;w->error_us=event;
 w->total_rms=rms(w->square,w->total_predictions);
 /* A single phase anchor cannot predict oscillator drift. Keep the raw
  * innovation in diagnostics, but start the dial window with a learned rate. */
 if(!rate_known){w->recent_count=w->recent_head=w->predictions=0;return;}
 w->recent[w->recent_head]=value;w->recent_head=(w->recent_head+1)%8;
 if(w->recent_count<8)++w->recent_count;
 inc(&w->predictions);
 double recent=0;for(unsigned i=0;i<w->recent_count;i++)recent+=(double)w->recent[i]*w->recent[i];
 w->recent_rms=rms(recent,w->recent_count);
}
bool lp_receiver_watch_follow(struct lp_receiver_watch *w,const struct lp_packet *p,uint64_t epoch,uint64_t now,bool delivered_known,uint64_t delivered_ns){
 if(!w||!p)return false;
 struct lp_rx *r=&w->rx;
 if(!w->admitted||epoch!=w->admission_epoch)return false;
 const bool rate_known=r->fit_count>=2;
 uint64_t predicted=delivered_ns;
 const bool known=delivered_known||(r->pending&&lp_rx_display_estimate(r,r->pending_tick,epoch,r->pending_us,&predicted));
 if(!lp_rx_watch_follow(r,p,epoch,now))return false;
 /* A coarse LR face is not a fine prediction. Wait for an actual
  * delivered map and restart the recent window on withdrawal. */
 if(LP_LR62&&!delivered_known)w->recent_count=w->recent_head=w->predictions=0;
 else if(known)record(w,r->last_tx_ns,predicted,r->last_us,rate_known);
 return true;
}
/* Early local rate learning has no training/precision permission. Its measured
 * pre-update errors, not a two-point fit's zero residual, supply the UI metric. */
static bool __attribute__((noinline)) early_commit(struct lp_rx *r,uint64_t tick,uint64_t epoch,uint64_t now){
 if(!r->fit_count||epoch!=r->last_epoch||tick<r->last_tick||now<r->last_us||now>=r->physical_deadline_us)return false;
 const int32_t ppb=r->rate_ppb,correction=r->phase_offset_ns;
 uint64_t phase=r->last_tx_ns,target,previous;
 if(correction<0){if(phase<(uint64_t)-(int64_t)correction)return false;phase-=(uint64_t)-(int64_t)correction;}
 else{if(phase>UINT64_MAX-(uint32_t)correction)return false;phase+=(uint32_t)correction;}
 if(!r2_hold_lora_project(tick,r->last_tick,phase,ppb,0,&target))return false;
 int32_t slew=0;
 if(r->display_valid&&r->display_epoch==epoch&&r2_hold_lora_project(tick,r->display_tick,r->display_ns,r->display_rate_ppb,r->display_phase_ns,&previous)){
  const uint64_t magnitude=target>=previous?target-previous:previous-target;
  if(magnitude<=1000000){slew=target>=previous?(int32_t)magnitude:-(int32_t)magnitude;target=previous;}
 }
 r->display_tick=tick;r->display_ns=target;r->display_rate_ppb=ppb;r->display_phase_ns=slew;
 r->display_epoch=epoch;r->display_us=r->last_us;r->display_valid=r->display_acquiring=true;
 r->model_accepted=r->accepted;return true;
}
bool lp_receiver_watch_time(struct lp_receiver_watch *w,uint64_t tick,uint64_t epoch,uint64_t now,uint64_t *ns){
 if(!w||!ns)return false;
 struct lp_rx *r=&w->rx;
 if(!w->admitted)return false;
 if(epoch!=w->admission_epoch||!tick||(r->last_tick&&(tick<r->last_tick||now<r->last_us))||(r->display_valid&&(tick<r->display_tick||now<r->display_us))){lp_receiver_watch_fence(w,4);return false;}
 if(r->pending&&now>=r->pending_deadline_us){r->pending=false;inc(&r->missing);}
 if(r->have_pair&&now>=r->physical_deadline_us)r->have_pair=r->trained=false;
 if(r->model_accepted!=r->accepted){
  if(r->trained)(void)lp_rx_discipline(r,tick,epoch,now);
  else (void)early_commit(r,tick,epoch,now);
 }
 return lp_rx_display_estimate(r,tick,epoch,now,ns);
}
uint32_t lp_receiver_watch_rms(const struct lp_receiver_watch *w){
 return w&&w->recent_count?w->recent_rms:UINT32_MAX;
}
uint32_t lp_receiver_watch_total_rms(const struct lp_receiver_watch *w){
 return w&&w->total_predictions?w->total_rms:UINT32_MAX;
}
#endif

#if defined(R2_LORA_PASSIVE_SLOW) && defined(R2_LORA_FIXED500_EXPERIMENT)
#include "lora_service.h"

#ifdef R2_LORA_LR62
bool lp_receiver_lr_fit(struct lp_rx *r,struct lp_pair *history,unsigned n){
 return lr62_fit(r,history,n);
}
#endif

/* Keep clock selection and projection in one place. The worker supplies the
 * capture and previous observation. No driver or console access here. */
void lp_receiver_present(struct lp_receiver_watch *w,struct lp_rx *r,struct r2_lora_view *v,
 struct rf_observer_map *rf,const struct rf_observer_map *previous,
 uint64_t now,uint64_t tick,uint64_t epoch,bool backwards,bool selected,bool display_eligible){
 uint64_t ns=0;
#ifdef R2_LORA_DUAL_PROFILE
#ifdef R2_LORA_LR62
  /* The trial fit is shadow-only. The face gets a separate bounded
   * estimate from admitted META until a physical pair supersedes it. */
  if(LP_LR62&&!LP_FIXED_EVENT_DELAY_NS){
   const struct lp_profile *lr=lp_current();
   if(display_eligible&&selected&&w->admitted&&w->admission_epoch==epoch&&
      lp_rx_tracking(r,now,epoch)&&r->last_meta_ns&&r->observed_deadline_us>=lr->lease){
    bool pair=r->have_pair&&r->last_epoch==epoch&&now<r->physical_deadline_us;
    /* HeaderValid is about 0.1 s after launch. The stored META lease
     * was backdated by packet airtime. Recover the original edge once. */
    uint64_t edge,base,expiry;
    if(pair){
     edge=r->last_us;base=r->last_tx_ns/1000+LR_SHADOW_DELAY_NS/1000;
     expiry=r->physical_deadline_us;
     v->lr_shadow=lp_rx_estimate(r,tick,epoch,now,&ns);
    }else{
     edge=r->observed_deadline_us-lr->lease+lp_duration(LP_META)-10000;
     base=r->last_meta_ns/1000+100000;
     expiry=r->last_tick&&r->last_us>=edge?0:r->observed_deadline_us;
    }
    if(now>=edge&&now<expiry&&base<=INT64_MAX/1000-(now-edge)){
     v->lr_pair=pair;
     v->lr_fine=v->lr_shadow&&ns<=INT64_MAX-LR_SHADOW_DELAY_NS;
     v->utc_us=v->lr_fine?(ns+LR_SHADOW_DELAY_NS)/1000:base+(now-edge);
     v->display_until_us=expiry;
     v->state=RC8_EXPIRED;v->display_acquiring=true;
     if(pair&&now-edge>=(uint64_t)lr->beat+lr->cadence+lr->rf[6]){
      v->lr_fine=false;v->display_held=true;v->display_acquiring=false;
     }
    }
   }
   display_eligible=false;
  }
#endif
  /* Raw MR and SR captures are diagnostic inputs only until calibrated. */
  if(lp_setting()&&!LP_FIXED_EVENT_DELAY_NS)display_eligible=false;
#endif
  if(backwards)lp_receiver_watch_fence(w,4);
  uint64_t observed_ns=0;
  bool observed=display_eligible&&lp_receiver_watch_time(w,tick,epoch,now,&observed_ns);
  bool live=display_eligible&&lp_rx_estimate(r,tick,epoch,now,&ns);
  const struct lp_rx *description=w->rx.cached&&(!r->cached||!memcmp(w->rx.context,r->context,16))?&w->rx:r;
  v->metadata_cached=description->cached;v->observer_available=observed;
  v->kind=description->scope.kind;v->parent_tag=(uint16_t)description->scope.parent;
  v->root_tag=(uint16_t)description->scope.root;v->emitter_tag=(uint16_t)description->scope.emitter;
  v->tz=description->tz;v->tz_until_us=description->observed_deadline_us;
  v->tz_observed=description->cached&&now<description->observed_deadline_us&&r2_tz_valid(description->tz);
  v->link_samples=w->rx.fit_count;
#ifdef R2_LORA_DUAL_PROFILE
  /* Match the map supplying the displayed clock. Keep watch predictions
   * independent for USB diagnostics and the early acquisition gate. */
  const struct lp_rx *clock_rx=live?r:&w->rx;
  v->link_rms_ns=(live||observed)&&clock_rx->model_accepted==clock_rx->accepted&&
   clock_rx->filter.bank.count==clock_rx->accepted&&clock_rx->display_epoch==epoch?
   sr_clock_rms_ns(&clock_rx->filter.bank,tick,live?ns:observed_ns):UINT32_MAX;
#else
  v->link_rms_ns=w->rx.trained?lp_receiver_watch_rms(w):UINT32_MAX;
#endif
  v->fit_span_ms=w->rx.fit_count>1?(uint32_t)(lp_fit_span(&w->rx)/1000):0;
  v->rx_age_ms=lp_receiver_watch_age(now,w->rx.last_us);
  v->rssi_valid=observed&&w->rx.last_tick&&v->rx_age_ms<LP_HOLD_US/1000;
  v->fit_age_ms=v->rx_age_ms;v->prediction_n=w->predictions;
  v->prediction_rms_ns=lp_receiver_watch_rms(w);v->prediction_age_ms=lp_receiver_watch_age(now,w->error_us);
  v->time_valid=live;v->quality_known=live&&r->trained;
#ifdef R2_LORA_LR62
  if(LP_LR62){
   /* UI progress counts accepted pairs, not the capped fit history. */
   v->link_samples=r->accepted>255?255:r->accepted;
   if(v->lr_fine)v->link_rms_ns=r->rms_ns;
  }
#endif
  if(observed&&w->admitted&&w->rx.cached&&w->rx.display_valid&&w->rx.display_epoch==epoch){
   const struct lp_rx *o=&w->rx;
   uint64_t window=LP_ESTIMATE_INTERVAL(35000000);
   uint64_t until=o->display_us<=UINT64_MAX-window?o->display_us+window:UINT64_MAX;
   if(o->physical_deadline_us<until)until=o->physical_deadline_us;
   if(o->observed_deadline_us<until)until=o->observed_deadline_us;
   bool same_delivered=previous->valid&&previous->tick==o->display_tick&&previous->ns==o->display_ns&&
    previous->epoch==o->display_epoch&&previous->rate==o->display_rate_ppb&&previous->phase==o->display_phase_ns&&
    previous->root==o->scope.root&&previous->boot==o->scope.root_boot&&
    previous->source_epoch==o->scope.epoch&&previous->train==o->scope.stream;
   bool rate_known=o->model_accepted==o->accepted?o->fit_count>=2:same_delivered&&previous->rate_valid;
   *rf=(struct rf_observer_map){.tick=o->display_tick,.ns=o->display_ns,.epoch=o->display_epoch,
    .fresh_until_us=until,.root=o->scope.root,.boot=o->scope.root_boot,
    .rate=o->display_rate_ppb,.phase=o->display_phase_ns,.source_epoch=o->scope.epoch,.train=o->scope.stream,
    .valid=true,.rate_valid=rate_known,
    .provisional=!o->trained||o->model_accepted!=o->accepted};
  }

  if(live){
   v->utc_us=ns/1000;v->until_us=r->physical_deadline_us;v->display_until_us=observed?UINT64_MAX:v->until_us;
   v->choice=selected?RC8_SELECT_LORA:RC8_SELECT_NONE;v->state=RC8_AVAILABLE;
   v->display_held=selected&&v->rx_age_ms>=R2_LORA_GAP_MS;
  }else if(observed){
   v->utc_us=observed_ns/1000;v->until_us=0;v->display_until_us=UINT64_MAX;v->state=RC8_EXPIRED;
   /* Independent RF clocks remain usable while BLE is primary. Only the
    * explicit selected flags may change the main watch's source. */
   v->display_acquiring=selected&&v->rx_age_ms<R2_LORA_GAP_MS;
   v->display_held=selected&&!v->display_acquiring;
   v->age_ms=lp_receiver_watch_age(now,w->rx.display_us);
  }
}
#endif
