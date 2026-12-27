/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "lora_ram_fixture.h"

static void lr_fit_vectors(void){
 struct lp_rx r={0};
 struct lp_pair early[4];
 for(unsigned i=0;i<4;i++)early[i]=(struct lp_pair){1+i*UINT64_C(480000000),1+i*UINT64_C(30000000000)};
 r.last_tick=early[3].tick;r.last_tx_ns=early[3].tx_ns;
 assert(!lr62_fit(&r,early,3)&&lr62_fit(&r,early,4));
 r.last_tx_ns+=12000;assert(!lr62_fit(&r,early,4));
 r.last_tx_ns-=24000;assert(!lr62_fit(&r,early,4));
 for(unsigned j=0;j<2;j++){
  int rate=j?-2100:375;
  for(unsigned i=1;i<=9;i++){
   r.fit_count=i;r.trained=i>=7;
   r.last_tick=UINT64_C(9000000000)+i*UINT64_C(480000000);
   r.last_tx_ns=UINT64_C(1798233462000000000)+i*(INT64_C(30000000000)+30*rate);
   lr_shadow_fit(&r);
   assert(r.trained==(i>=4));
   if(r.trained)assert(r.rate_ppb==rate&&r.phase_offset_ns==0);
  }
 }
 r.last_tick+=UINT64_C(480000000);r.last_tx_ns+=UINT64_C(30050000000);
 lr_shadow_fit(&r);assert(!r.trained);
}
static void tx_grid(void){
 struct lp_tx t;
 struct lp_reservation a;
 uint64_t first=10000000;
 assert(lp_tx_start(&t,17,0,first,0));
 bool seen[64]={0};
 for(unsigned i=0;i<64;i++){
  unsigned ch=lp_channel(t.order,i);
  assert(ch<64&&!seen[ch]);seen[ch]=true;
 }
 for(unsigned i=0;i<120;i++){
  uint64_t at=first+i*LP_BEAT_US;
  assert(lp_tx_reserve(&t,at,&a)&&a.cursor==2*i&&a.has_pair);
  assert(a.control==(i%6?0:LP_META));
  if(a.control)lp_tx_control_complete(&t);
  assert(lp_tx_confirm(&t,LP_SYNC,at+7242688));
  assert(lp_tx_confirm(&t,LP_FOLLOW,at+10026336));
 }
 assert(lp_charged(&t.durable,first+119*LP_BEAT_US)==81509440);
 assert(lp_tx_reserve(&t,first+122*LP_BEAT_US,&a)&&a.cursor==244);
 lp_tx_cancel(&t,true);
 assert(lp_tx_reserve(&t,first+123*LP_BEAT_US,&a)&&a.cursor==246);
 assert(lp_tx_refund_no_rf(&t,&a));
 assert(lp_tx_reserve(&t,first+124*LP_BEAT_US,&a)&&a.cursor==248);
 assert(lp_tx_retire_quiescent(&t,a.slot_us+10000000));
 assert(t.durable.cursor==250);
 t.durable.cursor=UINT32_MAX-3;
 assert(!lp_tx_reserve(&t,first+127*LP_BEAT_US,&a));
}

static void transmit_hour(void){
 init(true);
 /* TX is requested and closed until its first qualified source. */
 assert(!r2_lora_select_profile(9));step();assert(LP_SELECTOR==9);
 assert(!r2_lora_select_profile(8));step();assert(LP_LR62);
 struct rc8_export m=source();
 r2_lora_source_publish(&m);
 unsigned calls=0;
 while(now_us<UINT64_C(3600000000)){
  step();
  if(calls!=txs){
   ++calls;
   assert(sent[3]==12&&calls==txs);
   uint32_t cursor=role.tx.reservation.cursor;
   if(sent_len==112){
    assert(tuning_phy==R2_LORA_DTS);
    struct lp_packet meta;
    assert(!lp_decode(&meta,sent,112,NULL,&test_group));
    assert(meta.utc_ns==m.anchor_ns+role.tx.reservation.slot_us*1000);
   }
   else assert(tuning_phy==R2_LORA_FHSS&&
     tuning_channel==lp_channel(role.tx.core.order,cursor+(sent_len==32)));
   done(sent_at_us,owner.tx_kind);
  }
 }
 assert(!owner.error&&owner.sent[1]==20&&owner.sent[2]==120&&owner.sent[3]==120);
 puts("PASS LR62 one simulated hour, 20 META and 120 complete pairs");
}

