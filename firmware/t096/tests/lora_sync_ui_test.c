/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT.
 * Production-rendered sync states and independent input diagnostics only. */
#define LP_PROFILE_IMPLEMENTATION
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../src/ui_render.c"
#ifdef R2_LORA_DUAL_PROFILE
uint32_t lp_radio_setting;
#endif
static uint8_t fb[R2_UI_FRAME_BYTES];
static void text_at(int x,int y,const char *word,uint8_t color){
 uint8_t expected[R2_UI_FRAME_BYTES]={0};label(expected,x,y,word,1,color);unsigned n=0;
 for(unsigned i=0;i<sizeof expected;i++)if(expected[i]==color){assert(fb[i]==color);++n;}assert(n);
}
static void save(const char *dir,const char *name){
 char path[1024];snprintf(path,sizeof path,"%s/%s.ppm",dir,name);FILE *f=fopen(path,"wb");assert(f);fprintf(f,"P6\n80 160\n255\n");
 uint8_t rgb[R2_UI_BYTES];assert(r2_ui_expand_rgb565(rgb,sizeof rgb,fb,sizeof fb));
 for(unsigned i=0;i<sizeof rgb;i+=2){unsigned p=((unsigned)rgb[i]<<8)|rgb[i+1];fputc((p>>11)*255/31,f);fputc(((p>>5)&63)*255/63,f);fputc((p&31)*255/31,f);}fclose(f);
}
int main(int argc,char **argv){assert(argc==2);
 struct r2_ui_model m={.sampled_ms=1000,.platform_ready=true,.unit="TC-02",.upstream_name="TC-03",
  .profile_supported=true,.profile_rc=true,.ble_rx_supported=true,
  .lora={.requested=true,.active=true,.state=RC8_ACQUIRING,.sampled_us=1000000,
   .age_ms=UINT32_MAX,.rx_age_ms=UINT32_MAX,.activity_age_ms=UINT32_MAX,.link_rms_ns=UINT32_MAX}};
 struct r2_ui_status s={0};int64_t utc;bool coarse;
 r2_ui_render(fb,&m,&s,1000);text_at(13,62,"LORA SYNC",C_AMBER);text_at(13,82,"WAIT META",C_AMBER);text_at(26,122,"SYNCING",C_DIM);save(argv[1],"wait-meta");
 assert(!r2_ui_display_time(&m,1000,&utc,&coarse)&&!r2_ui_analog(&m,1000));
 m.lora.context_known=true;r2_ui_render(fb,&m,&s,1000);text_at(13,82,"WAIT PAIR",C_AMBER);save(argv[1],"wait-pair");
#ifdef R2_LORA_DUAL_PROFILE
 assert(!strcmp(R2_LORA_PERIOD_TEXT,"30s")&&R2_LORA_GAP_MS==72410);
 lp_radio_setting=1;
 assert(!strcmp(R2_LORA_PERIOD_TEXT,"15s")&&R2_LORA_GAP_MS==42410);
 r2_ui_render(fb,&m,&s,1000);text_at(13,101,"15s PAIRS",C_DIM);
 struct r2_ui_model probe=m;
 probe.lora.link_samples=4;probe.lora.fit_span_ms=45000;
 char progress[24];lora_sync_progress(progress,&probe.lora);
 assert(!strcmp(progress,"45/90s"));
 probe.lora.rx_age_ms=42409;
 assert(lora_sync_phase(&probe,1000)==UI_LORA_SYNC_TRAIN);
 assert(lora_sync_phase(&probe,1001)==UI_LORA_SYNC_GAP);
 probe.lora.rx_age_ms=17900;
 assert(lora_sync_phase(&probe,1000)==UI_LORA_SYNC_TRAIN);
 lp_radio_setting=lp_profile_word(10,12000000);
 assert(!strcmp(R2_LORA_PERIOD_TEXT,"5s")&&R2_LORA_GAP_MS==13510);
 for(unsigned i=0;i<3;i++){
  lp_radio_setting=i==2?lp_profile_word(10,12000000):i;
  probe.lora.rx_age_ms=R2_LORA_GAP_MS-1;
  probe.lora.display_acquiring=true;probe.lora.observer_available=true;probe.lora.metadata_cached=true;
  probe.lora.utc_us=43200000000ULL;probe.lora.state=RC8_EXPIRED;probe.lora.display_until_us=UINT64_MAX;
  probe.lora.prediction_rms_ns=9999;probe.lora.prediction_n=0;
  assert(!r2_ui_analog(&probe,1000));
  probe.lora.prediction_n=1;
  assert(r2_ui_analog(&probe,1000)&&r2_ui_display_time(&probe,1000,&utc,&coarse)&&coarse);
  r2_ui_render(fb,&probe,&s,1000);save(argv[1],i==2?"sr-early":i?"mr-early":"lr-early");
  probe.lora.prediction_rms_ns=10000;
  assert(!r2_ui_analog(&probe,1000));
 }
 lp_radio_setting=0;
#endif
 m.lora.link_samples=4;m.lora.fit_span_ms=90000;m.lora.rx_age_ms=m.lora.age_ms=14000;m.lora.time_valid=true;
 r2_ui_render(fb,&m,&s,1000);text_at(19,62,"LORA RX",C_AMBER);text_at(16,82,"TRAINING",C_AMBER);text_at(19,133,"90/180s",C_AMBER);save(argv[1],"training-watch");
 assert(!r2_ui_display_time(&m,1000,&utc,&coarse)&&!r2_ui_analog(&m,1000));
 s.page=2;r2_ui_render(fb,&m,&s,1000);text_at(4,20,"LORA SYNC",C_AMBER);text_at(4,33,"BUILDING FIT",C_DIM);text_at(4,61,"4 PAIRS",C_DIM);save(argv[1],"training-detail");
 s.page=0;m.lora.rx_age_ms=90000;r2_ui_render(fb,&m,&s,1000);text_at(16,82,"PAIR GAP",C_AMBER);text_at(19,133,"90/180s",C_AMBER);save(argv[1],"pair-gap");
 /* Cached acquisition UTC stays explicitly syncing; no precision or fake hands. */
 m.lora.display_acquiring=true;m.lora.state=RC8_EXPIRED;m.lora.time_valid=false;m.lora.utc_us=UINT64_C(43200000000);m.lora.until_us=UINT64_MAX;m.lora.display_until_us=UINT64_MAX;m.lora.rx_age_ms=14000;
 r2_ui_render(fb,&m,&s,1000);text_at(26,122,"SYNCING",C_DIM);text_at(19,133,"90/180s",C_AMBER);save(argv[1],"cached-acquisition");
 s.screensaver=true;r2_ui_render(fb,&m,&s,1000);text_at(16,(int)r2_ui_saver_top(0)+43,"TRAINING",C_AMBER);save(argv[1],"acquisition-saver");
 /* RF page keeps independent BLE and LoRa UTC even with BLE selected. */
 s.screensaver=false;s.page=1;m.ble_rx_requested=m.ble_active=m.ble_time_selected=true;m.role=R2_UI_FOLLOWER;m.scope_active=m.authenticated_gm=true;
 m.clock.valid=true;m.clock.utc_us=UINT64_C(43200000000);m.ble_valid_until_us=2000000;
 m.lora.display_acquiring=false;m.lora.state=RC8_AVAILABLE;m.lora.choice=RC8_SELECT_NONE;m.lora.time_valid=m.lora.quality_known=true;m.lora.utc_us=UINT64_C(43207000000);m.lora.until_us=2000000;m.lora.fit_age_ms=0;
 r2_ui_render(fb,&m,&s,1000);text_at(16,85,"12:00:00",C_WHITE);text_at(16,110,"12:00:07",C_WHITE);save(argv[1],"independent-rf");
 m.lora.choice=RC8_SELECT_LORA;r2_ui_render(fb,&m,&s,1000);text_at(16,85,"12:00:00",C_WHITE);text_at(16,110,"12:00:07",C_WHITE);
 m.lora.transmitter=true;m.lora.state=RC8_AVAILABLE;m.lora.age_ms=1000;r2_ui_render(fb,&m,&s,1000);text_at(13,110,"TIMING TX",C_DIM);save(argv[1],"transmitter-rf");m.lora.transmitter=false;
 /* Each wire3 class lights its own cell, including during the old blink-off half. */
 m.lora.activity_age_ms=0;m.lora.activity_kind=0;r2_ui_render(fb,&m,&s,1000);uint8_t dark[R2_UI_FRAME_BYTES];memcpy(dark,fb,sizeof dark);
 for(unsigned kind=1;kind<=R2_LORA_ACTIVITY_UNKNOWN;kind++){
  m.lora.activity_kind=kind;r2_ui_render(fb,&m,&s,1125);
  for(unsigned cell=0;cell<R2_LORA_ACTIVITY_UNKNOWN;cell++)
   assert((fb[(ui_rf_lamp_y(UI_RF_LORA,false)+3)*80+ui_rf_lamp_x(cell)+3]==C_BLUE)==(cell==kind-1));
 }
 m.lora.activity_kind=3;r2_ui_render(fb,&m,&s,1000);save(argv[1],"timing-rx");
 m.lora.activity_kind=R2_LORA_ACTIVITY_UNKNOWN;r2_ui_render(fb,&m,&s,1000);assert(memcmp(dark,fb,sizeof dark));save(argv[1],"unknown-rx");
 m.lora.activity_kind=R2_LORA_ACTIVITY_UNKNOWN+1;r2_ui_render(fb,&m,&s,1000);assert(!memcmp(dark,fb,sizeof dark));
 m.lamps[1]=UI_RF_RX|R2_RF_NEW_PACKET;m.lamps[5]=UI_RF_TX;
 m.lora.activity_kind=3;
 r2_ui_render(fb,&m,&s,1000);
 unsigned center=(ui_rf_lamp_y(UI_RF_BLE,false)+4)*80+ui_rf_lamp_x(1)+4;
 assert(fb[center]==C_WHITE);
 r2_ui_render(fb,&m,&s,1030);assert(fb[center]==C_BLUE);
 s.help=true;r2_ui_render(fb,&m,&s,1000);save(argv[1],"rf-help");
 /* TX page uses owner counters and explicit waits, never RX clock/META. */
 s=(struct r2_ui_status){.page=R2_UI_LORA_PAGE};
 m=(struct r2_ui_model){.sampled_ms=1000,.platform_ready=true,.unit="TC-01",
  .lora={.transmitter=true,.requested=true,.active=true,.time_valid=true,.state=RC8_AVAILABLE,
   .kind=RC8_SELECTED_BLE,.sampled_us=1000000,.until_us=2000000,.age_ms=1200,
   .tx_stats_valid=true,.tx_pairs=12,.tx_airtime_ms=7310}};
 r2_ui_render(fb,&m,&s,1000);text_at(4,44,"TRAIN ACTIVE",C_GREEN);text_at(4,60,"SOURCE BLE",C_CYAN);
 text_at(4,78,"PAIRS 12",C_WHITE);text_at(4,90,"LAST 1.2s",C_DIM);text_at(4,122,"AIR/1H 7.3s",C_DIM);save(argv[1],"tx-page-active");
 uint8_t tx_before[R2_UI_FRAME_BYTES];memcpy(tx_before,fb,sizeof fb);
 /* Poison only RX fields: no receiver clock/fit/metadata may leak into TX. */
 m.lora.utc_us=123456789;m.lora.parent_tag=0x1234;m.lora.root_tag=0xabcd;
 m.lora.context_known=true;m.lora.parent_quality=true;m.lora.parent_class=7;m.lora.parent_accuracy=9;
 m.lora.link_samples=15;m.lora.link_rms_ns=678;m.lora.choice=RC8_SELECT_LORA;
 r2_ui_render(fb,&m,&s,1000);assert(!memcmp(tx_before,fb,sizeof fb));
 m.lora.state=RC8_ACQUIRING;m.lora.age_ms=UINT32_MAX;m.lora.tx_pairs=0;
 r2_ui_render(fb,&m,&s,1000);text_at(4,44,"WAIT PAIR",C_AMBER);text_at(4,90,"NO PAIR YET",C_DIM);save(argv[1],"tx-page-first-pair");
 m.lora.active=false;m.lora.tx_restart_ms=29220;
 r2_ui_render(fb,&m,&s,1000);text_at(4,44,"RESTART WAIT",C_AMBER);text_at(4,108,"RETRY 30s",C_AMBER);save(argv[1],"tx-page-restart");
 m.lora.time_valid=false;r2_ui_render(fb,&m,&s,1000);text_at(4,44,"WAIT SOURCE",C_AMBER);save(argv[1],"tx-page-source-wait");
 m.lora.time_valid=true;m.lora.tx_restart_ms=0;m.lora.tx_wait_reason=R2_LORA_TX_CAP;
 r2_ui_render(fb,&m,&s,1000);text_at(4,44,"AIRTIME LIMIT",C_AMBER);save(argv[1],"tx-page-airtime");
 m.lora.fault=true;r2_ui_render(fb,&m,&s,1000);text_at(4,44,"RADIO FAULT",C_RED);save(argv[1],"tx-page-fault");
 m.lora.fault=false;m.lora.requested=false;r2_ui_render(fb,&m,&s,1000);text_at(4,44,"DISABLED",C_AMBER);save(argv[1],"tx-page-off");
 m.lora.requested=true;r2_ui_render(fb,&m,&s,4000);text_at(4,44,"STATUS STALE",C_AMBER);text_at(4,78,"PAIRS --",C_WHITE);save(argv[1],"tx-page-stale");
 m.lora.active=true;m.lora.state=RC8_AVAILABLE;m.lora.tx_wait_reason=R2_LORA_TX_READY;m.lora.age_ms=9999999;m.lora.tx_pairs=UINT32_MAX;m.lora.tx_airtime_ms=90000;
 r2_ui_render(fb,&m,&s,1000);text_at(4,78,"PAIRS 99999+",C_WHITE);save(argv[1],"tx-page-limits");
 s.page=R2_UI_LORA_PAGE;m.lora.transmitter=false;m.lora.metadata_cached=false;m.lora.requested=true;m.lora.age_ms=1200;m.lora.rx_age_ms=1200;
 r2_ui_render(fb,&m,&s,1000);save(argv[1],"rx-page-retained");
 puts("PASS actual pixels: current-context sync phases/span, independent BLE/LoRa times, TX state and decoded-only RX lamps");
}
