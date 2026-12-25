/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <math.h>
/* Signed residuals in ns around the newest physical SYNC. Subtract
 * integer epochs before float conversion. No GNSS or BLE samples. */
static inline bool lr62_fit(struct lp_rx *r,const struct lp_pair *pairs,unsigned count){
 if(count<4)return false;
 unsigned n=count>5?5:count;
 /* The current pair already lives in r. Only the prior four need storage. */
 float sx=0,sy=0,sxx=0,sxy=0,syy=0;
 for(unsigned i=0;i<n-1;i++){
  uint64_t dt=r->last_tick-pairs[i].tick,ds=r->last_tx_ns-pairs[i].tx_ns;
  if(!dt||!ds||dt>4*LP_HOLD_US*16||ds>4*LP_HOLD_US*1000)return false;
  float x=-(float)dt/16000000.f,y=.5f*(float)((int64_t)(125*dt)-(int64_t)(2*ds));
  sx+=x;sy+=y;sxx+=x*x;sxy+=x*y;syy+=y*y;
 }
 /* Fit the earlier anchors alone and predict the newest one. Never use
  * the in-sample error to unlock early acquisition. */
 if(count<7&&!r->model_accepted){
  float prior=n-1,den=prior*sxx-sx*sx;
  if(!(den>0))return false;
  float error=(sy*sxx-sx*sxy)/den;
  if(!(error>-10000.f&&error<10000.f))return false;
 }
 float denom=n*sxx-sx*sx;
 if(!(denom>0))return false;
 float rate=(n*sxy-sx*sy)/denom,offset=(sy-rate*sx)/n;
 if(!(rate>=-100000.f&&rate<=100000.f&&offset>=-1000000.f&&offset<=1000000.f))return false;
 float variance=(syy-offset*sy-rate*sxy)/n;
 if(!(variance<=1.e12f))return false;
 r->rms_ns=variance>0?(uint32_t)(sqrtf(variance)+.999f):0;
 r->rate_ppb=(int32_t)(rate+(rate<0?-.5f:.5f));
 r->phase_offset_ns=(int32_t)(offset+(offset<0?-.5f:.5f));
 return true;
}
