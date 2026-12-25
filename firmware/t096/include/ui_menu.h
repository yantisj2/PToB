/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#ifndef R2_UI_MENU_H
#define R2_UI_MENU_H
#include <stdbool.h>
#include <stdint.h>
#ifdef R2_HT1
#define R2_UI_MENU_OPEN_MS UINT64_C(3000)
#define R2_UI_MENU_HOLD_MS UINT64_C(1500)
#define R2_UI_MENU_HOLD_LABEL "HOLD 1.5S"
enum { HT1_ROLE=2, HT1_BLE_OFF, HT1_HOP, HT1_RADIO, HT1_GPS_OFF,
       HT1_SYNC, HT1_MANUAL, HT1_FIXED, HT1_ZONE_ID, HT1_HOUR, HT1_PREFS };
enum { HT1_RX, HT1_RADIO_OFF, HT1_TX };
enum { HT1_ZONE_COUNT=119 };
/* Alphabetical city index into the pinned public calendar IDs. */
static const uint8_t ht1_zone_order[HT1_ZONE_COUNT]={
 4,77,5,78,103,6,73,7,8,79,
 54,9,10,104,80,105,106,81,11,74,
 12,14,55,3,2,13,82,15,16,17,
 18,19,20,83,21,22,101,23,24,25,
 117,26,27,107,28,98,29,37,38,39,
 30,84,108,85,42,40,86,75,87,109,
 43,31,44,45,46,47,48,49,88,50,
 51,41,56,52,102,53,57,89,118,58,
 90,32,59,110,99,60,61,62,76,111,
 91,119,92,63,112,64,100,93,65,113,
 66,33,67,68,1,94,69,95,34,96,
 114,35,115,70,36,71,72,116,97
};
static inline unsigned ht1_zone_index(unsigned id){
 for(unsigned i=0;i<HT1_ZONE_COUNT;i++)if(ht1_zone_order[i]==id)return i;
 return 0;
}
void ht1_preferences_load(uint8_t choice[HT1_PREFS]);
bool ht1_preferences_save(const uint8_t choice[HT1_PREFS]);
unsigned ht1_setting(unsigned field);
void ht1_publish_settings(const uint8_t c[HT1_PREFS]);
unsigned ht1_runtime(void);
void ht1_set_gm(bool gm,bool serving);
enum {HT1_FORCE_GNSS=8,HT1_FORCE_PPS=16};
enum {HT1_RUNTIME_GPS_OFF=1,HT1_RUNTIME_SYNC=2,HT1_RUNTIME_FIXED=4};
void ht1_save_setting(unsigned field,unsigned value);
/* Explicit front-button choice wins on switchable cards only.
 * rc_profile_service keeps forced-parent and leaf admission separate. */
static inline bool ht1_start_rc(unsigned saved,bool fallback){
 return saved==1?false:saved==2?true:fallback;
}
bool ht1_boot_mode(bool fallback);
enum {HT1_ROOT,HT1_SETTINGS,HT1_SAVER,HT1_OFF,HT1_TZ,HT1_GROUP,HT1_ZONE,HT1_OFFSET};
enum {HT1_SET_TZ,HT1_SET_GPS,HT1_SET_LED,HT1_SET_SAVER,HT1_SET_OFF,HT1_SET_BACK};
enum {HT1_NEVER=5,HT1_BACK,HT1_CHOICES};
#ifdef R2_HT1_SAVER_TRIAL
#define HT1_DEFAULT_SAVER 1
#define HT1_DEFAULT_OFF 2
#else
#define HT1_DEFAULT_SAVER 2
#define HT1_DEFAULT_OFF 3
#endif
#else
#define R2_UI_MENU_OPEN_MS R2_UI_MENU_HOLD_MS
#define R2_UI_MENU_HOLD_MS UINT64_C(2500)
#define R2_UI_MENU_HOLD_LABEL "HOLD 2.5S"
#endif
#define R2_UI_HELP_HOLD_MS UINT64_C(1500)
#define R2_UI_MENU_IDLE_MS UINT64_C(5000)
enum r2_ui_menu_item {R2_MENU_MODE,R2_MENU_POWER,R2_MENU_BLE,R2_MENU_LORA,
#ifdef R2_HT1
 R2_MENU_SETTINGS,
#endif
 R2_MENU_EXIT,R2_MENU_ITEMS};
