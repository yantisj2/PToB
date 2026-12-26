/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* SR only. Fit time error in ns against local seconds ending at the last
 * admitted pair. Subtract integer anchors before converting to double.
 * A gap or an inconsistent fit leaves the ordinary receiver fit intact. */
enum { W12_SR_POINTS=7 };
static inline bool w12_sr_rate(const struct lp_pair *p,int32_t *rate,int32_t *phase){
 const unsigned last=W12_SR_POINTS-1;
 double x[W12_SR_POINTS],y[W12_SR_POINTS];
 double sx=0,s2=0,s3=0,s4=0,sy=0,sxy=0,s2y=0;
 for(unsigned i=0;i<last;i++){
  const uint64_t gap=p[i+1].tick-p[i].tick;
  if(p[i+1].tick<=p[i].tick||gap<54400000||gap>105600000||
     p[i+1].tx_ns<=p[i].tx_ns)return false;
 }
 for(unsigned i=0;i<=last;i++){
  const uint64_t ticks=p[last].tick-p[i].tick;
  const double t=-(double)ticks/16000000.0;
  const double residual=62.5*ticks-(double)(p[last].tx_ns-p[i].tx_ns);
  if(residual< -2000000||residual>2000000)return false;
  x[i]=t;y[i]=residual;
  sx+=t;s2+=t*t;s3+=t*t*t;s4+=t*t*t*t;
  sy+=residual;sxy+=t*residual;s2y+=t*t*residual;
 }
 const double a=s2-sx*sx/W12_SR_POINTS,b=s3-sx*s2/W12_SR_POINTS,c=s4-s2*s2/W12_SR_POINTS;
 const double d=sxy-sx*sy/W12_SR_POINTS,e=s2y-s2*sy/W12_SR_POINTS;
 const double det=a*c-b*b;
 if(det<=0)return false;
 const double v=(d*c-e*b)/det,k=(e*a-d*b)/det;
 const double offset=(sy-v*sx-k*s2)/W12_SR_POINTS;
 // Use the derivative two seconds into the next five-second interval.
 const double forecast=v+4*k;
 if(forecast< -50000||forecast>50000||k< -20||k>20)return false;
 for(unsigned i=0;i<=last;i++){
  const double error=y[i]-offset-x[i]*(v+x[i]*k);
  if(error< -450||error>450)return false;
 }
 *rate=(int32_t)(forecast+(forecast<0?-0.5:0.5));
 *phase=(int32_t)(offset+(offset<0?-0.5:0.5));
 return true;
}
