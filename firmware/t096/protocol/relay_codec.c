/* SPDX-License-Identifier: Apache-2.0 */
#include "relay_codec.h"
#include <errno.h>
#include <limits.h>
uint32_t r2_relay_bound_add(uint32_t upstream, uint32_t hop) {
  return upstream == R2_RELAY_BOUND_UNKNOWN || hop == R2_RELAY_BOUND_UNKNOWN ||
         hop >= R2_RELAY_BOUND_UNKNOWN - upstream
         ? R2_RELAY_BOUND_UNKNOWN : upstream + hop;
}
static int valid_origin_limit(const struct r2_relay_origin *o,uint64_t maximum) {
  return !o||o->root>=4||o->relay>=4||o->root==o->relay||!o->boot||!o->source_epoch||
    !o->created_ns||o->created_ns>=o->expires_ns||o->expires_ns>INT64_MAX||
    o->expires_ns-o->created_ns>maximum||o->frame_ns>o->created_ns
    ?-EINVAL:0;
}
static int validate_limit(const struct r2_relay_packet *p,uint64_t maximum) {
  if(!p||valid_origin_limit(&p->origin,maximum)||p->count>2)return-EINVAL;
  if((!p->origin.hold_horizon_us)!=(!p->origin.hold_budget_ns)||
     p->origin.hold_horizon_us>10000000||p->origin.hold_budget_ns==UINT32_MAX)return -EINVAL;
  uint64_t permitted=p->origin.expires_ns;
  if(p->origin.hold_horizon_us){
   uint64_t delta=(uint64_t)p->origin.hold_horizon_us*1000;
   if(p->origin.created_ns>INT64_MAX-delta||delta<p->origin.expires_ns-p->origin.created_ns)return -EINVAL;
   permitted=p->origin.created_ns+delta;
  }
  const struct r2_relay_route *r=&p->route;
  if(r->transmitter>=4||r->parent>=4||r->depth>1||!r->boot||!r->train||
    !r->publication||!r->capture_epoch||!r->map_generation)return-EINVAL;
  if(!r->depth){
    if(r->transmitter!=p->origin.root||r->parent!=p->origin.root||r->slot||r->boot!=p->origin.boot)return-EINVAL;
  }else if(r->transmitter!=p->origin.relay||r->parent!=p->origin.root||r->slot<1||r->slot>3)return-EINVAL;
  if(!p->origin.frame_ns && (r->depth || p->count)) return -EINVAL;
  for(unsigned i=0;i<2;i++){
    const struct r2_relay_correction *c=&p->correction[i];
    if(i>=p->count){if(c->publication||c->event||c->channel||c->ticks||c->generation)return-EINVAL;}
    else if(!c->publication||c->channel>36||!c->ticks||!c->generation||c->generation!=r->map_generation||
      c->ticks>UINT64_MAX/125||c->ticks*125/2<p->origin.created_ns||
      c->ticks*125/2>=permitted)return-EINVAL;
  }
  return 0;
}
int r2_relay_validate3(const struct r2_relay_packet *p){return validate_limit(p,UINT64_C(1650000000));}
