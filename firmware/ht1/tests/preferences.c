/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ui_menu.h"
#include "ht1_sync_led.h"
#define HT1_TIMER_FIXTURE
static uint32_t words[1024],mask=UINT32_MAX;
static unsigned torn=UINT32_MAX;
static bool program(unsigned slot,uint32_t value){
 assert(slot<1024&&words[slot]==UINT32_MAX);
 words[slot]=slot==torn?value|~mask:value;
 return true;
}
#include "../../t096/src/ht1_preferences.c"

static void choose(struct r2_ui_menu *m,unsigned i){
 struct r2_ui_button_state b={0};
 uint64_t t=m->activity_ms+1;
 for(unsigned j=0;m->item!=i;j++){
  assert(j<26);
  assert(r2_ui_menu_step(m,&b,true,false,255,t)==R2_MENU_NONE);
  assert(r2_ui_menu_step(m,&b,false,false,255,t+100)==R2_MENU_NEXT);
  t+=200;
 }
 assert(r2_ui_menu_step(m,&b,true,false,255,t)==R2_MENU_NONE);
 assert(r2_ui_menu_step(m,&b,false,false,255,t+1500)==R2_MENU_BACK);
}

int main(void){
 for(unsigned saved=0;saved<=2;saved++){
  assert(ht1_start_rc(saved,true,true));
  assert(!ht1_start_rc(saved,false,true));
  assert(ht1_start_rc(saved,true,false)==(saved!=1));
  assert(ht1_start_rc(saved,false,false)==(saved==2));
 }
 uint8_t got[HT1_PREFS],wanted[HT1_PREFS];
 memset(words,255,sizeof words);
 ht1_preferences_load(got);
 assert(got[0]==3&&got[1]==4&&!got[2]&&got[HT1_ZONE_ID]==2&&got[HT1_HOUR]==12);
 ht1_publish_settings(got);assert(!ht1_runtime());
 words[0]=record(0x5481);
 ht1_preferences_load(wanted);
 assert(!memcmp(got,wanted,sizeof got)&&next_slot==1);
 words[1]=record(0x80a2);
 words[2]=record(0x1808);
 ht1_preferences_load(wanted);
 assert(!memcmp(got,wanted,sizeof got)&&next_slot==3);
 wanted[HT1_BLE_OFF]=1;
 assert(ht1_preferences_save(wanted));
 words[5]=record(0x80a2);
 words[6]=record(0x5481);
 ht1_preferences_load(got);
 assert(!memcmp(got,wanted,sizeof got)&&next_slot==7);
 for(unsigned role=0;role<3;role++)for(unsigned a=1;a<=6;a++)for(unsigned b=1;b<=6;b++){
  wanted[0]=a;wanted[1]=b;wanted[2]=role;
  wanted[HT1_BLE_OFF]=a%2;wanted[HT1_HOP]=b%4;wanted[HT1_RADIO]=a%3;
  wanted[HT1_SYNC]=b%2;wanted[HT1_GPS_OFF]=role%2;
  assert(ht1_preferences_save(wanted));
  ht1_preferences_load(got);assert(!memcmp(got,wanted,sizeof got));
 }
 struct r2_ui_menu m={.open=true,.settings=HT1_SETTINGS};
 memcpy(m.choice,wanted,sizeof wanted);
 choose(&m,HT1_SET_GPS);choose(&m,HT1_SET_LED);
 assert(m.choice[HT1_GPS_OFF]!=wanted[HT1_GPS_OFF]&&m.choice[HT1_SYNC]);
 struct r2_ui_menu test={.settings=HT1_SETTINGS};
 test.choice[HT1_GPS_OFF]=test.choice[HT1_SYNC]=1;
 ht1_publish_settings(test.choice);
 ht1_set_gm(true,false);
 assert(ht1_runtime()==(HT1_FORCE_GNSS|HT1_RUNTIME_SYNC));
 test.item=HT1_SET_GPS;ht1_select(&test);
 assert(test.choice[HT1_GPS_OFF]&&!test.save);
 ht1_set_gm(true,true);
 assert(ht1_runtime()==(HT1_FORCE_GNSS|HT1_FORCE_PPS));
 test.item=HT1_SET_LED;ht1_select(&test);
 assert(test.choice[HT1_SYNC]&&!test.save);
 ht1_set_gm(true,false);assert(ht1_runtime()==(HT1_FORCE_GNSS|HT1_RUNTIME_SYNC));
 ht1_set_gm(false,true);assert(ht1_runtime()==(HT1_RUNTIME_SYNC|HT1_RUNTIME_GPS_OFF));
 ht1_publish_settings(m.choice);
 choose(&m,HT1_SET_TZ);
 for(unsigned id=1;id<=119;id++){
  unsigned index=ht1_zone_index(id);
  choose(&m,1);choose(&m,index/10);choose(&m,index%10);
  assert(m.settings==HT1_TZ&&m.choice[HT1_ZONE_ID]==id&&!m.choice[HT1_FIXED]&&m.choice[HT1_MANUAL]);
  assert(ht1_preferences_save(m.choice));ht1_preferences_load(got);assert(!memcmp(got,m.choice,sizeof got));
 }
 for(unsigned i=0;i<=24;i++){
  choose(&m,2);choose(&m,i);ht1_publish_settings(m.choice);
  assert(ht1_preferences_save(m.choice));ht1_preferences_load(got);assert(!memcmp(got,m.choice,sizeof got));
  assert(m.choice[HT1_FIXED]&&m.choice[HT1_HOUR]==i&&ht1_runtime()>>16==i);
 }
 choose(&m,0);ht1_publish_settings(m.choice);assert(!(ht1_runtime()>>8));
 choose(&m,0);assert(m.choice[HT1_MANUAL]&&m.choice[HT1_FIXED]&&m.choice[HT1_HOUR]==24);
 choose(&m,2);choose(&m,25);assert(m.choice[HT1_HOUR]==24);
 choose(&m,1);choose(&m,11);choose(&m,9);choose(&m,12);assert(m.settings==HT1_TZ);
 assert(ht1_preferences_save(wanted));
 for(unsigned half=0;half<2;half++)for(unsigned bit=0;bit<32;bit++){
  torn=next_slot+half;mask=~(1u<<bit);
  bool complete=ht1_preferences_save(m.choice);
  ht1_preferences_load(got);
  assert(!memcmp(got,complete?m.choice:wanted,sizeof got));
  mask=UINT32_MAX;assert(ht1_preferences_save(wanted));
  unsigned first=next_slot;
  assert(ht1_preferences_save(m.choice));
  words[first+half]^=1u<<bit;
  ht1_preferences_load(got);assert(!memcmp(got,wanted,sizeof got));
 }
 got[0]=7;assert(!ht1_preferences_save(got));
 while(next_slot<=1022)assert(ht1_preferences_save(wanted));
 assert(!ht1_preferences_save(wanted));ht1_preferences_load(got);
 assert(!memcmp(got,wanted,sizeof got)&&!ht1_preferences_save(got));
 struct r2_rf_clock_sample s={.available=true,.fresh=true,.utc=true,.time_ns=990000000,.fresh_until_us=12000};
 assert(ht1_led_delay(&s,1000)==10000);
 assert(!ht1_led_delay(&s,2000));
 s.fresh=false;assert(!ht1_led_delay(&s,1));
 s.fresh=true;s.time_ns=500000000;assert(!ht1_led_delay(&s,1));
 puts("PASS obsolete settings ignored, timers, roles, radios, 119 zones, 25 offsets, toggles, torn words, corruption, capacity and SYNC bounds");
}
