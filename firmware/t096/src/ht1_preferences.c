/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "ui_menu.h"
#ifndef HT1_TIMER_FIXTURE
#include <zephyr/drivers/flash.h>
#define TIMER_PAGE DT_NODELABEL(ht1_preferences)
_Static_assert(DT_REG_ADDR(TIMER_PAGE)==0xe4000 && DT_REG_SIZE(TIMER_PAGE)==4096,
               "HT1 dedicated preferences page");
#define words ((const volatile uint32_t *)DT_REG_ADDR(TIMER_PAGE))
extern bool nrf_flash_sync_is_required(void);
static bool program(unsigned slot,uint32_t value){
 const struct device *flash=DEVICE_DT_GET(DT_CHOSEN(zephyr_flash_controller));
 if(slot>=1024||words[slot]!=UINT32_MAX||!nrf_flash_sync_is_required())return false;
 return flash_write(flash,DT_REG_ADDR(TIMER_PAGE)+4*slot,&value,4)==0;
}
#endif

/* Single-copy publication to the display and time owners. Never modify
 * automatic learned metadata or any mesh timing export for a local override. */
static uint32_t runtime_settings;
void ht1_publish_settings(const uint8_t c[HT1_PREFS]){
 unsigned v=c[HT1_GPS_OFF]|(c[HT1_SYNC]<<1);
 if(c[HT1_MANUAL])v|=(c[HT1_FIXED]<<2)|(c[HT1_ZONE_ID]<<8)|(c[HT1_HOUR]<<16);
 __atomic_store_n(&runtime_settings,v,__ATOMIC_RELEASE);
}
/* Role changes never write preferences. Keep force bits below the zone ID. */
static uint8_t forced;
void ht1_set_gm(bool gm,bool serving){
 unsigned mask=gm?HT1_FORCE_GNSS|(serving?HT1_FORCE_PPS:0):0;
 __atomic_store_n(&forced,mask,__ATOMIC_RELEASE);
}
unsigned ht1_runtime(void){
 unsigned v=__atomic_load_n(&runtime_settings,__ATOMIC_ACQUIRE);
 unsigned mask=__atomic_load_n(&forced,__ATOMIC_ACQUIRE);
 if(mask&HT1_FORCE_GNSS)v&=~HT1_RUNTIME_GPS_OFF;
 if(mask&HT1_FORCE_PPS)v&=~HT1_RUNTIME_SYNC;
 return v|mask;
}

/* A snapshot consists of two complemented words tagged 1xxx and 01xx.
 * XOR 0x6000 places 0x54xx outside the valid hour range even after a
 * torn first word. Never reuse occupied flash. */
static unsigned next_slot;
static uint32_t record(uint32_t value){return value|(~value<<16);}
static bool valid(uint32_t v){
 return (v&7)<6&&((v>>3)&7)<6&&((v>>6)&3)<3&&((v>>11)&3)<3&&
        ((v>>17)&127)>0&&((v>>17)&127)<=HT1_ZONE_COUNT&&(v>>24)<=24;
}
void ht1_preferences_load(uint8_t c[HT1_PREFS]){
 uint32_t v=HT1_DEFAULT_SAVER|(HT1_DEFAULT_OFF<<3)|(2u<<17)|(12u<<24);
 next_slot=0;
 for(unsigned i=0;i<1024;i++){
  uint32_t w=words[i],lo=w&65535;
  if(w==UINT32_MAX)continue;
  next_slot=i+1;
  if(record(lo)!=w)continue;
  if(i&&(lo&0xc000)==0x4000){
   uint32_t first=words[i-1],bits=first&32767;
   uint32_t candidate=bits|((lo^0x6000)<<15);
   if(first==record(0x8000|bits)&&valid(candidate))v=candidate;
  }
 }
 c[0]=(v&7)+1;c[1]=((v>>3)&7)+1;c[HT1_ROLE]=(v>>6)&3;
 c[HT1_BLE_OFF]=(v>>8)&1;c[HT1_HOP]=(v>>9)&3;c[HT1_RADIO]=(v>>11)&3;
 c[HT1_GPS_OFF]=(v>>13)&1;c[HT1_SYNC]=(v>>14)&1;
 c[HT1_MANUAL]=(v>>15)&1;c[HT1_FIXED]=(v>>16)&1;
 c[HT1_ZONE_ID]=(v>>17)&127;c[HT1_HOUR]=v>>24;
}
bool ht1_preferences_save(const uint8_t c[HT1_PREFS]){
 if(next_slot>1022||!c[0]||!c[1]||c[0]>6||c[1]>6||c[HT1_ROLE]>2||
    c[HT1_BLE_OFF]>1||c[HT1_HOP]>3||c[HT1_RADIO]>2||c[HT1_GPS_OFF]>1||
    c[HT1_SYNC]>1||c[HT1_MANUAL]>1||c[HT1_FIXED]>1||
    !c[HT1_ZONE_ID]||c[HT1_ZONE_ID]>HT1_ZONE_COUNT||c[HT1_HOUR]>24)return false;
 uint32_t v=(c[0]-1u)|((c[1]-1u)<<3)|(c[HT1_ROLE]<<6)|(c[HT1_BLE_OFF]<<8)|
  (c[HT1_HOP]<<9)|(c[HT1_RADIO]<<11)|(c[HT1_GPS_OFF]<<13)|(c[HT1_SYNC]<<14)|
  (c[HT1_MANUAL]<<15)|(c[HT1_FIXED]<<16)|(c[HT1_ZONE_ID]<<17)|(c[HT1_HOUR]<<24);
 unsigned i=next_slot;next_slot+=2;
 uint32_t a=record(0x8000|(v&32767)),b=record(0x6000^(v>>15));
 return program(i,a)&&words[i]==a&&program(i+1,b)&&words[i+1]==b;
}