static void auto_loss(void){
 init(false);step();step();
 for(unsigned i=0;i<3;i++){
  assert(LP_SCHEDULE==11-i);
  now_us=scan.until;for(int j=0;j<10;j++)step();
 }
 assert(LP_SCHEDULE==12&&tuning_phy==R2_LORA_DTS&&scan.automatic&&scan.until>now_us+180000000);
 uint64_t base=now_us+179000000;
 struct lp_packet m={.kind=LP_META,.schedule=12,.serial=1,.time_valid=true,.has_pair=true,
  .delay_10ms=622,.utc_ns=UINT64_C(1000000000000),.tz={0,INT16_MIN},
  .scope={.emitter=1,.boot=2,.root=1,.root_boot=2,.epoch=1,.stream=1,.seed=17,.kind=1}};
 unsigned expected=0,meta=0;
 for(unsigned i=0;i<120;i++){
  uint64_t slot=base+i*LP_BEAT_US;
  uint64_t late=i%12==0?1200000:0;
  assert(tuning_phy==R2_LORA_DTS);
  if(i==0){
   m.serial=i/6+1;m.utc_ns=1000000000000ULL+slot*1000;m.cursor=2*i;
   packet(&m,NULL,slot+late,slot+late+700000);meta++;
   assert(scan.admitted&&role.rx.serial==m.serial);
  }
  uint64_t at=slot+7000000+late+((i%3==0)?1200000:0);
  now_us=slot+5000000;step();
  /* Poll through the tune lead, stopping before the earliest launch. */
  for(unsigned j=0;j<10&&tuning_phy!=R2_LORA_FHSS;j++){now_us+=100000;step();}
  assert(tuning_phy==R2_LORA_FHSS&&tuning_channel==lp_channel(rx_order,2*i));
  struct lp_packet p={.kind=LP_SYNC,.schedule=12,.cursor=2*i};
  if(i%9!=3){
   packet(&p,role.rx.context,at,at+200000);
   assert(role.rx.pending&&tuning_channel==lp_channel(rx_order,2*i+1));
   if(i%9!=4){
    p.kind=LP_FOLLOW;p.utc_ns=1000000000000ULL+at*1000;
    packet(&p,role.rx.context,at+2800000,at+3000000);
    expected++;
   }
  }
  now_us=slot+18000000;step();
  assert(tuning_phy==R2_LORA_DTS&&role.rx.accepted==expected&&scan.admitted);
 }
 assert(expected==94&&meta==1);
 printf("PASS LR62 automatic discovery, %u/20 META received, %u/120 complete pairs with injected losses and launch jitter\n",meta,expected);
 now_us=scan.until;for(int j=0;j<10;j++)step();
 assert(LP_SCHEDULE==11&&published.scanning&&!role.rx.cached&&!role.watch.admitted);
}

