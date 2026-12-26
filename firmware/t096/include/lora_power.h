/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

/* All times are local milliseconds. Differences span at
 * most one control period, so signed comparisons tolerate clock wrap. */
struct lp_power {
 uint32_t start, elapsed, tracking, standby, seen[3], missed[3], losses, unknown;
 uint32_t last, wake, meta, sync, deadline, entries, late;
 uint16_t good;
 uint8_t expected, parked;
};
static inline void power_account(struct lp_power *p,uint32_t now){
 p->elapsed=now-p->start;
 if(p->expected)p->tracking+=now-p->last;
 if(p->parked)p->standby+=now-p->last;
 p->last=now;
}
static inline void power_loss(struct lp_power *p){
 if(p->expected){
  p->missed[p->expected-LP_META]++;
  p->losses++;
 }
 p->good=p->expected=0;
}
static inline int power_gap(const struct lp_power *p){
 return p->expected&&(int32_t)(p->wake-p->last)>10;
}
/* An admitted META can itself start recovery after a change of train.
 * Never infer a received packet from the absence of a radio event. */
static inline void power_packet(struct lp_power *p,const struct lp_profile *q,
 unsigned kind,uint32_t now,uint32_t end,uint32_t airtime,int known,int trained){
 uint32_t at=end-airtime,beat=q->beat/1000;
 unsigned i=kind-LP_META;
 p->seen[i]++;
 if(!known)p->unknown++;
 power_account(p,now);
 if(!known){power_loss(p);return;}
 if(p->expected&&kind!=p->expected)power_loss(p);
 if(kind==LP_META){
  p->meta=at+q->meta/1000;
  if(!trained)p->expected=p->good=0;
  if(!p->good)p->good=1;
  p->sync=end+q->schedule_window[0]/1000;
 }else if(kind==LP_SYNC){
  if(!p->good)return;
  /* A control-slot SYNC follows actual META completion. Use the original
   * recurring grid on the next beat. */
  p->sync=at+beat;
  if((int32_t)(p->meta-at)>(int32_t)(q->meta/1000-beat))
   p->sync=p->meta-q->meta/1000+beat+q->schedule_window[0]/1000;
  if(p->expected){
   p->expected=LP_FOLLOW;
   p->wake=q->schedule==9?end+1750:now;
   p->deadline=end+q->rf[6]/1000;
  }
  return;
 }else{
  if(!p->good)return;
  if(p->good<5)p->good++;
  if(!trained||p->good<5||q->schedule==11){p->expected=0;return;}
 }
 if(p->good<5||!trained||q->schedule==11)return;
 int control=(int32_t)(p->sync-p->meta)>=0;
 p->expected=control?LP_META:LP_SYNC;
 uint32_t target=control?p->meta:p->sync;
 uint32_t pad=control?q->control_pad_us/1000:q->schedule==10?100:q->schedule==9?1000:1250;
 p->wake=target-pad-250;
 p->deadline=target+(control?q->control_pad_us:q->rf[1])/1000+1000;
}
void lp_power_receive(struct lp_power *,unsigned,uint32_t,uint32_t,uint32_t,int,int);
