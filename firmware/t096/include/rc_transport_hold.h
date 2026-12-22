/* Copyright (c)2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include <stdint.h>
/* Transport continuity only; no time, source permission or uncertainty bound.
 * The owner clears this timer when its actual train/path is drained. */
struct rc_transport_hold {uint64_t deadline,original,last;bool armed;};
_Static_assert(sizeof(struct rc_transport_hold)<=32,"RC transport hold RAM budget");
#define RC_TRANSPORT_HOLD_TICKS UINT64_C(480000000)
static inline void rc_transport_hold_clear(struct rc_transport_hold *h){
 *h=(struct rc_transport_hold){0};
}
static inline bool rc_transport_hold_update(struct rc_transport_hold *h,
    uint64_t tick,bool established,bool timing,uint64_t original){
 if(!established||!tick||(h->last&&tick<h->last)){
  rc_transport_hold_clear(h);return false;
 }
 h->last=tick;
 if(h->deadline&&tick>=h->deadline){rc_transport_hold_clear(h);return false;}
 if(timing&&original&&original<=tick){
  h->armed=true;
  if(original>h->original){
   h->original=original;
   h->deadline=0;
  }
  return true;
 }
 if(!h->armed)return false;
 if(!h->deadline){
  if(tick>UINT64_MAX-RC_TRANSPORT_HOLD_TICKS){rc_transport_hold_clear(h);return false;}
  h->deadline=tick+RC_TRANSPORT_HOLD_TICKS;
 }
 return true;
}

/* Qualification of an already transmitting PA train only. A loss freezes
 * its last observed permissions. No renewal or re-read counts as a pair. */
struct rc_pa_recovery {
 uint64_t original, session_until, source_until;
 uint8_t fresh;
 bool active;
};
static inline void rc_pa_gap(struct rc_pa_recovery *p,uint64_t original){
 if(p->original){
  p->active=false;
  p->fresh=0;
  p->original=original;
 }
}
static inline bool rc_pa_allowed(struct rc_pa_recovery *p,uint64_t tick,uint64_t ns,
    uint64_t original,uint64_t commit,uint64_t session,uint64_t source,
    bool synced,bool settled,uint64_t tx,bool offered){
 if(!original||original>commit||commit>tick||tick>=session||ns>=source||
    (p->original&&(original<p->original||tick>=p->session_until||ns>=p->source_until))){
  *p=(struct rc_pa_recovery){0};
  return false;
 }
 if(!p->original){
  if(!synced||!settled)return false;
  /* A captured, correction-bearing TX establishes the train. */
  if(!tx||!offered)return true;
  p->active=true;
 }else if(!p->active){
  if(!synced){rc_pa_gap(p,original);return false;}
  if(original>p->original){
   p->original=original;
   if(p->fresh<2)++p->fresh;
  }
  if(p->fresh<2||tx<=commit)return false;
  p->active=true;
 }
 p->original=original;
 p->session_until=session;
 p->source_until=source;
 return true;
}