#include "lora_power.inc"
#include "lora_hf_watch.inc"
int main(int argc,char **argv){
 power_vectors();
 if(argc>1&&argv[1][0]=='h'){hf_test(argv[1]);return 0;}
 if(argc>1&&argv[1][0]=='a'){auto_loss();return 0;}
 if(argc>1&&argv[1][0]=='t'){transmit_hour();return 0;}
 bool shadow=argc>1;
 assert(LP_LR62&&LP_SELECTOR==8&&LP_SF==8&&!LP_FAST_PAIR);
 assert(lp_duration(LP_SYNC)==252688&&lp_duration(LP_FOLLOW)==293648&&lp_duration(LP_META)==797456);
 lr_fit_vectors();tx_grid();
 init(false);
 r2_lora_request(false);
 step();
 assert(!r2_lora_profile_request(8,0));step();r2_lora_request(true);step();
 assert(owner.listening&&tuning_phy==R2_LORA_DTS&&LP_SCHEDULE==12);
 report(now_us);assert(published.rx_tuning==R2_RX_META);
 struct lp_packet m={.kind=LP_META,.schedule=12,.serial=1,.time_valid=true,.has_pair=true,
  .delay_10ms=622,.utc_ns=UINT64_C(1000000000000),.tz={0,INT16_MIN},
  .scope={.emitter=1,.boot=2,.root=1,.root_boot=2,.epoch=1,.stream=1,.seed=17,.kind=1}};
 uint8_t wire[112];
 assert(!lp_encode(wire,sizeof wire,&m,NULL,&test_group));
 struct lp_packet decoded;
 wire[3]=8;assert(lp_decode(&decoded,wire,sizeof wire,NULL,&test_group));
 wire[3]=12;wire[60]^=1;assert(lp_decode(&decoded,wire,sizeof wire,NULL,&test_group));
 packet(&m,NULL,10000000,10700000);
 struct lp_rx *r=&role.rx;
 assert(r->cached&&role.watch.admitted);
 uint8_t expected_order[64];
 assert(!lp_hop_order(expected_order,m.scope.seed)&&!memcmp(expected_order,rx_order,sizeof rx_order));
 report(now_us);
 assert(published.display_acquiring&&published.utc_us==m.utc_ns/1000+100000+now_us-10000000);
 assert(!published.rssi_valid&&!published.observer_available&&!published.time_valid&&!published.quality_known&&!published.choice);
 assert(published.display_until_us==r->observed_deadline_us&&!rf_observer.valid);
 struct r2_lora_view expired=published;
 view_advance(&expired,r->observed_deadline_us);
 assert(!expired.utc_us&&!expired.display_acquiring);
 role.watch.admission_epoch++;report(now_us);assert(!published.utc_us);
 role.watch.admission_epoch--;
 atomic_or(&flags,NORMAL);report(now_us);assert(!published.utc_us);
 atomic_and(&flags,~NORMAL);
 uint64_t lease=r->observed_deadline_us,physical=0;
 for(unsigned i=0;i<(shadow?120:23);i++){
  /* After four lost pairs even a USB-selected receiver must search.
   * Skip three slots while searching. Rejoin at the next genuine META
   * and require a new mapping, with the prior replay floor intact. */
  if(!shadow&&i==9){
   assert(r->accepted==3&&scan.automatic&&scan.admitted);
   for(unsigned n=0;n<4;n++){
    now_us=scan.until;for(unsigned j=0;j<10;j++)step();
    assert(LP_SELECTOR==11-n&&published.scanning&&!r->cached);
    assert(!r->accepted&&!r->trained&&replay[0].serial==1);
   }
   assert(now_us<370000000&&scan.until>370000000);
   m.serial=3;m.cursor=24;m.utc_ns+=UINT64_C(360000000000);
   packet(&m,NULL,370000000,370700000);
   assert(scan.admitted&&r->cached&&!r->trained);
   lease=r->observed_deadline_us;
  }
  unsigned slot=i+(!shadow&&i>=9?3:0);
  uint64_t at=17000000+slot*LP_BEAT_US;
  now_us=at-3500000;step();
  assert(tuning_phy==R2_LORA_FHSS&&tuning_channel==lp_channel(rx_order,2*slot));
  report(now_us);assert(published.rx_tuning==1+tuning_channel);
  struct lp_packet p={.kind=LP_SYNC,.schedule=12,.cursor=2*slot};
  if((shadow&&(i==32||i==33))||(!shadow&&(i==1||i==5||i==6||i==7||i==8))){
   p.cursor+=2;packet(&p,r->context,at,at+200000);
   assert(!r->pending&&!role.watch.rx.pending);
  }else{
   packet(&p,r->context,at,at+200000);
   assert(r->pending&&tuning_channel==lp_channel(rx_order,2*slot+1));
   if(shadow?i!=72:i!=3){
    p.kind=LP_FOLLOW;p.utc_ns=UINT64_C(1000000000000)+at*1000;
    packet(&p,r->context,at+2800000,at+3000000);
    assert(!r->pending&&r->last_us==at&&r->highest==2*slot);
    physical=at+LP_HOLD_US;
   }
  }
  now_us=at+8000000;step();
  assert(tuning_phy==R2_LORA_DTS&&r->observed_deadline_us==lease);
  assert(r->physical_deadline_us==physical);
  if(shadow&&i==5){
   /* Withhold the scheduled renewal from the real worker. Simulate
    * the observer just before its timeout while the live fit is valid. */
   uint32_t deadline=(at+LP_BEAT_US-LP_SYNC_OFFSET_US+LP_CONTROL_LAUNCH_PAD_US+1000000)/1000;
   power=(struct lp_power){.start=now_us/1000,.last=now_us/1000,.expected=LP_META,
        .good=5,.deadline=deadline,.wake=deadline-3750};
   now_us=(uint64_t)deadline*1000-1000;step();
   assert(r->trained&&power.expected==LP_META&&!power.losses);
   now_us+=1000;step();
   assert(r->trained&&role.watch.admitted&&!power.expected&&!power.good&&power.losses==1);
  }
  if(shadow&&i<5){
   report(now_us);
   assert(r2_lora_shadow_ready(&published)==(i>=3));
   assert(published.rssi_valid&&published.rssi_half_dbm==-175&&published.rx_age_ms==(now_us-at)/1000);
   last_sync_witness.signal_valid=false;report(now_us);assert(!published.rssi_valid);
   last_sync_witness.signal_valid=true;
   assert(published.lr_pair&&published.lr_fine==(i>=3)&&!published.choice&&!rf_observer.valid);
  }
  if(shadow&&now_us>=lease){
   assert(r->have_pair&&!r->bounded&&!r->tz_deadline_us&&!r->meta_deadline_us);
   assert(!lp_rx_tracking(r,now_us,r->last_epoch+1));
   /* Data gaps can restart the filter. META loss alone must not. */
   if(i<34||(i>=41&&i<73)||i>=80)assert(r->trained);
   report(now_us);
   assert(!published.tz_observed&&!published.time_valid&&published.utc_us);
   assert(published.display_until_us==physical&&published.link_samples==r->accepted);
  }
  if(!shadow&&i==8)assert(!r->have_pair&&!r->trained);
 }
 if(shadow){
  report(now_us);
  assert(r->accepted==117&&r->serial==1);
  assert(r->trained&&!published.time_valid&&published.utc_us&&!published.observer_available);
  assert(published.display_until_us==physical&&!published.choice&&!rf_observer.valid);
  witness_enabled=true;r2_lora_shadow_publish();
  assert(r2_lora_shadow_ready(&published));
  assert(witness_published==1&&witness.lora&&witness.lora_delay_ns==LR_SHADOW_DELAY_NS);
  assert(witness.normal_until<=physical*16);
  now_us=physical;step();r2_lora_shadow_publish();
  assert(!r2_lora_shadow_ready(&published));
  assert(!published.rssi_valid&&witness_withdrawn&&!r->have_pair&&!published.utc_us);
  assert(!lp_rx_tracking(r,now_us,r->last_epoch));
  now_us+=LP_BEAT_US;step();assert(tuning_phy==R2_LORA_DTS&&!r->hint);
  puts("PASS LR62 single META, 117/120 pairs, coarse and shadow withdrawn on data expiry");
  return 0;
 }
 assert(r->accepted==14);
 now_us=lease;step();assert(r->have_pair&&r->observed_deadline_us==lease);
 now_us=physical;step();assert(!r->have_pair&&!r->trained);
 now_us+=LP_BEAT_US;step();assert(tuning_phy==R2_LORA_DTS);
 puts("PASS LR62 grid, cancellations, missed SYNC/FOLLOW/META, recovery and expiry");
}
