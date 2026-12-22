/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "ht1_orientation.h"
#include <assert.h>
int main(void)
{
 /* USB up is negative X. Each new edge needs a continuous dwell. */
 struct ht1_orientation card={0};
 const int16_t up[]={-16384,0,0},down[]={16384,0,0},side[]={0,16384,0};
 const int16_t flat[]={0,0,16384},incline[]={5604,0,15395};
 const int16_t bias[]={200,-100,50},north[]={-250,-100,1000},east[]={200,-550,1000};
 for(unsigned t=0;t<=600;t+=100)ht1_update_pose(&card,t,down,north,false,bias);
 assert(card.flipped);
 /* USB right. Reject a 24 degree lean, a brief upright pass, a gap
  * and a candidate edge reversal even with nominal 1g throughout. */
 const int16_t usb_right[]={0,-16384,0};
 for(unsigned t=700;t<=2200;t+=100)ht1_orient(&card,t,-910,410,0);
 assert(!card.pending&&!card.portrait);
 for(unsigned t=2300;t<=3100;t+=100)ht1_update_pose(&card,t,usb_right,north,false,bias);
 assert(!card.portrait);
 ht1_update_pose(&card,3500,usb_right,north,false,bias);
 assert(!card.portrait);
 ht1_update_pose(&card,3600,side,north,false,bias);
 for(unsigned t=3700;t<=4700;t+=100){
  ht1_update_pose(&card,t,usb_right,north,true,bias);
  assert(card.portrait==(t>=4700)&&card.flipped);
 }
 for(unsigned t=4800;t<=6000;t+=100)ht1_update_pose(&card,t,incline,north,false,bias);
 assert(card.portrait&&card.flipped);
 assert(ht1_update_pose(&card,6100,flat,north,true,bias)==13);
 for(unsigned t=6200;t<=7200;t+=100)ht1_update_pose(&card,t,side,north,true,bias);
 assert(card.portrait&&!card.flipped);
 assert(ht1_update_pose(&card,7300,flat,north,true,bias)==5);
 for(unsigned t=7400;t<=7900;t+=100)ht1_update_pose(&card,t,up,north,false,bias);
 assert(!card.flipped&&!card.portrait);
 assert(ht1_update_pose(&card,8000,flat,north,true,bias)==1);
 assert(ht1_update_pose(&card,8100,flat,east,true,bias)==5);
 assert(!ht1_update_pose(&card,8200,flat,east,false,bias));
 struct ht1_orientation o={0};
 for(unsigned t=0;t<1000;t+=100){
  assert(!ht1_orient(&o,t,0,0,1000));
  assert(!ht1_orient(&o,t,0,-350,940));
  assert(!ht1_orient(&o,t,1000,0,0));
  assert(!ht1_orient(&o,t,0,-1600,0));
  assert(!ht1_orient(&o,t,0,-820,570));
 }
 for(unsigned t=1000;t<1500;t+=100)assert(!ht1_orient(&o,t,0,-1000,0));
 assert(!ht1_orient(&o,1500,0,0,0));
 assert(!ht1_orient(&o,1600,0,-1000,0));
 for(unsigned t=2000;t<2500;t+=100)assert(!ht1_orient(&o,t,0,-980,170));
 assert(ht1_orient(&o,2500,0,-980,170));
 for(unsigned t=2600;t<4000;t+=100)assert(ht1_orient(&o,t,0,400,916));
 for(unsigned t=0;t<500;t+=100)assert(ht1_orient(&o,UINT32_MAX-250+t,0,1000,0));
 assert(!ht1_orient(&o,249,0,1000,0));
 assert(ht1_heading(0,0,1000,0,450,-950,false)==1);
 assert(ht1_heading(0,0,1000,-450,0,-950,false)==5);
 assert(ht1_heading(0,0,1000,0,450,-950,true)==9);
 assert(ht1_heading(0,1000,0,0,-950,-450,false)==1);
 assert(ht1_heading(0,-1000,0,0,950,-450,true)==1);
 assert(ht1_heading(0,1000,0,450,-950,0,false)==13);
 assert(!ht1_heading(1000,0,0,-950,450,0,false));
 assert(!ht1_heading(0,0,1000,0,0,1000,false));
 assert(!ht1_heading(0,0,1000,32000,0,0,false));
}
