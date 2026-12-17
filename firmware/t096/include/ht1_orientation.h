/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>
#include <stdbool.h>

struct ht1_orientation {
 uint32_t first,last;
 bool pending,flipped;
};

/* Signed acceleration toward the normal top edge, in mg. Require a
 * near-static load and a cone about the opposite landscape orientation.
 * Lost samples, intermediate poses and sleep break the dwell. */
static inline bool ht1_orient(struct ht1_orientation *o,uint32_t now,int side,int up,int face)
{
 int g2=side*side+up*up+face*face;
 int opposite=o->flipped?up:-up;
 if(g2<850*850||g2>1150*1150||opposite<800||4*opposite*opposite<3*g2){
  o->pending=false;
 }else{
  if(!o->pending||now-o->last>250)o->first=now;
  o->pending=true;
  o->last=now;
  if(now-o->first>=500){
   o->flipped=!o->flipped;
   o->pending=false;
  }
 }
 return o->flipped;
}

/* Screen axes are right, top, out of the glass. Project the screen's right
 * axis onto the horizon, then cross with gravity to get horizontal forward.
 * This also works when the top edge points straight up. At portrait angles
 * the horizontal right axis disappears, so omit the arrow. Magnetic inputs
 * are signed high words from the MMC5983MA (2048 counts per gauss). */
static inline uint8_t ht1_heading(int x,int y,int z,int mx,int my,int mz,bool flipped)
{
 int g2=x*x+y*y+z*z;
 if(g2<900*900||g2>1100*1100||y*y+z*z<250000)return 0;
 if(mx>2800||mx< -2800||my>2800||my< -2800||mz>2800||mz< -2800)return 0;
 int field=mx*mx+my*my+mz*mz;
 if(field<350*350||field>2800*2800)return 0;
 int n=(z*my-y*mz)/1000;
 int e=(x*((y*my+z*mz)/1000)-mx*((y*y+z*z)/1000))/1000;
 if(n*n+e*e<140*140)return 0;
 static const int8_t sine[16]={0,49,90,117,127,117,90,49,0,-49,-90,-117,-127,-117,-90,-49};
 int best=0;
 unsigned sector=0;
 for(unsigned i=0;i<16;i++){
  int score=n*sine[(i+4)%16]+e*sine[i];
  if(score>best){best=score;sector=i;}
 }
 return 1+(sector^(flipped?8:0));
}

/* The USB edge is the normal top. Acceleration points up at rest.
 * Map both packages to screen coordinates after removing the per-card
 * magnetic offsets in native sensor order. */
static inline uint8_t ht1_update_pose(struct ht1_orientation *o,uint32_t now,
 const int16_t a[3],const int16_t m[3],bool magnetic,const int16_t offset[3])
{
 int right=a[1]*1000/16384,top=-a[0]*1000/16384,face=a[2]*1000/16384;
 ht1_orient(o,now,right,top,face);
 if(!magnetic)return 0;
 return ht1_heading(right,top,face,m[1]-offset[1],offset[0]-m[0],offset[2]-m[2],o->flipped);
}
