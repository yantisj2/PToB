/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#define LP_PROFILE_IMPLEMENTATION
#include <assert.h>
#include "../src/ui_render.c"
uint32_t lp_radio_setting;
#ifdef R2_HT1
#include "ht1_timing_diag.h"
unsigned ht1_runtime(void){return 0;}
void ht1_timing_diag_snapshot(struct ht1_timing_diag *out){*out=(struct ht1_timing_diag){0};}
#endif
static uint8_t fb[R2_UI_FRAME_BYTES];
static void expect_label(int x,int y,const char *word,uint8_t color){
 uint8_t expected[R2_UI_FRAME_BYTES]={0};
 assert(label(expected,x,y,word,1,C_WHITE));
 unsigned n=0;
 for(unsigned i=0;i<sizeof expected;i++)if(expected[i]==C_WHITE){assert(fb[i]==color);++n;}
 assert(n);
}
static void capture(const char *dir,const char *state,const struct r2_ui_model *m,const struct r2_ui_status *s){
 r2_ui_render(fb,m,s,1000);
 char path[1024];
 snprintf(path,sizeof path,"%s/%u-%s.ppm",dir,m->lora.radio_schedule,state);
 FILE *f=fopen(path,"wb");assert(f);
 fprintf(f,"P6\n%u %u\n255\n",CANVAS_W,CANVAS_H);
 uint8_t rgb[R2_UI_BYTES];assert(r2_ui_expand_rgb565(rgb,sizeof rgb,fb,sizeof fb));
 for(unsigned i=0;i<sizeof rgb;i+=2){
  unsigned p=rgb[i]*256+rgb[i+1];
  fputc((p>>11)*255/31,f);fputc(((p>>5)&63)*255/63,f);fputc((p&31)*255/31,f);
 }
 assert(!fclose(f));
}
int main(int argc,char **argv){
 assert(argc==3);
 for(unsigned profile=8;profile<=11;profile++){
  lp_radio_setting=lp_profile_word(profile,12000000);
  struct r2_ui_model m={.sampled_ms=1000,.platform_ready=true,.unit="TC-02",.upstream_name="TC-03",
   .profile_supported=true,.profile_rc=true,.ble_rx_supported=true,
   .lora={.requested=true,.active=true,.state=RC8_ACQUIRING,.sampled_us=1000000,.radio_schedule=profile,
    .age_ms=UINT32_MAX,.rx_age_ms=UINT32_MAX,.scanning=true}};
  struct r2_ui_status s={0};
#ifdef R2_HT1
  ht1_portrait=!strcmp(argv[2],"portrait");
#endif
  assert(lora_sync_phase(&m,1000)==UI_LORA_SYNC_SCAN);
  capture(argv[1],"scan",&m,&s);
  assert(!strcmp(lora_role(&m,true),"RC"));
  m.lora.scanning=false;
  const char *role=profile==8?"RC LR":profile==9?"RC MR":profile==10?"RC SR":"RC HF";
  assert(!strcmp(lora_role(&m,true),role));
  assert(lora_sync_phase(&m,1000)==UI_LORA_SYNC_META);
  capture(argv[1],"meta",&m,&s);
  m.lora.kind=RC8_OWN_GM;m.lora.context_known=true;m.lora.link_samples=1;m.lora.rx_age_ms=500;
  capture(argv[1],"sync",&m,&s);
  if(profile==8){
   struct r2_ui_model a=m;
   a.lora.state=RC8_EXPIRED;a.lora.metadata_cached=a.lora.display_acquiring=true;
   a.lora.utc_us=43200000000ULL;a.lora.link_samples=0;
   a.lora.display_until_us=a.lora.tz_until_us=3000000;
   int64_t time;bool coarse;
   assert(r2_ui_display_time(&a,1100,&time,&coarse)&&coarse&&time==43200100000LL);
   assert(!r2_ui_analog(&a,1100)&&!r2_ui_face_locked(&a,1100)&&!r2_ui_saver_allowed(&a,1100));
   assert(!r2_ui_display_time(&a,3000,&time,&coarse));
   capture(argv[1],"coarse",&a,&s);
   a.lora.lr_pair=a.lora.lr_fine=true;a.lora.link_samples=4;
   assert(r2_ui_display_time(&a,1100,&time,&coarse)&&!coarse);
   assert(r2_ui_analog(&a,1100)&&r2_ui_face_locked(&a,1100));
   assert(!lora_rms_current(&a,1100));
   a.lora.prediction_n=3;a.lora.prediction_rms_ns=3840;
   assert(lora_rms_current(&a,1100)&&lora_metric_ns(&a.lora)==3840);
   a.lora.rssi_valid=true;a.lora.rssi_half_dbm=-175;a.lora.rx_age_ms=29000;
   capture(argv[1],"fine",&a,&s);
#ifdef R2_HT1
   expect_label(ht1_portrait?26:23,ht1_portrait?122:56,"PRED RMS",C_DIM);
   expect_label(ht1_portrait?16:8,ht1_portrait?133:68,"3.840 us",C_CYAN);
#else
   expect_label(26,122,"PRED RMS",C_DIM);
#endif
#ifdef R2_HT1
   int x=(ht1_portrait?3:83)+HT1_WATCH_BARS_X, y=(ht1_portrait?114:HT1_WATCH_BARS_BOTTOM)-1, stride=4;
#else
   int x=49,y=153,stride=6;
#endif
   for(int i=0;i<4;i++)assert(fb[y*CANVAS_W+x+i*stride]==(i<3?C_BLUE:C_BEZEL));
   a.lora.rx_age_ms=R2_LORA_SIGNAL_HOLD_MS;
   r2_ui_render(fb,&a,&s,1000);
   assert(fb[y*CANVAS_W+x]!=C_BLUE);
   a.lora.rx_age_ms=500;
   struct r2_ui_status witness={.page=R2_UI_SHADOW_PAGE,.shadow={.state=R2_SHADOW_WAIT_MAP}};
   capture(argv[1],"shadow-wait",&a,&witness);
   witness.shadow=(struct r2_shadow_session_view){.state=R2_SHADOW_RUNNING,.active=true,
    .valid=true,.samples=12,.rms_ns=3840,.max_ns=6000,.elapsed_ms=12000};
   a.clock.fix_active=true;
   capture(argv[1],"shadow-live",&a,&witness);
#ifndef R2_HT1
   expect_label(4,20,"MEASURING",C_GREEN);
#endif
   a.lora.context_known=false;a.lora.tz_until_us=1000000;
   assert(r2_ui_analog(&a,1100)&&!r2_ui_analog(&a,3000));
   a.lora.fault=true;assert(!r2_ui_display_time(&a,1100,&time,&coarse));
   capture(argv[1],"fault",&a,&s);
  }
  m.lora.metadata_cached=m.lora.observer_available=m.lora.display_acquiring=true;
  m.lora.display_until_us=UINT64_MAX;m.lora.state=RC8_EXPIRED;m.lora.utc_us=43200000000ULL;
  m.lora.link_rms_ns=119;m.lora.prediction_n=8;m.lora.prediction_rms_ns=1284;m.lora.link_samples=9;
  assert(lora_metric_ns(&m.lora)==119);
  assert(r2_ui_analog(&m,1000));
  capture(argv[1],"clock",&m,&s);
  if(CANVAS_W==80)expect_label(10,147,role,C_DIM);
  m.lora.rx_tuning=profile==8?64:R2_RX_FIXED;
  s.page=R2_UI_LORA_PAGE;capture(argv[1],"rx",&m,&s);
#ifdef R2_HT1
  int x=8,y=ht1_portrait?79:38;
  expect_label(8,ht1_portrait?93:52,profile==8?"SF8 4/5":profile==9?"SF10 4/8":profile==10?"SF8 4/8":"SF5 4/7",C_WHITE);
#else
  int x=4,y=100;
  expect_label(4,74,"EST RMS",C_DIM);
#endif
  expect_label(x,y,profile==8?"CH63 927.6":"922.4 MHz",C_CYAN);
  if(profile==8){
   m.lora.rx_tuning=R2_RX_META;capture(argv[1],"discovery",&m,&s);
   expect_label(x,y,"META 922.4",C_CYAN);
   char channel[16];const char *mod,*bw;
   lora_radio_rows(&m.lora,true,channel,&mod,&bw);
   assert(!strcmp(mod,"SF11 4/8")&&!strcmp(bw,"500 kHz"));
   m.lora.rx_tuning=1;lora_radio_rows(&m.lora,true,channel,&mod,&bw);
   assert(!strcmp(channel,"CH00 902.4")&&!strcmp(bw,"62.5 kHz"));
   lora_radio_rows(&m.lora,false,channel,&mod,&bw);assert(!strcmp(channel,"RADIO --"));
  }
  m.profile_rc=false;m.lora.transmitter=true;m.lora.tx_pairs=12;m.lora.tx_restart_ms=0;
  m.lora.tx_airtime_ms=7300;m.lora.state=RC8_AVAILABLE;m.lora.time_valid=true;m.lora.age_ms=1000;
  capture(argv[1],"tx",&m,&s);
  s.menu=(struct r2_ui_menu){.open=true,.lora=true,.item=R2_MENU_POWER};
  uint8_t enabled=r2_ui_menu_controls(&m,&s.menu);
  s.menu.item=r2_ui_menu_next(s.menu.item,enabled,R2_MENU_ITEMS);
  assert(s.menu.item==R2_LORA_RANGE);
  capture(argv[1],"menu",&m,&s);
  struct r2_ui_button_state b={0};
  assert(r2_ui_menu_step(&s.menu,&b,true,false,enabled,0)==R2_MENU_NONE);
  assert(r2_ui_menu_step(&s.menu,&b,true,false,enabled,R2_UI_MENU_HOLD_MS)==R2_MENU_RANGE_OPEN);
  assert(s.menu.range);enabled=r2_ui_menu_controls(&m,&s.menu);
  assert(r2_ui_menu_step(&s.menu,&b,false,false,enabled,R2_UI_MENU_HOLD_MS+1)==R2_MENU_NONE);
  s.menu.item=profile-8;
  capture(argv[1],"profiles",&m,&s);
  const char *action=profile==8?"LR 30S ON":profile==9?"MR 15S ON":profile==10?"SR  5S ON":"HF 1Hz ON";
#ifdef R2_HT1
  expect_label(5,ht1_portrait?34+13*(profile-8):18+12*(profile-8),action,C_BG);
#else
  expect_label(8,39+17*(profile-8),action,C_BG);
#endif
  for(unsigned j=0;j<4;j++){
   s.menu.range=true;s.menu.item=j==3?R2_MENU_EXIT:j;
   b=(struct r2_ui_button_state){0};
   assert(r2_ui_menu_step(&s.menu,&b,true,false,enabled,0)==R2_MENU_NONE);
   assert(r2_ui_menu_step(&s.menu,&b,true,false,enabled,R2_UI_MENU_HOLD_MS)==(j==3?R2_MENU_BACK:R2_MENU_SET_LR+j));
   assert(!s.menu.range&&s.menu.lora&&s.menu.item==R2_LORA_RANGE);
  }
  m.lora.active=false;assert((r2_ui_menu_controls(&m,&s.menu)&(1u<<R2_LORA_RANGE)));
  m.lora.requested=false;assert(!(r2_ui_menu_controls(&m,&s.menu)&(1u<<R2_LORA_RANGE)));
  m.lora.requested=true;m.lora.active=true;m.profile_rc=true;assert(!(r2_ui_menu_controls(&m,&s.menu)&(1u<<R2_LORA_RANGE)));
 }
}
