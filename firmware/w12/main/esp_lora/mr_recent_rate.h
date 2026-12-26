/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* MR observer only. Fit the last six contiguous pairs, expressed relative
 * to the latest event to retain nanosecond resolution at Unix epochs.
 * The 20 possible triples each determine a quadratic phase trajectory.
 * Score all six observations, capping each contribution at 700 ns so one
 * noisy capture cannot dominate. Require four agreeing pairs and bound
 * both the extrapolated rate and the correction of the latest anchor. */
enum { W12_MR_POINTS=6 };
static inline bool w12_mr_rate(const struct lp_pair *p,int32_t *rate,int32_t *phase){
 double x[W12_MR_POINTS],y[W12_MR_POINTS];
 const struct lp_pair last=p[W12_MR_POINTS-1];
 for(unsigned i=0;i<W12_MR_POINTS;i++){
  if(i){
   uint64_t dt=p[i].tick-p[i-1].tick;
   if(dt<=160000000||dt>=336000000||p[i].tx_ns<=p[i-1].tx_ns)return false;
  }
  uint64_t ticks=last.tick-p[i].tick;
  x[i]=-(double)ticks/16000000.0;
  y[i]=62.5*ticks-(double)(last.tx_ns-p[i].tx_ns);
 }
 double best=2000,selected_rate=0,selected_phase=0;
 for(unsigned i=0;i<W12_MR_POINTS-2;i++)
  for(unsigned j=i+1;j<W12_MR_POINTS-1;j++)
   for(unsigned k=j+1;k<W12_MR_POINTS;k++){
    double u=(y[j]-y[i])/(x[j]-x[i]),v=(y[k]-y[j])/(x[k]-x[j]);
    double a=(v-u)/(x[k]-x[i]),b=v-a*(x[k]+x[j]),c=y[k]-x[k]*(b+a*x[k]);
    /* Average over the next beat, damping acceleration by 20 percent. */
    double next=b+12*a;
    if(a< -8||a>8)continue;
    double cost=0;
    for(unsigned m=0;m<W12_MR_POINTS;m++){
     double e=y[m]-c-x[m]*(b+a*x[m]);
     if(e<0)e=-e;
     cost+=e<700?e:700;
    }
    if(cost<best){
     best=cost;
     selected_rate=next;
     selected_phase=c;
    }
   }
 if(best>=2000||selected_rate< -50000||selected_rate>50000||
    selected_phase< -3000||selected_phase>3000)return false;
 *rate=(int32_t)(selected_rate+(selected_rate<0?-0.5:0.5));
 *phase=(int32_t)(selected_phase+(selected_phase<0?-0.5:0.5));
 return true;
}
