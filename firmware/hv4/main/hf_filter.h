/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include "lora_clock_filter.h"

/* Called only on the live receiver after authenticated FOLLOW acceptance.
 * HeaderValid is already in the receiver's 16 MHz coordinate. The secondary
 * capture can refine a fit but cannot train it or extend its lifetime. */
static inline void hv4_hf_update(struct sr_observer *o,struct lp_rx *r,uint64_t follow){
 if(!LP_HF||!r->have_pair||!r->fit_count){
  sr_bank_clear(&o->bank);
  return;
 }
 if(r->fit_count==1)sr_bank_clear(&o->bank);
 sr_observe(o,r->context,r->last_epoch,r->last_tick,r->last_tx_ns,r->highest,r->accepted);
 if(follow)sr_follow(o,follow);
 sr_bank *b=&o->bank;
 if(b->used!=1)return;
 /* The S3 crystal can change rate by tens of ppb per second. A narrow
  * Nordic prior then treats a sustained phase excursion as a series of
  * outliers. Increase the uncertainty of the NEXT prediction once per
  * accepted pair. trend_ns averages signed, clipped radio innovations.
  * A single capture from a quiet start cannot trigger the recovery gate. */
 sr_branch *state=&b->a[0];
 if(b->history==1)state->e=400.f; // (20 ppb/s)^2 at acquisition
 const float trend=fabsf((float)b->trend_ns);
 const float scale=trend/200.f;
 state->e+=scale*scale*scale*scale;
 if(b->history>=8&&trend>300.f){
  state->p+=300.f*300.f; // phase variance (ns^2)
  state->d+=50.f*50.f;   // rate variance (ppb^2)
  state->e+=3.f*3.f;
 }
 if(!r->trained||b->history<4)return;
 const sr_branch *a=&b->a[0];
 /* Translate the posterior back to the original SYNC before the ordinary
  * continuous slew. Keep the packet residual and raw timestamps intact. */
 uint64_t dt=b->tick-r->last_tick;
 float t=(float)dt/16000000.f;
 float phase=.5f*(float)(2*(int64_t)(b->ns-r->last_tx_ns)-125*(int64_t)dt)
             +a->phase-t*a->rate+.5f*t*t*a->slope;
 float rate=a->rate+(.5f-t)*a->slope;
 if(fabsf(rate)<=100000.f&&fabsf(phase)<=1000000.f){
  r->phase_offset_ns=(int32_t)roundf(phase);
  r->rate_ppb=(int32_t)roundf(rate);
 }
}
