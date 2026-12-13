/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#ifndef R2_UI_MENU_H
#define R2_UI_MENU_H
#include <stdbool.h>
#include <stdint.h>
#define R2_UI_MENU_HOLD_MS UINT64_C(2500)
#define R2_UI_MENU_HOLD_LABEL "HOLD 2.5S"
#define R2_UI_HELP_HOLD_MS UINT64_C(1500)
#define R2_UI_MENU_IDLE_MS UINT64_C(5000)
enum r2_ui_menu_item {R2_MENU_MODE,R2_MENU_POWER,R2_MENU_BLE,R2_MENU_LORA,R2_MENU_EXIT,R2_MENU_ITEMS};
enum r2_ui_ble_item {R2_BLE_RX,R2_BLE_AUTO,R2_BLE_HOP1,R2_BLE_HOP2,R2_BLE_HOP3,R2_BLE_BACK,R2_BLE_ITEMS};
enum {R2_MENU_HOP_RESULT=R2_MENU_ITEMS};
enum r2_ui_menu_action {R2_MENU_NONE,R2_MENU_OPEN,R2_MENU_NEXT,R2_MENU_CLOSE,R2_MENU_PROFILE,R2_MENU_OFF,R2_MENU_BLE_TOGGLE,R2_MENU_LORA_TOGGLE,R2_MENU_PAGE,R2_MENU_WAKE,R2_MENU_HELP,R2_MENU_LORA_OPEN,R2_MENU_RX_TOGGLE,R2_MENU_TX_TOGGLE,R2_MENU_BACK,R2_MENU_BLE_OPEN,R2_MENU_BLE_HOP};
struct r2_ui_menu {
 uint64_t activity_ms;
 uint8_t item,hold_percent,seconds;
 bool open,lora,ble;
};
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
 if(!m->open)m->lora=m->ble=false;
 unsigned count=m->ble?R2_BLE_ITEMS:R2_MENU_ITEMS;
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
  if(!b->held&&held>=R2_UI_MENU_HOLD_MS){
   b->held=true;m->hold_percent=0;
   if(!m->open){m->open=true;m->item=(uint8_t)r2_ui_menu_next(count-1,enabled,count);action=R2_MENU_OPEN;}
   else if(enabled&(1u<<m->item)){
    if(m->ble){
     if(m->item==R2_BLE_RX)action=R2_MENU_BLE_TOGGLE;
     else if(m->item==R2_BLE_BACK){m->ble=false;m->item=R2_MENU_BLE;action=R2_MENU_BACK;}
     else action=R2_MENU_BLE_HOP;
    }else if(m->lora){
     if(m->item==R2_MENU_MODE)action=R2_MENU_RX_TOGGLE;
     else if(m->item==R2_MENU_POWER)action=R2_MENU_TX_TOGGLE;
     else {m->lora=false;m->item=R2_MENU_LORA;action=R2_MENU_BACK;}
    }else switch(m->item){
     case R2_MENU_MODE:action=R2_MENU_PROFILE;break;
     case R2_MENU_POWER:action=R2_MENU_OFF;break;
     case R2_MENU_BLE:m->ble=true;m->item=R2_BLE_RX;action=R2_MENU_BLE_OPEN;break;
     case R2_MENU_LORA:m->lora=true;m->item=R2_MENU_MODE;action=R2_MENU_LORA_OPEN;break;
     case R2_MENU_EXIT:m->open=false;action=R2_MENU_CLOSE;break;
    }
   }
  }
 }
 if(!down&&b->down){
  b->down=false;m->activity_ms=now;m->hold_percent=0;
  if(!b->held){
   if(b->wake)action=R2_MENU_WAKE;
   else if(m->open){m->item=(uint8_t)r2_ui_menu_next(m->item,enabled,count);action=R2_MENU_NEXT;}
   else action=R2_MENU_PAGE;
  }
  b->wake=false;
 }
 if(action==R2_MENU_LORA_OPEN||action==R2_MENU_BLE_OPEN||action==R2_MENU_BACK)return action;
 if(m->open&&!(enabled&(1u<<m->item)))m->item=(uint8_t)r2_ui_menu_next(m->item,enabled,count);
 uint64_t idle=now>=m->activity_ms?now-m->activity_ms:0;
 if(m->open&&!down&&idle>=R2_UI_MENU_IDLE_MS){m->open=m->lora=m->ble=false;action=R2_MENU_CLOSE;}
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
