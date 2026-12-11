/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT. */
#pragma once
#include "precision_servo.h"
#include "rc_boundary.h"

/* Display-only projection from the admitted coarse interval and the first
 * fresh, authenticated original. No fine correction or fitted map is needed. */
static inline uint32_t rc_display_coarse_relay(const struct rc5_state *s,
                                             uint64_t tick,uint64_t *utc_us){
 if(!s->bound||!s->event_seen||tick>=s->context_until)return 0;
 const struct rc5_pending *p=&s->pending[(s->head-1)%RC5_HISTORY];
 const struct rc5_origin *o=&p->packet.origin;
 const uint64_t fresh=R2_CAPTURE_HZ*3/2;
 if(!p->rx||p->rx<s->admission.now_tick||p->available>tick||tick<p->rx||tick-p->rx>=fresh||
    p->packet.publication<=s->admission.publication_floor||o->root!=s->routes.node[0].id||
    o->boot!=s->root_boot||o->epoch!=s->root_epoch)return 0;
 uint64_t lo,hi;
 if(!rc5_coarse_interval(s,tick,&lo,&hi)||hi<lo||o->issued>hi||o->expires<=hi)return 0;
 uint64_t ns=lo+(hi-lo)/2;
 int64_t offset=o->utc_offset;
 if(ns>INT64_MAX||(offset>0&&ns>(uint64_t)(INT64_MAX-offset))||
    (offset<0&&ns<(uint64_t)(-(offset+1))+1))return 0;
 uint64_t room=(fresh-(tick-p->rx))/16;
 uint64_t context=(s->context_until-tick)/16;
 /* Budget slightly more than 1 ns/ns so the coarse digits expire before
  * the latest possible root time reaches the signed source deadline. */
 uint64_t source=(o->expires-hi)/1001;
 if(context<room)room=context;
 if(source<room)room=source;
 if(!room)return 0;
 *utc_us=(uint64_t)((int64_t)ns+offset)/1000;
 return (uint32_t)room;
}