/* LoRa submenu reuses the third row of the root menu. */
enum {R2_LORA_RANGE=R2_MENU_BLE};
enum r2_ui_ble_item {R2_BLE_RX,R2_BLE_AUTO,R2_BLE_HOP1,R2_BLE_HOP2,R2_BLE_HOP3,R2_BLE_BACK,R2_BLE_ITEMS};
enum {R2_MENU_HOP_RESULT=R2_MENU_ITEMS};
enum r2_ui_menu_action {R2_MENU_NONE,R2_MENU_OPEN,R2_MENU_NEXT,R2_MENU_CLOSE,R2_MENU_PROFILE,R2_MENU_OFF,R2_MENU_BLE_TOGGLE,R2_MENU_LORA_TOGGLE,R2_MENU_PAGE,R2_MENU_WAKE,R2_MENU_HELP,R2_MENU_LORA_OPEN,R2_MENU_RX_TOGGLE,R2_MENU_TX_TOGGLE,R2_MENU_BACK,R2_MENU_BLE_OPEN,R2_MENU_BLE_HOP,R2_MENU_RANGE_OPEN,R2_MENU_SET_LR,R2_MENU_SET_MR,R2_MENU_SET_SR,R2_MENU_SET_HF};
struct r2_ui_menu {
 uint64_t activity_ms;
 uint8_t item,hold_percent,seconds;
#ifdef R2_HT1
 bool open:1,lora:1,ble:1,range:1;
 uint8_t settings:3,save:2; /* save 1 pending, 2 failed */
 uint8_t group,choice[HT1_PREFS];
#else
 bool open,lora,ble,range;
#endif
};
#ifdef R2_HT1
static inline unsigned ht1_choice(const struct r2_ui_menu *m,unsigned page){
 unsigned saved=m->choice[page-HT1_SAVER];
 return saved?saved-1:page==HT1_SAVER?HT1_DEFAULT_SAVER:HT1_DEFAULT_OFF;
}
/* Settings lists are dense. Only the radio and root menus use a bit mask. */
static inline unsigned ht1_count(const struct r2_ui_menu *m){
 switch(m->settings){
 case HT1_SETTINGS:return HT1_SET_BACK+1;
 case HT1_TZ:return 4;
 case HT1_GROUP:return 13;
 case HT1_ZONE:return m->group==11?10:11;
 case HT1_OFFSET:return 26;
 default:return HT1_CHOICES;
 }
}
static inline void ht1_select(struct r2_ui_menu *m){
 unsigned i=m->item,page=m->settings;
 uint8_t *c=m->choice;
 switch(page){
 case HT1_SETTINGS:
  if(i==HT1_SET_BACK){m->settings=HT1_ROOT;m->item=R2_MENU_SETTINGS;}
  else if(i==HT1_SET_TZ){m->settings=HT1_TZ;m->item=0;}
  else if(i<=HT1_SET_LED){
   if(ht1_runtime()&(i==HT1_SET_GPS?HT1_FORCE_GNSS:HT1_FORCE_PPS))break;
   c[i==HT1_SET_GPS?HT1_GPS_OFF:HT1_SYNC]^=1;m->save=1;}
  else {m->settings=HT1_SAVER+i-HT1_SET_SAVER;m->item=ht1_choice(m,m->settings);}
  break;
 case HT1_TZ:
  if(!i){c[HT1_MANUAL]^=1;m->save=1;}
  if(i==1){m->settings=HT1_GROUP;m->item=ht1_zone_index(c[HT1_ZONE_ID])/10;}
  if(i==2){m->settings=HT1_OFFSET;m->item=c[HT1_HOUR];}
  if(i==3){m->settings=HT1_SETTINGS;m->item=HT1_SET_TZ;}
  break;
 case HT1_GROUP:
  if(i==12){m->settings=HT1_TZ;m->item=1;}
  else {m->group=i;m->settings=HT1_ZONE;m->item=0;}
  break;
 case HT1_ZONE:
 case HT1_OFFSET:
  if(i+1<ht1_count(m)){
   bool fixed=page==HT1_OFFSET;
   unsigned field=fixed?HT1_HOUR:HT1_ZONE_ID,value=fixed?i:ht1_zone_order[m->group*10+i];
   if(!c[HT1_MANUAL]||c[HT1_FIXED]!=fixed||c[field]!=value||m->save==2)m->save=1;
   c[HT1_MANUAL]=1;c[HT1_FIXED]=fixed;c[field]=value;
  }else if(page==HT1_ZONE){m->settings=HT1_GROUP;m->item=m->group;break;}
  m->settings=HT1_TZ;m->item=page==HT1_ZONE?1:2;
  break;
 default:
  if(i!=HT1_BACK&&(i!=ht1_choice(m,page)||m->save==2)){
   c[page-HT1_SAVER]=i+1;m->save=1;
  }
  m->item=HT1_SET_SAVER+page-HT1_SAVER;m->settings=HT1_SETTINGS;
 }
}
static inline bool ht1_elapsed(const struct r2_ui_menu *m,unsigned page,uint64_t idle){
 static const uint16_t seconds[]={30,120,300,900,1800,0};
 unsigned delay=seconds[ht1_choice(m,page)];
 return delay&&idle>=delay*1000u;
}
#endif
struct r2_ui_button_state {uint64_t pressed_ms;bool down,held,wake,help;};
static inline unsigned r2_ui_menu_next(unsigned item,uint8_t enabled,unsigned count){
 for(unsigned n=0;n<count;n++){item=(item+1)%count;if(enabled&(1u<<item))return item;}
 return count-1;
}
/* Debounced physical and bounded console presses share this exact transition
 * function. It returns at most one action per uninterrupted hold. */
