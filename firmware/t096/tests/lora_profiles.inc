/* Copyright (c) 2026 Jonathan Yantis. MIT. Included by the owner fixture. */
static void change_profile(unsigned schedule,uint32_t delay){
 r2_lora_request(false);
 for(unsigned i=0;i<100&&!atomic_get(&closed);i++)step();
 assert(r2_lora_restart()==-EACCES);
 assert(!r2_lora_profile_request(schedule,delay));
 step();
 assert(LP_SCHEDULE==schedule&&!(atomic_get(&flags)&REQUESTED)&&!owner.active);
 r2_lora_request(true);
}
static void profile_case(unsigned mode){
 if(mode==69){
  assert(lp_boot_word(11)==lp_profile_word(11,1763750u));
  init(true);change_profile(11,0);
  assert(lp_delay_ns()==0); /* Explicit USB calibration bypasses the prior. */
  assert(!t096_sr_model()&&sr_rate_noise(0)==.08f);
  struct rc8_export map=source();r2_lora_source_publish(&map);
  assert(LP_SF==5&&LP_CR==3&&LP_BEAT_US==1000000&&LP_META_BEATS==60);
  assert(sr_grid_trim(1000,0,false,true)==123);
  struct lp_rx hf={0};
  for(unsigned j=1;j<=10;j++){
   hf.last_epoch=1;hf.last_tick=16000000ULL*j;hf.last_tx_ns=1000000000ULL*j;
   hf.highest=2*j;hf.accepted=j;hf.update_due=true;
   hf.follow_tick=hf.last_tick+4608000+(j==6?64:0);
   lp_rx_update(&hf);
   assert(hf.follow_used==(j>1&&j!=6));
   assert(hf.filter.bank.ns==hf.last_tx_ns+(hf.follow_used?288000000ULL:0));
  }
  assert(hf.filter.bank.used==1);
  const sr_bank *bank=&hf.filter.bank;
  assert(sr_clock_rms_ns(bank,bank->tick,bank->ns)<350);
  assert(sr_clock_rms_ns(bank,bank->tick-1,bank->ns)==UINT32_MAX);
  assert(sr_clock_rms_ns(bank,bank->tick,bank->ns+1000)>1000);
  /* The HF shelf carries less phase information than the peak. Check
   * both signs, the inferred FOLLOW shift and the broad fallback. */
  float g,i,peak_info;
  assert(hf_moments(-350,1600,true,&g,&peak_info)&&g>0);
  assert(hf_moments(-230,1600,true,&g,&i)&&g<0);
  assert(hf_moments(250,1600,true,&g,&i)&&i<peak_info);
  assert(hf_moments(-405,1600,false,&g,&i)&&fabsf(i-peak_info)<1.e-8f);
  assert(!hf_moments(-900,1600,true,&g,&i));
  assert(!hf_moments(0,60000,true,&g,&i));
  assert(!hf_moments(-899,1600,true,&g,&i));
  for(int v=-600;v<900;v+=5){
   assert(hf_moments(v,1600,true,&g,&i));
   assert(isfinite(g)&&isfinite(i)&&1600*i<1.f&&1600*i>-.17f);
  }
  sr_bank warm=hf.filter.bank;
  warm.history=16;
  warm.a[0].e=warm.a[0].l=warm.a[0].m=0;
  assert(sr_update(&warm,warm.tick+16000000,warm.ns+1000000320,22,11,true));
  assert(fabsf(warm.a[0].e-.0001f)<1.e-8f);
  sr_bank mix={.used=2,.history=2};
  for(unsigned i=0;i<2;i++)mix.a[i]=(sr_branch){.logw=logf(.5f),.phase=i?30.f:-30.f,.p=1600.f,.d=100.f};
  /* Keep equal and opposite errors symmetric. Profile switches must not
   * carry the LR/MR allowance into the next profile or change the bank. */
  uint32_t saved=lp_radio_setting;
#ifdef CONFIG_BOARD_HT1
  const unsigned expected[]={1202,379,50,83};
#else
  const unsigned expected[]={207,50,50,83};
#endif
  for(unsigned schedule=8;schedule<=11;schedule++){
   lp_radio_setting=lp_profile_word(schedule,0);
   assert(sr_clock_rms_ns(&mix,0,0)==expected[schedule-8]);
   mix.history=1;
   assert(sr_clock_rms_ns(&mix,0,0)==UINT32_MAX);
   mix.history=2;
  }
  lp_radio_setting=saved;
  assert(sr_clock_rms_ns(&mix,0,0)==83);
  assert(sr_clock_rms_ns(&mix,32000000,2000000000)>83);
  mix.a[1].p=NAN;
  assert(sr_clock_rms_ns(&mix,0,0)==UINT32_MAX);
  /* An isolated 3 us error should change the HF rate less than a 900 ns
   * error. Neither can erase history or block the next update. */
  sr_bank spike=hf.filter.bank,normal=spike;
  uint64_t next=spike.tick+16000000;
  assert(sr_update(&spike,next,spike.ns+1000003000,22,11,true));
  assert(sr_update(&normal,next,normal.ns+1000000900,22,11,true));
  assert(spike.history==11&&fabsf(spike.a[0].rate)<fabsf(normal.a[0].rate));
  assert(sr_update(&spike,next+16000000,hf.filter.bank.ns+2000000000,24,12,true));
  /* Repeat after warmup, relative to the predicted rate. The learned
   * rate need not be zero even on an ideal synthetic grid. */
  spike=normal=hf.filter.bank;
  spike.history=normal.history=16;
  float prior=spike.a[0].rate+spike.a[0].slope;
  assert(sr_update(&spike,next,spike.ns+1000003000,22,11,true));
  assert(sr_update(&normal,next,normal.ns+1000000900,22,11,true));
  assert(fabsf(spike.a[0].rate-prior)<fabsf(normal.a[0].rate-prior));
  assert(LP_CAP_US==130000000&&lp_duration(LP_META)==32288);
  assert(lp_duration(LP_SYNC)==16608&&lp_duration(LP_FOLLOW)==17952);
  while(!owner.sent[2]&&now_us<20000000)drive_to(now_us+2000);
#ifdef SR_TX_TIMING
  assert(owner.active&&worker_priority()==8);
#endif
  uint64_t first=role.tx.reservation.slot_us;
  drive_to(first+LP_HOUR_US-PRECHARGE_LEAD_US-10000);
  printf("HF META=%u SYNC=%u FOLLOW=%u charged=%llu\n",owner.sent[1],owner.sent[2],owner.sent[3],(unsigned long long)lp_charged(&role.tx.core.durable,now_us));fflush(stdout);
  assert(!owner.late&&owner.sent[1]==60&&owner.sent[2]==3600&&owner.sent[3]==3600);
  assert(lp_charged(&role.tx.core.durable,now_us)==126353280);
  return;
 }
 if(mode==67){
  init(false);step();step();
  assert(LP_SCHEDULE==11&&published.scanning&&published.radio_schedule==11);
  assert(scan_loss_deadline(0)==4890000);
  now_us=scan.until;for(unsigned j=0;j<10;j++)step();
  assert(LP_SCHEDULE==10&&published.scanning&&published.radio_schedule==10);
  assert(r2_lora_select_profile(9)==-EACCES);
  for(unsigned pass=0;pass<3;pass++){
   assert(scan_loss_deadline(0)==(pass==0?23510000:pass==1?72410000:132410000));
   now_us=scan.until;for(unsigned j=0;j<10;j++)step();
   assert(LP_SCHEDULE==(pass==0?9:pass==1?8:11)&&published.scanning&&owner.active);
  }
  now_us=scan.until;for(unsigned j=0;j<10;j++)step();
  uint8_t ctx[16]={1};
  struct lp_packet p={.schedule=10,.kind=LP_SYNC,.cursor=4};
  uint64_t t=now_us+1000000;
  struct r2_lora_hw_event h={.capture_epoch=7,.length=LP_SYNC_BYTES};
  assert(!lp_encode(h.frame,sizeof h.frame,&p,ctx,&test_group));
  scan_hint(&h,t);
  p.kind=LP_FOLLOW;p.utc_ns=1000000000000ULL;p.cursor=6;h.length=LP_FOLLOW_BYTES;
  assert(!lp_encode(h.frame,sizeof h.frame,&p,ctx,&test_group));
  scan_hint(&h,t+350000);assert(!scan.candidate);
  p.cursor=4;assert(!lp_encode(h.frame,sizeof h.frame,&p,ctx,&test_group));
  h.capture_epoch=8;scan_hint(&h,t+350000);assert(!scan.candidate);
  h.capture_epoch=7;scan_hint(&h,t+350000);report(t+400000);
  assert(scan.candidate&&!published.scanning&&!published.context_known&&!role.rx.have_pair&&!role.watch.admitted);
  uint64_t limit=scan.meta_limit;
  scan.until=limit+1000;now_us=limit;for(unsigned j=0;j<10;j++)step();
  assert(LP_SCHEDULE==9&&published.scanning&&!role.rx.cached);
  struct lp_packet m={.kind=LP_META,.schedule=9,.serial=1,.time_valid=true,.has_pair=true,
   .delay_10ms=658,.utc_ns=UINT64_C(1000000000000),.tz={0,INT16_MIN},
   .scope={.emitter=3,.boot=2,.root=3,.root_boot=2,.epoch=1,.stream=1,.seed=17,.kind=1}};
  t=now_us+1000000;rx(&m,t,t+450000);assert(scan.admitted&&role.rx.cached&&!published.scanning);
  assert(scan.until==t+72410000);
  for(unsigned i=0;i<=4;i+=4){
   uint64_t event=t+7000000+i*LP_BEAT_US;
   p.kind=LP_SYNC;p.schedule=9;p.cursor=2*i;rx(&p,event,event+200000);
   p.kind=LP_FOLLOW;p.utc_ns=m.utc_ns+event*1000;rx(&p,event+2700000,event+2900000);
   assert(scan.admitted&&scan.until==event+72410000);
   now_us=event+58000000;step();assert(scan.admitted&&LP_SCHEDULE==9);
  }
  now_us=scan.until-5000;step();assert(LP_SCHEDULE==9&&owner.active);
  now_us=scan.until;for(unsigned j=0;j<10;j++)step();
  assert(LP_SCHEDULE==11&&published.scanning&&!role.rx.cached&&!role.watch.admitted&&replay[0].serial==1);
  /* A USB-selected receiver keeps its calibration for that dwell only.
   * Reproduce a field unit leaving a bench on MR, then losing the TX. */
  change_profile(9,51363846);
  for(unsigned j=0;j<10;j++)step();
  assert(owner.active&&scan.automatic&&LP_SCHEDULE==9&&lp_delay_ns()==51363846);
  m.serial=2;m.cursor=12;m.scope.stream=2;m.utc_ns+=UINT64_C(500000000000);
  t=now_us+1000000;rx(&m,t,t+450000);
  assert(scan.admitted&&role.rx.cached&&!published.scanning);
  now_us=scan.until;for(unsigned j=0;j<10;j++)step();
  assert(owner.active&&published.scanning&&LP_SCHEDULE==11&&!role.rx.cached&&replay[0].serial==2);
  now_us=scan.until;for(unsigned j=0;j<10;j++)step();
  assert(owner.active&&published.scanning&&LP_SCHEDULE==10);
  change_profile(11,1763690);
  for(unsigned j=0;j<10;j++)step();
  assert(owner.active&&scan.automatic&&published.scanning&&LP_SCHEDULE==11&&lp_delay_ns()==1763690);
  now_us=scan.until;for(unsigned j=0;j<10;j++)step();
  assert(owner.active&&published.scanning&&LP_SCHEDULE==10);
  assert(!r2_lora_mode_request(false));
  for(unsigned j=0;j<100&&!atomic_get(&closed);j++)step();
  assert(atomic_get(&closed)&&!owner.active);
  assert(!r2_lora_mode_request(false));
  for(unsigned j=0;j<10;j++)step();
  assert(owner.active&&published.scanning&&LP_SCHEDULE==11&&lp_delay_ns()==1763750);
  now_us=scan.until;for(unsigned j=0;j<10;j++)step();
  assert(owner.active&&published.scanning&&LP_SCHEDULE==10&&replay[0].serial==2);
  puts("PASS ordered profile scan, bounded hint, META admission, three-miss recovery, four-pair loss and replay floor");return;
 }
 if(mode==68){
  init(true);struct rc8_export map=source();r2_lora_source_publish(&map);
  for(unsigned i=0;i<4;i++){
   uint64_t end=now_us+120000000;
   while(!role.tx.core.durable.pending&&now_us<end)drive_to(now_us+2000);
   assert(role.tx.core.durable.pending);
   unsigned next=LP_SCHEDULE==8?11:LP_SCHEDULE-1;
   assert(r2_lora_select_profile(12)==-EINVAL);
   assert(!r2_lora_select_profile(LP_SCHEDULE)&&!atomic_get(&mode_request));
   uint32_t prior=owner.sent[3],serial=role.tx.core.durable.serial;
   uint64_t charge=lp_charged(&role.tx.core.durable,now_us);
   assert(!r2_lora_select_profile(next)&&r2_lora_select_profile(next)==-EBUSY);
   while(LP_SCHEDULE!=next&&now_us<end)drive_to(now_us+2000);
   assert(LP_SCHEDULE==next&&owner.sent[3]==prior+1&&!role.tx.core.durable.pending);
   assert(role.tx.core.durable.serial>=serial&&lp_charged(&role.tx.core.durable,now_us)>=charge);
   assert(!role.tx.context_ready&&transmitter&&(atomic_get(&flags)&REQUESTED));
   map=source();r2_lora_source_publish(&map);
  }
  puts("PASS direct TX selection completes every pending pair and preserves budget and role");return;
 }
 if(mode==56){
  init(false);change_profile(8,0);
  assert(r2_lora_restart()==-EACCES);
  assert(r2_lora_profile_request(9,0)==-EBUSY);
  struct lp_packet m={.kind=LP_META,.schedule=8,.serial=1,.time_valid=true,.has_pair=true,
   .delay_10ms=622,.utc_ns=UINT64_C(1000000000000),.tz={0,INT16_MIN},
   .scope={.emitter=3,.boot=2,.root=3,.root_boot=2,.epoch=1,.stream=1,.seed=17,.kind=1}};
  uint8_t lr[112],mr[112],ctx[16],old[16];struct lp_packet decoded;
  assert(!lp_encode(lr,sizeof lr,&m,NULL,&test_group));
  assert(!lp_context(old,&m.scope,8,&test_group));
  step();rx(&m,10000000,10700000);
  assert(role.rx.cached);
  change_profile(9,50000000);
  assert(!role.rx.cached&&!role.watch.rx.cached&&!role.rx.pending&&replay[0].serial==1);
  assert(lp_decode(&decoded,lr,sizeof lr,NULL,&test_group));
  assert(!lp_context(ctx,&m.scope,9,&test_group)&&memcmp(ctx,old,16));
  m.schedule=9;m.delay_10ms=658;m.serial++;m.utc_ns+=1000000000;m.scope.stream++;
  assert(!lp_encode(mr,sizeof mr,&m,NULL,&test_group));
  assert(!lp_decode(&decoded,mr,sizeof mr,NULL,&test_group));
  assert(lp_decode(&decoded,mr,sizeof mr-1,NULL,&test_group));
  mr[3]=8;assert(lp_decode(&decoded,mr,sizeof mr,NULL,&test_group));mr[3]=9;
  step();rx(&m,12000000,12400000);
  assert(role.rx.cached&&role.rx.observed_deadline_us==12000000-426496+LP_LEASE_US);
  for(unsigned i=0;i<=10;i++){
   uint64_t t=19000000+15000000*i;
   struct lp_packet p={.kind=LP_SYNC,.schedule=9,.cursor=2*i};
   rx(&p,t,t+131584);
   p.kind=LP_FOLLOW;p.utc_ns=m.utc_ns+t*1000;
   rx(&p,t+2700000,t+2864352);
   assert(role.rx.accepted==i+1&&role.rx.fit_count==i+1);
   assert(role.rx.trained==(i>=6)&&role.rx.last_tx_ns==p.utc_ns+50000000);
  }
  assert(role.rx.fit_count==11&&role.rx.filter.bank.history==11&&!role.rx.follow_used);
  assert(!t096_sr_model()&&sr_rate_noise(0)==sr_diffusion(0));
  change_profile(8,0);
  assert(lp_decode(&decoded,mr,sizeof mr,NULL,&test_group));
  assert(!role.rx.have_pair&&!role.watch.admitted&&replay[0].serial==2);
#ifdef R2_T096_TIMING_TRIAL
  assert(r2_lora_rx_gain_request(0x94)==-EACCES);
  change_profile(10,12815634);
  assert(r2_lora_rx_gain_request(0x94)==-EBUSY);
  m.schedule=10;m.cursor=22;m.delay_10ms=500;m.serial++;m.scope.stream++;m.utc_ns+=UINT64_C(180000000000);
  step();rx(&m,180000000,180140000);
  assert(role.rx.cached&&role.watch.admitted);
  assert(t096_sr_model()&&sr_rate_noise(0)==.01f&&sr_rate_noise(200)==sr_rate_noise(-500));
  assert(sr_rate_noise(100)>sr_rate_noise(0)&&sr_rate_noise(200)<.051f);
  sr_bank warm_sr={.tick=1,.ns=1,.used=1,.history=16,.a={{.p=100,.d=1}}};
  assert(sr_update(&warm_sr,80000001,5000000001ULL,2,2,true));
  assert(warm_sr.used&&fabsf(warm_sr.a[0].e-5.e-5f)<1.e-9f);
  assert(sr_diffusion(0)<sr_diffusion(100)&&sr_diffusion(200)==sr_diffusion(-500));
  struct sr_observer slow={.bank={.tick=1,.ns=100,.used=1,.history=2,
      .a={{.rate=5300,.p=100,.d=1,.e=.01f}}}};
  assert(sr_follow(&slow,1+5600000-40)&&slow.bank.ns==350000100);
  sr_bank drift={.used=1,.history=16,.tick=1,.context=1,
                 .a={{.phase=2,.rate=7,.slope=.5f}}};
  float prior_ns,prior_rate,prior_slope;
  assert(sr_bank_predict(&drift,1,64000001,&prior_ns,&prior_rate,&prior_slope));
  assert(prior_ns==34&&prior_rate==9&&prior_slope==.5f);
  assert(sr_grid_trim(0,0,false,false)==0&&sr_grid_trim(360,0,false,false)==126);
  assert(sr_grid_trim(-360,0,false,false)==2&&sr_grid_trim(360,16000000ULL*65536,true,false)==2);
  assert(sr_grid_trim(0,0,true,false)==0&&sr_grid_trim(INT32_MIN,0,false,false)==0);
  for(unsigned i=0;i<20;i++){
   uint64_t t=185000000+5000000*i;
   struct lp_packet p={.kind=LP_SYNC,.schedule=10,.cursor=22+2*i};
   rx(&p,t,t+41088);
   struct sr_observer alternate=role.rx.filter;
   p.kind=LP_FOLLOW;p.utc_ns=m.utc_ns+t*1000;
   rx(&p,t+350000,t+399280);
   assert(role.rx.accepted==i+1&&role.rx.filter.bank.count==i+1);
   assert(diagnostics.forecast.valid==(i>=16));
   assert(diagnostics.follow_used==(i>0));
   assert(role.rx.filter.bank.history==(i>=16?16:i+1));
   assert(role.rx.filter.bank.ns==role.rx.last_tx_ns+(i?350000000ULL:0));
   struct sr_observer invalid=role.rx.filter;
   assert(!sr_follow(&invalid,invalid.bank.tick+5600064));
   assert(!sr_follow(&invalid,invalid.bank.tick));
   assert(!sr_follow(&invalid,invalid.bank.tick+80000000));
   assert(invalid.bank.tick==role.rx.filter.bank.tick);
   if(i>=16){
    const struct lp_rx *r=&role.rx;
    sr_observe(&alternate,r->context,r->last_epoch,r->last_tick,r->last_tx_ns+900,r->highest,r->accepted);
    assert(alternate.result.valid&&alternate.result.error_ns==diagnostics.forecast.error_ns+900);
    assert(alternate.result.packet_error_ns==diagnostics.forecast.packet_error_ns+900);
    int offset=diagnostics.forecast.packet_error_ns-diagnostics.forecast.error_ns;
    assert(offset==105||offset==106); /* separately rounded in ns */
   }else{
    assert(!diagnostics.forecast.packet_error_ns);
   }
   step();assert(role.rx.filter.bank.count==i+1);
  }
  const struct lp_rx *r=&role.rx;
  for(unsigned fault=0;fault<5;fault++){
   struct sr_observer trial=role.rx.filter;
   if(!fault)trial.context[0]^=1;
   sr_observe(&trial,r->context,r->last_epoch+(fault==1),r->last_tick+(fault==2?160000000:80000000),
              r->last_tx_ns+5000000000ULL,r->highest+(fault==3?4:2),r->accepted+(fault==4?2:1));
   assert(!trial.result.valid&&trial.result.history==1&&!trial.result.packet_error_ns);
  }
  r2_lora_request(false);
  for(unsigned i=0;i<100&&!atomic_get(&closed);i++)step();
  assert(!r2_lora_sr_power_save_gain()&&r2_lora_rx_gain_request(0x95)==-EINVAL);
  assert(!r2_lora_rx_gain_request(0x94)&&r2_lora_sr_power_save_gain());
  assert(!r2_lora_rx_gain_request(0x96)&&!r2_lora_sr_power_save_gain());
  assert(!r2_lora_rx_gain_request(R2_LORA_RX_BYPASS)&&r2_lora_sr_rx_bypass());
  assert(!r2_lora_sr_power_save_gain());
  assert(!r2_lora_rx_gain_request(0x94)&&!r2_lora_sr_rx_bypass());
  change_profile(8,0);
  assert(!atomic_get(&sr_gain_selection)&&!role.rx.filter.bank.used&&!diagnostics.forecast.valid);
#endif
  puts("PASS MR 11/11 fit, 90s training, 150s history, independent correction, LR rollback");
  return;
 }
 init(true);
 if(mode!=59)change_profile(mode>=60?10:9,0);
 struct rc8_export m=source();r2_lora_source_publish(&m);
 if(mode>=63&&mode<=66){
  bool follow=mode==64||mode==66,withdraw=mode>=65;
#ifdef SR_TX_TIMING
  while(!owner.active&&now_us<20000000)drive_to(now_us+2000);
  assert(owner.active&&worker_priority()==9);
  while(owner.prepared_kind!=LP_META&&now_us<20000000)drive_to(now_us+2000);
  assert(owner.prepared_kind==LP_META&&worker_priority()==9);
#endif
  while(owner.prepared_kind!=(follow?LP_FOLLOW:LP_SYNC)&&now_us<20000000)drive_to(now_us+2000);
  assert(owner.prepared_kind==(follow?LP_FOLLOW:LP_SYNC));
  uint64_t slot=role.tx.core.durable.next_slot_us;
  uint64_t charged=lp_charged(&role.tx.core.durable,now_us);
  uint32_t cursor=role.tx.core.durable.cursor;
#ifdef SR_TX_TIMING
  assert(worker_priority()==9);
#endif
  fake_scheduling_abort=true;
  while(fake_scheduling_abort&&now_us<slot)step();
  assert(!fake_scheduling_abort&&owner.stopping&&owner.tx_kind==(follow?LP_FOLLOW:LP_SYNC));
#ifdef SR_TX_TIMING
  assert(worker_priority()==10);
#endif
  assert(role.tx.core.durable.cursor==cursor&&role.tx.core.durable.pending==(follow?2:1));
  if(withdraw)r2_lora_source_withdraw();
  drive_to(now_us+200000);
  assert(!role.tx.core.durable.pending&&role.tx.core.durable.cursor==cursor+(follow?1:2));
  assert(lp_charged(&role.tx.core.durable,now_us)==charged);
  fprintf(stderr,"mode=%u hold=%d retry=%llu slot=%llu\n",mode,!!(atomic_get(&flags)&RESTART_HELD),(unsigned long long)retry_at_us,(unsigned long long)slot);
  if(withdraw){
   assert(atomic_get(&flags)&RESTART_HELD);
   drive_to(now_us+10000000);
   assert(!owner.active&&!owner.sent[3]);
  }else{
   assert(!(atomic_get(&flags)&(RESTART_PENDING|RESTART_HELD))&&retry_at_us<=slot);
   drive_to(slot+LP_FRAME_END_US);
#ifdef SR_TX_TIMING
   assert(owner.active&&worker_priority()==9);
#else
   assert(worker_priority()==11);
#endif
   assert(owner.sent[2]==(follow?2:1)&&owner.sent[3]==1&&role.tx.stream==1);
   assert(!atomic_get(&faulted)&&!owner.error);
  }
  puts("PASS SR scheduling abort, conservative retirement and source fencing");
  return;
 }
 if(mode==61||mode==62){
  while(owner.stage!=2&&now_us<20000000)drive_to(now_us+2000);
  assert(owner.stage==2&&owner.sent[2]==1&&!owner.sent[3]);
  uint64_t slot=role.tx.core.durable.next_slot_us;
  uint64_t charged=lp_charged(&role.tx.core.durable,now_us);
  uint32_t cursor=role.tx.core.durable.cursor;
  now_us=owner.last_sync_us+LP_FOLLOW_LATEST_US+10000;
  step();
  assert(owner.late==1&&owner.stopping&&role.tx.core.durable.pending==2);
  assert(!(atomic_get(&flags)&(RESTART_PENDING|RESTART_HELD)));
  if(mode==62)r2_lora_source_withdraw();
  drive_to(now_us+200000);
  assert(!role.tx.core.durable.pending&&role.tx.core.durable.cursor==cursor+1);
  assert(lp_charged(&role.tx.core.durable,now_us)==charged);
  if(mode==62){
   assert(atomic_get(&flags)&RESTART_HELD);
   drive_to(now_us+10000000);
   assert(!owner.active&&owner.sent[2]==1&&!owner.sent[3]);
  }else{
   assert(retry_at_us<=slot);
   drive_to(slot+LP_FRAME_END_US);
   assert(owner.sent[2]==2&&owner.sent[3]==1&&role.tx.stream==1);
   assert(!atomic_get(&faulted)&&!owner.error);
  }
  puts("PASS SR late FOLLOW retirement, next-slot recovery and concurrent source withdrawal");
  return;
 }
 if(mode==60){
#ifdef R2_T096_TIMING_TRIAL
  assert(r2_lora_rx_gain_request(0x94)==-EACCES);
#endif
  /* Keep enough launch room for a 1.35 s scheduling delay. Even a late
   * FOLLOW must finish inside both the slot and the original RX window. */
  assert(LP_FOLLOW_OFFSET_US+1350000<LP_FOLLOW_LATEST_US);
  assert(LP_LAUNCH_PAD_US>1350000&&LP_BEAT_US+LP_LAUNCH_PAD_US+50000<LP_CADENCE_BOUND_US);
  assert(LP_FRAME_END_US<LP_BEAT_US);
  uint64_t end=lp_duration(LP_SYNC)+LP_FOLLOW_LATEST_US+lp_duration(LP_FOLLOW);
  assert(end<LP_PENDING_US&&LP_SYNC_OFFSET_US+LP_LAUNCH_PAD_US+end<LP_FRAME_END_US);
  assert(LP_META_PROCESS_US==1131200&&LP_META_BEATS==36&&LP_SF==8);
  assert(LP_BEAT_US==5000000&&LP_TRAIN_US==30000000);
#ifdef R2_T096_TIMING_TRIAL
  assert(LP_WINDOW_US==80000000);
  struct lp_rx probe={.cached=true};
  for(unsigned i=0;i<18;i++){
   uint64_t t=(i+1u+(i>=16))*LP_BEAT_US;
   struct lp_packet sample={.kind=LP_FOLLOW,.schedule=10,.cursor=2*(i+1+(i>=16)),
    .utc_ns=UINT64_C(1000000000000)+t*1000+((i*i*397u)%1301u)};
   uint64_t epoch=i==17?2:1;
   assert(lp_rx_watch_sync(&probe,sample.cursor,t*16,epoch,t,t));
   assert(lp_rx_watch_follow(&probe,&sample,epoch,t+1000000));
   if(i<16)assert(probe.trained==(i>=6));
   if(i==15)assert(probe.fit_count==16&&abs(probe.phase_offset_ns)<1000&&probe.filter.bank.used);
   if(i==16)assert(probe.fit_count==16&&probe.trained);
   if(i==17)assert(probe.fit_count==1&&!probe.trained);
  }
#else
  assert(LP_WINDOW_US==50000000);
#endif
  while(!role.tx.reservation.slot_us&&now_us<20000000)drive_to(now_us+2000);
  uint64_t first=role.tx.reservation.slot_us;
  assert(first);
  drive_to(first+LP_HOUR_US-PRECHARGE_LEAD_US-10000);
  fprintf(stderr,"SR META=%u SYNC=%u FOLLOW=%u charge=%llu late=%u\n",owner.sent[1],owner.sent[2],owner.sent[3],(unsigned long long)lp_charged(&role.tx.core.durable,now_us),owner.late);
  assert(owner.sent[1]==20&&owner.sent[2]==720&&owner.sent[3]==720);
  assert(lp_charged(&role.tx.core.durable,now_us)==82288960);
#ifdef R2_T096_TIMING_TRIAL
  struct sync_projection trace=diagnostics.projection;
  assert(trace.tick&&trace.ns==role.tx.sync_ns&&trace.map_generation==m.map_generation);
  struct rc8_correction expected;
  assert(rc8_export_event(&expected,&m,1,(struct rc8_event){.tick=trace.tick,
   .capture_epoch=trace.epoch,.kind=RC8_EVENT_TX_START}));
  assert(trace.ns==expected.event_ns&&trace.age_us==expected.map_age_us);
  assert(trace.cursor==1438&&trace.stream==role.tx.stream&&trace.epoch==m.capture_epoch);
  char json[3072];int length=r2_lora_diagnostics_json(json,sizeof json,0);
  assert(length>0&&length<(int)sizeof json-96&&strstr(json,"\"tx_projection\":["));
  assert(prior_projection.cursor==1436&&prior_projection.ns<trace.ns);
  assert(strstr(json,"\"prior_tx_projection\":[1,1436,")&&strstr(json,"],\"utc_accuracy\":"));
  int small=r2_lora_diagnostics_json(json,(size_t)length,0);
  assert(small>0&&small<length&&!strstr(json,"prior_tx_projection")&&strstr(json,"tx_projection"));
#endif
  change_profile(8,0);
  assert(lp_charged(&role.tx.core.durable,now_us)==82288960);
  return;
 }
 if(mode==57){
  assert(LP_META_PROCESS_US==1426496&&LP_META_BEATS==24);
  /* Count one hour of slots, excluding boot acquisition and reservation
   * for the first slot of the next hour. */
  drive_to(12000000);
  uint64_t first=role.tx.reservation.slot_us;
  drive_to(first+LP_HOUR_US-PRECHARGE_LEAD_US-10000);
  printf("MR META=%u SYNC=%u FOLLOW=%u\n",owner.sent[1],owner.sent[2],owner.sent[3]);
  assert(owner.sent[1]==10&&owner.sent[2]==240&&owner.sent[3]==240);
  assert(lp_charged(&role.tx.core.durable,now_us)==80189600);
  return;
 }
 drive_to(14000000);
 assert(role.tx.core.durable.pending);
 for(unsigned i=0;i<3;i++){
  uint64_t at=now_us,debt=lp_charged(&role.tx.core.durable,at);
  uint32_t meta=owner.sent[1],cursor=role.tx.core.durable.cursor,stream=role.tx.stream;
  assert(!r2_lora_restart()&&!r2_lora_restart());
  while(owner.sent[1]==meta&&now_us-at<20000000)drive_to(now_us+2000);
  assert(owner.sent[1]==meta+1&&role.tx.stream==stream+1&&role.tx.core.durable.cursor>=cursor);
  assert(lp_charged(&role.tx.core.durable,now_us)>debt&&!atomic_get(&faulted));
  printf("PASS schedule %u restart to META completion %llu us\n",LP_SCHEDULE,(unsigned long long)(now_us-at));
  drive_to(now_us+11000000);
 }
}
