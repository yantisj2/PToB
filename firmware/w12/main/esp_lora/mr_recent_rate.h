/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* MR only. Six admitted pair timestamps give five interval rates, in ppb.
 * Score changes in acceleration to distinguish a short capture impulse
 * from a real ramp. At 500 kHz one chip spans 2000 ns. Evaluate no shift
 * first, then up to two isolated one-chip shifts in either direction.
 * A shift must save at least (0.75 chip / 15 s)^2 = (100 ppb)^2.
 * This penalty limits false corrections during oscillator reversals.
 * No PPS, absolute time reference or additional persistent state. */
enum { W12_MR_POINTS=6 };
static const double W12_CHIP_COST=10000.0,W12_MR_LIMIT=45600.0;
struct w12_mr_fit {
 double span[5],rate[5],chip[5],best,forecast;
 int32_t phase;
};

static inline void w12_mr_score(struct w12_mr_fit *f,int i,int di,int j,int dj){
 double cost=W12_CHIP_COST*((di!=0)+(dj!=0));
 if(cost>=f->best)return;
 double v=0,a=0,prior=0;
 for(int k=0;k<5;k++){
  int step=di*((i==k+1)-(i==k))+dj*((j==k+1)-(j==k));
  double next=f->rate[k]+step*f->chip[k];
  if(next< -50000||next>50000)return;
  if(k){
   prior=a;
   a=(next-v)*30.0/(f->span[k-1]+f->span[k]);
   if(a< -250||a>250)return;
   cost+=0.015*a*a;
   if(k>1)cost+=(a-prior)*(a-prior);
   if(cost>=f->best)return;
  }
  v=next;
 }
 /* Forecast from the latest interval midpoint to the next midpoint.
  * Dampen the two most recent slopes to limit timestamp noise. */
 double forecast=v+(0.65*a+0.20*prior)*(f->span[4]+15.0)/30.0;
 if(forecast< -50000||forecast>50000)return;
 f->best=cost;
 f->forecast=forecast;
 f->phase=2000*((i==5?di:0)+(j==5?dj:0));
}

static inline bool w12_mr_rate(const struct lp_pair *p,int32_t *rate,int32_t *phase){
 struct w12_mr_fit f;
 for(unsigned i=0;i<5;i++){
  uint64_t ticks=p[i+1].tick-p[i].tick;
  if(ticks<=160000000||ticks>=336000000||p[i+1].tx_ns<=p[i].tx_ns)return false;
  f.span[i]=(double)ticks/16000000.0;
  f.rate[i]=((double)(p[i+1].tx_ns-p[i].tx_ns)-62.5*ticks)/f.span[i];
  f.chip[i]=2000.0/f.span[i];
 }
 /* Above this cost the long fit remains authoritative. At most 73
  * hypotheses, with no additional search if the unshifted fit is good. */
 f.best=W12_MR_LIMIT;
 w12_mr_score(&f,0,0,0,0);
 for(int i=0;i<6&&f.best>W12_CHIP_COST;i++)
  for(int di=-1;di<=1;di+=2)w12_mr_score(&f,i,di,0,0);
 for(int i=0;i<5&&f.best>2*W12_CHIP_COST;i++)
  for(int j=i+1;j<6;j++)
   for(int di=-1;di<=1;di+=2)
    for(int dj=-1;dj<=1;dj+=2)w12_mr_score(&f,i,di,j,dj);
 if(f.best>=W12_MR_LIMIT)return false;
 *rate=(int32_t)(f.forecast+(f.forecast<0?-0.5:0.5));
 *phase=f.phase;
 return true;
}
