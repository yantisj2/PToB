/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* W12 LR62 only. Six consecutive admitted pairs, in seconds and ns
 * relative to the newest event. Never change the stored timestamps.
 * A chip at 62.5 kHz spans 16 us. Compare no shift with at most one
 * isolated shift. Reject gaps, ambiguous shifts and inconsistent ramps. */
enum { W12_LR_POINTS=6 };
static inline bool w12_lr_rate(const struct lp_pair *p,int32_t *rate,int32_t *phase){
 float x[6],y[6],v[5],chip[5];
 for(unsigned i=0;i<5;i++){
  if(p[i+1].tick<=p[i].tick||p[i+1].tx_ns<=p[i].tx_ns)return false;
  uint64_t gap=p[i+1].tick-p[i].tick;
  if(gap<384000000||gap>576000000)return false;
 }
 for(unsigned i=0;i<6;i++){
  uint64_t ticks=p[5].tick-p[i].tick;
  // Subtract integer epochs before conversion. Keep half-ns units.
  uint64_t ns=p[5].tx_ns-p[i].tx_ns;
  if(ns>UINT64_C(181000000000))return false;
  x[i]=-(float)ticks/16000000.f;
  y[i]=.5f*(float)((int64_t)(125*ticks)-(int64_t)(2*ns));
 }
 for(unsigned i=0;i<5;i++){
  float dt=x[i+1]-x[i];
  v[i]=(y[i+1]-y[i])/dt;
  chip[i]=16000.f/dt;
 }
 // Score changes in interval slope (ppb), charging (200 ppb)^2
 // for a shift. A single chip changes a 30 s rate by about 533 ppb.
 float best=160000.f,second=160000.f;
 int index=0,shift=0;
 for(int trial=-6;trial<=6;trial++){
  int j=trial<0?-trial:trial,sign=(trial>0)-(trial<0);
  float cost=trial?40000.f:0.f,prior=0,acc=0;
  for(int i=0;i<5;i++){
   int delta=sign*((j==i+2)-(j==i+1));
   float next=v[i]+delta*chip[i];
   if(next< -50000||next>50000){cost=160000.f;break;}
   if(i){
    float a=next-prior;
    if(a< -250||a>250){cost=160000.f;break;}
    cost+=.015f*a*a;
    if(i>1)cost+=(a-acc)*(a-acc);
    acc=a;
   }
   prior=next;
  }
  if(cost<best){second=best;best=cost;index=j;shift=sign;}
  else if(cost<second)second=cost;
 }
 if(best>=160000.f||(shift&&second-best<10000.f))return false;
 if(shift)y[index-1]+=shift*16000.f;

 // Blend the corrected five-point linear endpoint with a six-point
 // quadratic forecast at the midpoint of the next interval.
 float sx=0,s2=0,s3=0,s4=0,sy=0,sxy=0,s2y=0;
 for(int i=5;i>=1;i--){
  float t=x[i],u=t*t;
  sx+=t;s2+=u;s3+=t*u;s4+=u*u;
  sy+=y[i];sxy+=t*y[i];s2y+=u*y[i];
 }
 float linear=(5*sxy-sx*sy)/(5*s2-sx*sx);
 float intercept=(sy-linear*sx)/5;
 float t=x[0],u=t*t;
 sx+=t;s2+=u;s3+=t*u;s4+=u*u;
 sy+=y[0];sxy+=t*y[0];s2y+=u*y[0];
 float a=s2-sx*sx/6,b=s3-sx*s2/6,c=s4-s2*s2/6;
 float d=sxy-sx*sy/6,e=s2y-s2*sy/6,det=a*c-b*b;
 if(det<=0)return false;
 float slope=(d*c-e*b)/det,k=(e*a-d*b)/det,offset=(sy-slope*sx-k*s2)/6;
 for(int i=0;i<6;i++){
  float err=y[i]-offset-x[i]*(slope+k*x[i]);
  if(err< -4000||err>4000)return false;
 }
 float forecast=.5f*(linear+slope+30*k),endpoint=.5f*(intercept+offset);
 if(forecast< -50000||forecast>50000||endpoint< -32000||endpoint>32000)return false;
 *rate=(int32_t)(forecast+(forecast<0?-.5f:.5f));
 *phase=(int32_t)(endpoint+(endpoint<0?-.5f:.5f));
 return true;
}