static inline enum r2_ui_menu_action r2_ui_menu_step(struct r2_ui_menu *m,
 struct r2_ui_button_state *b,bool down,bool saver,uint8_t enabled,uint64_t now){
 enum r2_ui_menu_action action=R2_MENU_NONE;
 if(!m->open)m->range=m->lora=m->ble=false;
 unsigned count=m->ble?R2_BLE_ITEMS:R2_MENU_ITEMS;
#ifdef R2_HT1
 if(!m->open)m->settings=HT1_ROOT;
 if(m->settings)count=ht1_count(m);
#endif
 if(down&&!b->down){
  b->down=true;m->activity_ms=now;
  b->pressed_ms=now;b->held=false;b->wake=saver;b->help=false;
 }
 /* Classify the release edge too: a release at the threshold is long even
  * when no held sample happened at that instant. */
 if(b->down){
  m->activity_ms=now;
  uint64_t held=now>=b->pressed_ms?now-b->pressed_ms:0;
  /* Reserve zero while down for a hold that already fired. */
  m->hold_percent=m->open&&!b->held?(uint8_t)(held>=R2_UI_MENU_HOLD_MS?100:1+held*99/R2_UI_MENU_HOLD_MS):0;
  if(!b->held&&held>=(m->open?R2_UI_MENU_HOLD_MS:R2_UI_MENU_OPEN_MS)){
   b->held=true;m->hold_percent=0;
   if(!m->open){m->open=true;m->item=(uint8_t)r2_ui_menu_next(count-1,enabled,count);action=R2_MENU_OPEN;}
   else if(
#ifdef R2_HT1
    m->settings||
#endif
    (enabled&(1u<<m->item))){
#ifdef R2_HT1
    if(m->settings){
     ht1_select(m);
     action=R2_MENU_BACK;
    }else
#endif
    if(m->ble){
     if(m->item==R2_BLE_RX)action=R2_MENU_BLE_TOGGLE;
     else if(m->item==R2_BLE_BACK){m->ble=false;m->item=R2_MENU_BLE;action=R2_MENU_BACK;}
     else action=R2_MENU_BLE_HOP;
    }else if(m->lora){
#ifdef R2_LORA_DUAL_PROFILE
     if(m->range){
      unsigned choice=m->item;
      m->range=false;m->item=R2_LORA_RANGE;
      if(choice<4)return (enum r2_ui_menu_action)(R2_MENU_SET_LR+choice);
      return R2_MENU_BACK;
     }
#endif
     if(m->item==R2_MENU_MODE)action=R2_MENU_RX_TOGGLE;
     else if(m->item==R2_MENU_POWER)action=R2_MENU_TX_TOGGLE;
#ifdef R2_LORA_DUAL_PROFILE
     else if(m->item==R2_LORA_RANGE){m->range=true;m->item=0;return R2_MENU_RANGE_OPEN;}
#endif
     else {m->lora=false;m->item=R2_MENU_LORA;action=R2_MENU_BACK;}
    }else switch(m->item){
     case R2_MENU_MODE:action=R2_MENU_PROFILE;break;
     case R2_MENU_POWER:action=R2_MENU_OFF;break;
     case R2_MENU_BLE:m->ble=true;m->item=R2_BLE_RX;action=R2_MENU_BLE_OPEN;break;
     case R2_MENU_LORA:m->lora=true;m->item=R2_MENU_MODE;action=R2_MENU_LORA_OPEN;break;
#ifdef R2_HT1
     case R2_MENU_SETTINGS:m->settings=HT1_SETTINGS;m->item=0;action=R2_MENU_BACK;break;
#endif
     case R2_MENU_EXIT:m->open=false;action=R2_MENU_CLOSE;break;
    }
   }
  }
 }
 if(!down&&b->down){
  b->down=false;m->activity_ms=now;m->hold_percent=0;
  if(!b->held){
   if(b->wake)action=R2_MENU_WAKE;
   else if(m->open){
#ifdef R2_HT1
    if(m->settings)m->item=(m->item+1)%count;
    else
#endif
    m->item=(uint8_t)r2_ui_menu_next(m->item,enabled,count);
    action=R2_MENU_NEXT;}
   else action=R2_MENU_PAGE;
  }
  b->wake=false;
 }
 if(action==R2_MENU_LORA_OPEN||action==R2_MENU_BLE_OPEN||action==R2_MENU_BACK)return action;
 if(m->open&&
#ifdef R2_HT1
    !m->settings&&
#endif
    !(enabled&(1u<<m->item)))m->item=(uint8_t)r2_ui_menu_next(m->item,enabled,count);
 uint64_t idle=now>=m->activity_ms?now-m->activity_ms:0;
 if(m->open&&!down&&idle>=R2_UI_MENU_IDLE_MS){m->open=m->range=m->lora=m->ble=false;action=R2_MENU_CLOSE;}
 m->seconds=(uint8_t)(idle>=R2_UI_MENU_IDLE_MS?0:(R2_UI_MENU_IDLE_MS-idle+999)/1000);
 return action;
}
/* Use the raw edges after stable admission. Freeze the hold during release debounce. */
static inline enum r2_ui_menu_action r2_ui_menu_sample(struct r2_ui_menu *m,
 struct r2_ui_button_state *b,bool raw,bool stable,bool saver,uint8_t enabled,
 uint64_t changed,uint64_t now){
 if(raw&&!stable&&!b->down)m->activity_ms=now;
 uint64_t edge=(!raw&&b->down)||(stable&&!b->down)?changed:now;
 return r2_ui_menu_step(m,b,stable,saver,enabled,edge);
}
/* Releasing on the RF key consumes navigation. Continuing the hold opens the menu. */
static inline enum r2_ui_menu_action r2_ui_menu_sample_help(struct r2_ui_menu *m,
 struct r2_ui_button_state *b,bool raw,bool stable,bool saver,uint8_t enabled,
 bool help_enabled,uint64_t changed,uint64_t now){
 uint64_t edge=(!raw&&b->down)||(stable&&!b->down)?changed:now;
 bool preview=help_enabled&&!m->open&&b->down&&!b->held&&!b->wake&&!b->help&&
  edge>=b->pressed_ms&&edge-b->pressed_ms>=R2_UI_HELP_HOLD_MS;
 if(preview)b->help=true;
 bool helped=b->help;
 enum r2_ui_menu_action action=r2_ui_menu_sample(m,b,raw,stable,saver,enabled,changed,now);
 if(action==R2_MENU_OPEN){b->help=false;return action;}
 if(action==R2_MENU_PAGE&&helped){b->help=false;return preview?R2_MENU_HELP:R2_MENU_NONE;}
 return preview?R2_MENU_HELP:action;
}
#endif
