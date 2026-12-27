/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
static void hf_source(void){
 struct rc8_export m=source();
 m.from_tick=m.anchor_tick=now_us*16;
 m.anchor_ns+=now_us*1000;
 m.until_tick=m.anchor_tick+3*R2_CAPTURE_HZ;
 m.expires_ns=m.anchor_ns+3000000000ULL;
 m.map_generation=(uint32_t)(now_us/1000000)+1;
 r2_lora_source_publish(&m);
}
static void hf_tick(void){
 if(now_us/1000000!=role.tx.maps[0].anchor_tick/R2_CAPTURE_HZ)hf_source();
 step();
 if(owner.tx_kind)done(sent_at_us,owner.tx_kind);
}
static unsigned hf_races;
static void hf_race(void){
 ++now_us;hf_source();
 if(--hf_races)projection_hook=hf_race;
}
static void hf_test(const char *mode){
 bool wrap=!strcmp(mode,"hf-wrap");
 const uint64_t boundary=(UINT64_C(1)<<32)*1000;
 if(wrap)now_us=boundary-25000000;
 init(true);assert(!r2_lora_select_profile(11));step();assert(LP_HF);
 hf_source();
 uint64_t start=now_us;
 while(!owner.sent[3]&&now_us<start+10000000)hf_tick();
 assert(owner.sent[3]==1&&!owner.error);
 uint32_t first_generation=generation;
 if(!strcmp(mode,"hf-frozen")){
  r2_lora_watchdog_poll();
  now_us+=R2_LORA_WORKER_MS*1000u;
  r2_lora_watchdog_check();
  assert(r2_diag_scratch.lora.terminal);
  r2_diag_scratch.lora.record[0]=R2_LORA_FAULT_MAGIC;
  r2_lora_watchdog_poll();
  char buf[2900];r2_hf_json(buf,sizeof buf,0);
  assert(strstr(buf,"\"reason\":3")&&strstr(buf,"\"fault\":[1280464689,"));
  puts("PASS frozen worker terminal evidence");return;
 }
 if(!strcmp(mode,"hf-race")||!strcmp(mode,"hf-revoke")){
  while(!owner.tx_kind&&now_us<start+10000000){
   if(now_us/1000000!=role.tx.maps[0].anchor_tick/R2_CAPTURE_HZ)hf_source();
   step();
  }
  assert(owner.tx_kind==LP_SYNC);
  hf_races=3;projection_hook=hf_race;done(sent_at_us,LP_SYNC);
  assert(owner.stage==4&&!hf_races&&owner.sent[2]==2);
  uint64_t end=owner.last_end_us;
  now_us=end+LP_FOLLOW_LATEST_US-4000;step();
  assert(owner.stopping&&owner.missing_map==1&&owner.sent[3]==1);
  assert(!(atomic_get(&flags)&RESTART_PENDING));
  bool revoke=!strcmp(mode,"hf-revoke");
  if(revoke)r2_lora_source_withdraw();
  step();
  assert(retry_at_us>=end+LP_PENDING_US&&!role.tx.core.durable.pending);
  if(revoke)assert((atomic_get(&flags)&RESTART_HELD)&&retry_at_us>=end+RESTART_HOLD_US);
  else{
   while(now_us<end+2000000&&owner.sent[3]==1)hf_tick();
   assert(owner.sent[3]==2&&role.tx.stream==1&&!hf_retried);
  }
  printf("PASS %s deferred SYNC expires, pending interval and source fencing preserved\n",mode);
  return;
 }
 if(wrap||!strcmp(mode,"hf-long")){
  uint32_t pairs=wrap?90:7500;
  uint64_t until=now_us+(uint64_t)pairs*1000000-700000;
  while(now_us<until)hf_tick();
  assert(owner.sent[3]==pairs&&owner.sent[2]==pairs&&owner.sent[1]==(pairs+59)/60);
  assert(!owner.refused&&!owner.late&&generation==first_generation&&!hf_retried);
  assert(!r2_diag_scratch.lora.terminal&&lp_charged(&role.tx.core.durable,now_us)<=LP_CAP_US);
  if(wrap){
   assert(now_us>boundary&&role.tx.core.durable.channel_end_ms[50]==UINT32_MAX);
   struct lp_tx t;struct lp_reservation r;
   assert(lp_tx_start(&t,17,now_us,now_us,1)&&lp_tx_reserve(&t,now_us,&r));
   assert(lp_tx_retire_quiescent(&t,now_us+10000));
   lp_radio_setting=0;assert(LP_LR62&&!lp_tx_reserve(&t,t.durable.next_slot_us,&r));
  }
  printf("PASS %s %u pairs, %u META, rolling budget and fresh source every second\n",mode,pairs,owner.sent[1]);
  return;
 }
 if(!strcmp(mode,"hf-hold")){
  r2_lora_source_withdraw();step();
  for(int i=0;i<15000;i++)step();
  assert(!hf_retried&&!owner.active&&!r2_diag_scratch.lora.terminal);
  hf_source();
  while(now_us<start+45000000)hf_tick();
  assert(owner.sent[3]>1);
  struct lp_checkpoint *d=&role.tx.core.durable;
  d->buckets[d->minute%61]=LP_CAP_US;
  uint64_t end=now_us+15000000;
  while(now_us<end)hf_tick();
  assert(!hf_retried&&!r2_diag_scratch.lora.terminal);
  puts("PASS HF source withdrawal and airtime hold inhibit recovery");
  return;
 }
 bool drift=!strcmp(mode,"hf-drift")||!strcmp(mode,"hf-repeat");
 if(drift)config_lost=true;
 uint64_t last=owner.last_pair_us;
 while(!hf_retried&&now_us<start+75000000){
  /* Keep SYNC advancing while every FOLLOW misses its deadline. */
  if(!drift&&owner.stage==2&&!owner.tx_kind)now_us=owner.last_sync_us+LP_FOLLOW_LATEST_US;
  hf_tick();
 }
 assert(hf_retried&&owner.stopping&&!owner.last_pair_us&&!published.active);
 if(!drift)assert(now_us-last>=10000000&&now_us-last<12000000&&owner.sent[2]>5&&owner.sent[3]==1);
 uint32_t cursor=role.tx.core.durable.cursor,stream=role.tx.stream,count=owner.sent[3];
 uint64_t charge=lp_charged(&role.tx.core.durable,now_us);
 stop_ack_missing=1;
 uint32_t gen=generation;
 for(int i=0;i<50;i++)hf_tick();
 assert(owner.stopping&&generation==gen&&role.tx.core.durable.cursor==cursor);
 stop_ack_missing=0;
 if(!strcmp(mode,"hf-persistent")){
  uint32_t began=progress_watch.since_ms;
  while(!r2_diag_scratch.lora.terminal&&now_us<last+310000000){
   if(owner.stage==2&&!owner.tx_kind)now_us=owner.last_sync_us+LP_FOLLOW_LATEST_US;
   hf_tick();
  }
  assert(r2_diag_scratch.lora.terminal&&owner.sent[3]==1&&hf_retried);
  assert((uint32_t)(k_uptime_get_32()-began)>=LP_FAULT_RESTART_MS);
  puts("PASS repeated partial HF sends still trip original 300s watchdog");return;
 }
 if(!strcmp(mode,"hf-repeat")){
  for(int i=0;i<2000&&!r2_diag_scratch.lora.terminal;i++)hf_tick();
  assert(r2_diag_scratch.lora.terminal&&generation==gen+1);
  puts("PASS HF repeated configuration loss escalates without reset loop");return;
 }
 config_lost=false;
 for(int i=0;i<2000&&owner.sent[3]==count;i++)hf_tick();
 assert(owner.sent[3]==count+1&&!hf_retried&&generation==gen+1&&role.tx.stream>stream);
 assert(role.tx.core.durable.cursor>cursor&&lp_charged(&role.tx.core.durable,now_us)>charge);
 assert(!owner.error&&!r2_diag_scratch.lora.terminal);
 for(int i=0;i<60;i++)hf_tick();
 r2_lora_watchdog_poll();
 char buf[2900];int n=r2_hf_json(buf,sizeof buf,0);
 assert(n>0&&n<(int)sizeof buf&&strstr(buf,"\"recoveries\":1")&&strstr(buf,"\"last\":{"));
 assert(strstr(buf,drift?"\"reason\":2":"\"reason\":1"));
 r2_hf_init(factory,physical_boot+1);
 r2_hf_json(buf,sizeof buf,0);
 assert(strstr(buf,"\"last\":null,\"previous\":{")&&strstr(buf,"\"incident\":{"));
 r2_hf_init(factory+1,physical_boot+2);
 r2_hf_json(buf,sizeof buf,0);
 assert(strstr(buf,"\"previous\":null,\"incident\":null"));
 printf("PASS %s recovery, quiescent ACK, source, budget, previous boot and device binding\n",mode);
}
