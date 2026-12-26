/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
/* Drive the same physical entry and wake boundaries as the worker. */
static void gap(struct lp_power *p){
 if(!power_gap(p))return;
 p->parked=1;
 power_account(p,p->wake);
 p->parked=0;
}
static void power_vectors(void){
 uint32_t saved=lp_radio_setting;
 for(unsigned selector=8;selector<=11;selector++){
  lp_radio_setting=lp_profile_word(selector,0);
  const struct lp_profile *q=lp_current();
  assert(q->schedule==(selector==8?12:selector));
  uint32_t t=UINT32_MAX-30000,beat=q->beat/1000;
  struct lp_power a={.start=t,.last=t};
  for(unsigned n=0;n<=2*q->meta_beats;n++){
   uint32_t slot=t+n*beat,s=slot+q->schedule_window[0]/1000;
   if(!(n%q->meta_beats)){
    unsigned len=(lp_duration(LP_META)-9001)/1000;
    gap(&a);power_packet(&a,q,LP_META,slot+len+2,slot+len,len,1,n>=4);
    s+=len;
   }
   unsigned len=(lp_duration(LP_SYNC)-9001)/1000;
   gap(&a);power_packet(&a,q,LP_SYNC,s+len+2,s+len,len,1,n>=4);
   uint32_t f=s+len+q->rf[2]/1000;
   len=(lp_duration(LP_FOLLOW)-9001)/1000;
   gap(&a);power_packet(&a,q,LP_FOLLOW,f+len+2,f+len,len,1,n>=4);
   assert(a.standby<=a.tracking&&a.tracking<=a.elapsed);
   if(n<4)assert(!a.standby);
  }
  assert(!a.losses&&!a.unknown&&a.seen[0]==3&&a.seen[1]==a.seen[2]);
  if(selector==11){assert(!a.standby);continue;}
  assert(a.tracking&&a.standby*100/a.tracking>=80&&a.standby*100/a.tracking<=90);
  /* A valid fit alone cannot restart standby after a lost META. */
  struct lp_power recovery=a;
  power_loss(&recovery);
  uint32_t held=recovery.standby;
  for(unsigned i=0;i<=4;i++){
   uint32_t start=a.last+(i+1)*beat;
   if(i==1)power_packet(&recovery,q,LP_META,start+102,start+100,100,1,1);
   uint32_t end=start+q->schedule_window[0]/1000+200;
   power_packet(&recovery,q,LP_SYNC,end+2,end,100,1,1);
   end+=q->rf[2]/1000+100;
   power_packet(&recovery,q,LP_FOLLOW,end+2,end,100,1,1);
   assert(recovery.standby==held);
   assert(recovery.expected==(i==4?LP_SYNC:0));
  }
  for(unsigned i=0;i<3;i++){
   struct lp_power b=a;
   b.expected=LP_META+i;
   power_loss(&b);
   assert(b.missed[i]==1&&!b.expected&&b.losses==1&&!b.good);
   power_packet(&b,q,LP_SYNC,b.last+beat,b.last+beat-1,30,1,1);
   assert(!b.expected);
  }
  struct lp_power b=a;
  assert(b.expected==LP_SYNC);
  power_packet(&b,q,LP_META,b.last+beat,b.last+beat-1,30,1,0);
  assert(b.good==1&&!b.expected&&b.losses==1&&b.missed[1]==1);
  power_packet(&a,q,LP_SYNC,a.last+beat,a.last+beat-1,30,0,1);
  assert(a.unknown==1&&!a.expected&&a.missed[1]==1);
 }
 lp_radio_setting=saved;
 puts("PASS standby, full control intervals, wrap, losses and unknown edges");
}
