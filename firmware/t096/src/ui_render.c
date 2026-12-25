#ifdef R2_LORA_DUAL_PROFILE
#define R2_LORA_RMS_LABEL "EST RMS"
#else
#define R2_LORA_RMS_LABEL "PRED RMS"
#endif
#if defined(PTOB_NAME_REGISTRY)
#include "ptob_registry.h"
#ifdef R2_COMMON_IMAGE
#include <zephyr/kernel.h>
#endif
#endif
/* SPDX-License-Identifier: Apache-2.0
 * Original pre-Zephyr watch/RF drawing, with an R2-only state adapter. */
#include "ui.h"
#include "rf_activity.h"
#ifdef R2_HT1
#include "ui_ht1_layout.h"
bool ht1_portrait;
#define CANVAS_W HT1_WIDTH
#define CANVAS_H HT1_HEIGHT
#else
#define CANVAS_W R2_UI_WIDTH
#define CANVAS_H R2_UI_HEIGHT
#endif
#ifdef R2_TZ_AUTO
#include "time_zone_config.h"
#endif
#include <stdio.h>
#include <stdarg.h>
#include <string.h>
/* Single ordinary UI caller only. No callback runs in an ISR, a mutex region
 * or an active SPI/DMA call. Cancelled pixels remain unpublished scratch. */
#ifdef R2_UI_PARTIAL_JOBS
static struct {
 r2_ui_render_checkpoint_fn checkpoint;
 void *context;
 unsigned remaining;
 unsigned x,y,w,h;
 bool active,aborted,critical,drawing;
} ui_raster;
static bool raster_checkpoint(void){
 if(!ui_raster.active)return true;
 if(!ui_raster.remaining)ui_raster.remaining=80;
 if(--ui_raster.remaining)return !ui_raster.aborted;
 ui_raster.remaining=80;
 if(ui_raster.checkpoint&&!ui_raster.checkpoint(ui_raster.context,R2_UI_RENDER_PIXELS))ui_raster.aborted=true;
 return !ui_raster.aborted;
}
/* Palette-only bulk spans keep the identical pre-80th-pixel checkpoint.
 * A refused continuation cannot modify even the boundary pixel. There is
 * no per-pixel atomic read, extra canvas or change to the ready-PT yield. */
static bool raster_fill_row(uint8_t *fb,int x,int y,int width,uint16_t color){
 /* Drawing primitives clip before calling. Full-frame chart spans are
  * already validated and pass the destination directly with x=y=0. */
 if(width<=0)return true;
 uint8_t *out=fb+(unsigned)y*CANVAS_W+(unsigned)x;
 if(ui_raster.aborted)return false;
 /* Keep the pre-80th-pixel checkpoint in both orientations. */
#ifdef R2_HT1
 while(ui_raster.active&&(unsigned)width>=ui_raster.remaining){
#else
 if(ui_raster.active&&(unsigned)width>=ui_raster.remaining){
#endif
  unsigned bulk=ui_raster.remaining-1;
  memset(out,(uint8_t)color,bulk);out+=bulk;width-=(int)bulk;
  ui_raster.remaining=1;
  if(!raster_checkpoint())return false;
  *out++=(uint8_t)color;--width;
 }
 memset(out,(uint8_t)color,(unsigned)width);
 if(ui_raster.active)ui_raster.remaining-=(unsigned)width;
 return true;
}
#define R2_UI_FILL_ROW(fb,x,y,w,color) raster_fill_row(fb,x,y,w,color)
#define R2_UI_DRAW_CALL(call) do { call; if(ui_raster.aborted)return; } while(0)
#define R2_UI_PIXEL_CHECKPOINT() do { if(!raster_checkpoint())return false; } while(0)
#define R2_UI_BOOL_ABORTED() ui_raster.aborted
static bool raster_boundary(enum r2_ui_render_stage stage){
 /* Adapter/calendar work stays base9 until the first ui_raster primitive. */
 if(stage==R2_UI_RENDER_PIXELS&&!ui_raster.critical&&!ui_raster.drawing)stage=R2_UI_RENDER_OPTIONAL;
 if(ui_raster.active&&ui_raster.checkpoint&&!ui_raster.checkpoint(ui_raster.context,stage))ui_raster.aborted=true;
 return !ui_raster.aborted;
}
#define R2_UI_OPTIONAL_CALL(call) do { if(!raster_boundary(R2_UI_RENDER_OPTIONAL))return false; call; } while(0)
#define R2_UI_PIXEL_VISIBLE(xp,yp) (!ui_raster.w||((xp)>=(int)ui_raster.x&&(yp)>=(int)ui_raster.y&&(xp)<(int)(ui_raster.x+ui_raster.w)&&(yp)<(int)(ui_raster.y+ui_raster.h)))
/* Intersect bulk primitives before their loops. A16-row loss job must not
 * spend critical CPU visiting the other144rows merely to reject each pixel. */
static void raster_bounds(int *x,int *y,int *w,int *h){
 int left=0,top=0,right_bound=CANVAS_W,bottom_bound=CANVAS_H;
 if(ui_raster.active&&ui_raster.w){
  left=ui_raster.x;top=ui_raster.y;
  right_bound=left+ui_raster.w;bottom_bound=top+ui_raster.h;
 }
 int right=*x+*w,bottom=*y+*h;
 if(*x<left)*x=left;
 if(*y<top)*y=top;
 if(right>right_bound)right=right_bound;
 if(bottom>bottom_bound)bottom=bottom_bound;
 *w=right>*x?right-*x:0;*h=bottom>*y?bottom-*y:0;
}
#define R2_UI_RECT_BOUNDS(x,y,w,h) raster_bounds(&(x),&(y),&(w),&(h))
/* OPTIONAL keeps the worker UNSAFE/base9 until the next bounded pixel
 * checkpoint; no post-formatter promotion window is needed.
 * One guarded formatter entry avoids duplicating scheduling boundaries
 * at every optional label. No format conversion begins at critical priority. */
static bool __attribute__((format(printf,3,4))) raster_snprintf(
 char *out,size_t size,const char *format,...){
 if(ui_raster.active&&ui_raster.critical)return true;
 if(!raster_boundary(R2_UI_RENDER_OPTIONAL))return 0;
 va_list args;va_start(args,format);int result=vsnprintf(out,size,format,args);va_end(args);
 (void)result;return true;
}
#else
/* Legacy profiles have no partial scheduler or writable raster state. */
static bool raster_boundary(enum r2_ui_render_stage stage){(void)stage;return true;}
#define R2_UI_DRAW_CALL(call) do {call;}while(0)
#define R2_UI_PIXEL_CHECKPOINT() do {}while(0)
#define R2_UI_BOOL_ABORTED() false
#define R2_UI_PIXEL_VISIBLE(x,y) true
#define R2_UI_OPTIONAL_CALL(call) do {call;}while(0)
static bool __attribute__((format(printf,3,4))) raster_snprintf(char *out,size_t size,const char *format,...){
 va_list args;va_start(args,format);(void)vsnprintf(out,size,format,args);va_end(args);return true;
}
#endif
#define snprintf raster_snprintf
#ifdef R2_TZ_WIRE
static const char *tile_zone(const struct r2_ui_zone_cache *,const struct r2_ui_model *,
 uint64_t,int64_t,int64_t *);
#endif

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#define UI_FRAME_BYTES R2_UI_FRAME_BYTES
#define UI_COLOR(name) R2_UI_COLOR_##name
#define UI_PIXEL_WRITE(fb,offset,color) ((fb)[offset]=(uint8_t)(color))
#include "../legacy_ui/draw.inc"
#pragma GCC diagnostic pop

#ifdef R2_COMMON_IMAGE
int r2_setup_screen(const char *action,const char *id,const char *hint)
{
 /* The lower 4096 bytes hold private staging. Never scan them out. */
 _Static_assert(48*R2_UI_WIDTH+PS_PAGE <= R2_UI_FRAME_BYTES,"setup isolation");
 uint8_t *fb=r2_setup_buffer();
 memset(fb,0,48*R2_UI_WIDTH);
 char digits[17];
 for(unsigned i=0;i<17;i++)digits[i]=id[i]>='a'?id[i]-32:id[i];
 char first[9]={0};
 memcpy(first,digits,8);
 if(!label(fb,3,2,action,1,C_AMBER)||!label(fb,3,14,first,1,C_WHITE)||
    !label(fb,3,24,digits+8,1,C_WHITE)||!label(fb,3,37,hint,1,C_CYAN))return -1;
 uint64_t end=k_uptime_get()+250;
 for(unsigned y=0;y<48;y+=16)
  if(r2_display_region(fb,0,y,R2_UI_WIDTH,16,end,NULL,NULL))return -1;
 return r2_display_brightness(100);
}
#endif

static bool __attribute__((noinline)) watch_panel(uint8_t *fb,int y,int h){return round_panel(fb,3,y,74,h,C_PANEL,C_BEZEL);}
uint8_t r2_ui_menu_enabled(const struct r2_ui_model *m){
 uint8_t mask=(1u<<R2_MENU_POWER)|(1u<<R2_MENU_EXIT);
#ifdef R2_HT1
 mask|=1u<<R2_MENU_SETTINGS;
#endif
 if(m->profile_supported)mask|=1u<<R2_MENU_MODE;
 if(m->ble_rx_supported)mask|=1u<<R2_MENU_BLE;
#ifdef R2_LORA
 mask|=1u<<R2_MENU_LORA;
#endif
 return mask;
}
static const char *ble_hop_name(unsigned hop){
 static const char *const names[]={"AUTO RC","MIN HOP 1","MIN HOP 2","MIN HOP 3"};
 return names[hop<=3?hop:0];
}
enum {MENU_DISABLED=1,MENU_FOCUS=2,MENU_POWER_FOCUS=4,MENU_CURRENT=8};
#ifdef R2_HT1
#define MENU_WIDTH (ht1_portrait?74:81)
#else
enum {MENU_WIDTH=74};
#endif
static bool menu_row(uint8_t *fb,int y,int height,const char *name,unsigned style,unsigned hold){
 bool focus=style&MENU_FOCUS;
 uint16_t ink=focus?C_BG:(style&MENU_DISABLED)?C_DIM:C_WHITE;
 if(focus){
  uint16_t accent=style&MENU_POWER_FOCUS?C_AMBER:C_CYAN;
  R2_UI_BOOL_CALL(round_panel(fb,3,y,MENU_WIDTH,height,accent,accent));
 }
#ifdef R2_HT1
 R2_UI_BOOL_CALL(label(fb,5,y+(height-7)/2,name,1,ink));
#else
 R2_UI_BOOL_CALL(label(fb,8,y+(height-7)/2,name,1,ink));
#endif
 if(style&MENU_CURRENT)
  R2_UI_BOOL_CALL(fill(fb,MENU_WIDTH-4,y+(height-3)/2,3,3,ink==C_WHITE?C_GREEN:ink));
 if(focus&&hold)R2_UI_BOOL_CALL(fill(fb,7,y+height-2,(MENU_WIDTH-8)*hold/100,1,C_BG));
 return true;
}
static bool ble_menu_rows(uint8_t *fb,const struct r2_ui_model *m,const struct r2_ui_menu *menu){
#ifdef R2_HT1
 const int top=ht1_portrait?32:16,pitch=ht1_portrait?14:10,gap=ht1_portrait?6:3;
#else
 enum {top=35,pitch=14,gap=7};
#endif
 unsigned enabled=r2_ui_menu_controls(m,menu);
 R2_UI_BOOL_CALL(fill(fb,5,top+pitch+gap/2,MENU_WIDTH-4,1,C_BEZEL));
 for(unsigned i=0;i<R2_BLE_ITEMS;i++){
  int y=top+(int)i*pitch+(i?gap:0);
  unsigned style=enabled&(1u<<i)?(i==menu->item?MENU_FOCUS:0):MENU_DISABLED;
  const char *name=i==R2_BLE_RX?(m->ble_rx_requested?"BLE RX OFF":"BLE RX ON"):
                  i==R2_BLE_BACK?"BACK":ble_hop_name(i-R2_BLE_AUTO);
  if(i>=R2_BLE_AUTO&&i<=R2_BLE_HOP3&&i-R2_BLE_AUTO==m->ble_min_hop)
   style|=MENU_CURRENT;
  R2_UI_BOOL_CALL(menu_row(fb,y,pitch,name,style,menu->hold_percent));
 }
 return true;
}
#ifdef R2_LORA_DUAL_PROFILE
/* Use a single worker snapshot for all three lines, including while
 * searching. META and precision windows use different modem settings. */
static void lora_radio_rows(const struct r2_lora_view *v,bool fresh,char channel[16],
                            const char **mod,const char **bw){
 *mod="SF-- 4/-";*bw="-- kHz";channel[0]=0;
 unsigned t=v->rx_tuning;
 if(!fresh||v->fault||!v->requested||!v->active||!t||t>R2_RX_FIXED){
  strcpy(channel,"RADIO --");return;
 }
 if(t<R2_RX_META){
  unsigned ch=t-1,f=9024+4*ch;
  snprintf(channel,16,"CH%02u %u.%u",ch,f/10,f%10);
  *mod="SF8 4/5";*bw="62.5 kHz";
 }else{
  strcpy(channel,t==R2_RX_META?"META 922.4":"922.4 MHz");
  *mod=t==R2_RX_META||v->radio_schedule==8?"SF11 4/8":
       v->radio_schedule==9?"SF10 4/8":v->radio_schedule==10?"SF8 4/8":"SF5 4/7";
  *bw="500 kHz";
 }
}
static const char *lora_range_label(const struct r2_lora_view *v,unsigned row){
 if(row==0)return v->radio_schedule==8?"LR 30S ON":"LR 30S";
 if(row==1)return v->radio_schedule==9?"MR 15S ON":"MR 15S";
 if(row==3)return v->radio_schedule==11?"HF 1Hz ON":"HF 1Hz";
 if(row==2)return v->radio_schedule==10?"SR  5S ON":"SR  5S";
 return "BACK";
}
static const char *lora_role(const struct r2_ui_model *m,bool fresh){
 const struct r2_lora_view *v=&m->lora;
 if(!fresh||!v->requested||v->fault||(!v->transmitter&&(!v->active||v->scanning)))
  return m->profile_rc?"RC":"GM";
 return m->profile_rc?
  (v->radio_schedule==8?"RC LR":v->radio_schedule==9?"RC MR":v->radio_schedule==10?"RC SR":v->radio_schedule==11?"RC HF":"RC"):
  (v->radio_schedule==8?"GM LR":v->radio_schedule==9?"GM MR":v->radio_schedule==10?"GM SR":v->radio_schedule==11?"GM HF":"GM");
}
#endif
static const char *menu_hold_hint(const struct r2_ui_status *s){
 return s->button_down&&!s->menu.hold_percent?"RELEASE":R2_UI_MENU_HOLD_LABEL;
}
static bool menu_render(uint8_t *fb,const struct r2_ui_model *m,const struct r2_ui_status *s,uint64_t now){
 char text[24];
 R2_UI_BOOL_CALL(watch_panel(fb,1,13));R2_UI_BOOL_CALL(label(fb,s->menu.range?19:s->menu.ble?31:28,4,s->menu.range?"PROFILE":s->menu.ble?"BLE":s->menu.lora?"LoRa":"MENU",1,C_WHITE));
 R2_UI_BOOL_CALL(snprintf(text,sizeof text,"%.5s %s",m->unit,m->profile_rc?"RC":"GM"));R2_UI_BOOL_CALL(row_label5(fb,20,text,C_DIM));
 R2_UI_BOOL_CALL(fill(fb,5,30,70,1,C_BEZEL));
 unsigned row=0;uint8_t enabled=r2_ui_menu_controls(m,&s->menu);
 if(s->menu.ble)R2_UI_BOOL_CALL(ble_menu_rows(fb,m,&s->menu));
 else for(unsigned i=0;i<R2_MENU_ITEMS;i++){
  if(s->menu.lora&&(s->menu.range||i!=R2_MENU_POWER)&&!(enabled&(1u<<i)))continue;
  if((!s->menu.lora&&i==R2_MENU_MODE&&!m->profile_supported)||(!s->menu.lora&&i==R2_MENU_BLE&&!m->ble_rx_supported))continue;
#ifndef R2_LORA
  if(i==R2_MENU_LORA)continue;
#endif
  const char *name="EXIT";
#ifdef R2_LORA
  if(s->menu.lora){
#ifdef R2_LORA_DUAL_PROFILE
   if(s->menu.range)name=lora_range_label(&m->lora,i);
   else
#endif
   if(i==R2_MENU_MODE)name=!m->lora.transmitter&&m->lora.requested?"RX OFF":"RX ON";
   else if(i==R2_MENU_POWER)name=m->profile_rc?"TX --":m->lora.transmitter&&m->lora.requested?"TX OFF":"TX ON";
#ifdef R2_LORA_DUAL_PROFILE
   else if(i==R2_LORA_RANGE)name="PROFILE >";
#endif
   else name="BACK";
  }else
#endif
  switch(i){
   case R2_MENU_MODE:name=m->profile_rc?"GM MODE":"RC MODE";break;
   case R2_MENU_POWER:name="POWER OFF";break;
   case R2_MENU_BLE:name="BLE >";break;
#ifdef R2_LORA
   case R2_MENU_LORA:
    name="LoRa >";break;
#endif
  }
  unsigned style=enabled&(1u<<i)?(i==s->menu.item?MENU_FOCUS:0):MENU_DISABLED;
  if(i==R2_MENU_POWER&&!s->menu.lora)style|=MENU_POWER_FOCUS;
  R2_UI_BOOL_CALL(menu_row(fb,35+(int)row++*17,16,name,style,s->menu.hold_percent));
 }
 const char *result=NULL;uint16_t color=C_GREEN;
 if(m->profile_switching){result="SWITCHING";color=C_AMBER;}
 else if(now<s->menu_result_until){
  if(s->menu_result){result="CHANGE FAILED";color=C_AMBER;}
  else if(s->menu_result_item==R2_MENU_BLE)result=m->ble_rx_requested?"BLE RX ON":"BLE RX OFF";
  else if(s->menu_result_item==R2_MENU_HOP_RESULT)result=ble_hop_name(m->ble_min_hop);
  else if(s->menu_result_item==R2_MENU_MODE)result=m->profile_rc?"RC MODE":"GM MODE";
#ifdef R2_LORA
  else if(s->menu_result_item==R2_MENU_LORA){R2_UI_BOOL_CALL(snprintf(text,sizeof text,"LoRa %s %s",m->lora.transmitter?"TX":"RX",m->lora.requested?"ON":"OFF"));result=text;}
#endif
 }
 else if(s->menu.ble&&!m->profile_rc){result="RC MODE ONLY";color=C_DIM;}
#ifdef R2_LORA
 else if(s->menu.lora&&m->profile_rc){result="GM ONLY";color=C_AMBER;}
 else if(!s->menu.ble&&s->menu.item==R2_MENU_LORA){
  if(m->lora.fault){result="RADIO FAULT";color=C_AMBER;}
  else if(m->lora.requested&&!m->lora.active){result=m->lora.transmitter?"TX WAIT":"RX INHIBITED";color=C_AMBER;}
  else if(!m->lora.requested&&m->lora.active){result="STOPPING";color=C_AMBER;}
 }
#endif
 if(result)R2_UI_BOOL_CALL(label(fb,(80-((int)strlen(result)*6-1))/2,s->menu.ble?129:126,result,1,color));
 R2_UI_BOOL_CALL(label(fb,16,139,"TAP NEXT",1,C_DIM));R2_UI_BOOL_CALL(row_label7(fb,150,menu_hold_hint(s),C_WHITE));

 return true;
}

/* Public scalar helpers may run in main while UI is preempted. */
#undef snprintf
const char *r2_ui_reset_text(unsigned reason)
{
 switch(reason){
 case R2_UI_RESET_PIN:return "RESET PIN";
 case R2_UI_RESET_SOFTWARE:return "SOFTWARE";
 case R2_UI_RESET_POWER:return "POWER ON";
 case R2_UI_RESET_BROWNOUT:return "BROWNOUT";
 case R2_UI_RESET_WATCHDOG:return "WATCHDOG";
 case R2_UI_RESET_LOCKUP:return "CPU LOCKUP";
 case R2_UI_RESET_WAKE:return "WAKE";
 case R2_UI_RESET_DEBUG:return "DEBUG";
 case R2_UI_RESET_MULTIPLE:return "MULTIPLE";
 case R2_UI_RESET_WD_PROFILE:return "WD PROFILE";
 case R2_UI_RESET_WD_CORE:return "WD CPU";
 case R2_UI_RESET_WD_FAULT:return "WD FAULT";
 case R2_UI_RESET_WD_RECOVERY:return "WD RECOVERY";
 default:return "UNKNOWN";
 }
}
void r2_ui_uptime_text(char out[16],uint64_t uptime_ms)
{
 uint64_t seconds=uptime_ms/1000,days=seconds/86400;
 if(days>999999){snprintf(out,16,">999999d");return;}
 if(days>999){snprintf(out,16,"%llud %02uh",(unsigned long long)days,(unsigned)(seconds/3600%24));return;}
 snprintf(out,16,"%llud%02u:%02u:%02u",(unsigned long long)days,
  (unsigned)(seconds/3600%24),(unsigned)(seconds/60%60),(unsigned)(seconds%60));
}

void r2_ui_identity_name(char out[25],uint64_t id,const char *name)
{
 /* Authenticated supplied names precede local display aliases. */
 if(name&&name[0]&&strncmp(name,"Clock-",6)){snprintf(out,25,"%s",name);return;}
#ifdef R2_COMMON_IMAGE
 if(ps_alias(&r2_runtime,id,out))return;
#elif defined(PTOB_NAME_REGISTRY)
 const char *alias=ptob_registry_name(id);
 if(alias){snprintf(out,25,"%s",alias);return;}
#endif
 if(id)snprintf(out,25,"%04x",(unsigned)(id&UINT16_MAX));
 else snprintf(out,25,"--");
}
/* Diagnostic evidence stays separate from timing selection and HOT authority. */
static void shadow_value(char out[16],uint32_t ns,bool valid);
static bool gps_pps_live(const struct r2_ui_model *m,bool fresh){
 return fresh&&(m->clock.pps_present||(m->pps_precision.epoch&&
   m->pps_precision.age_us>=0&&m->pps_precision.age_us<R2_PPS_FRESH_US));
}
static bool local_pps_current(const struct r2_ui_model *m,uint64_t now){
 if(now<m->sampled_ms||now-m->sampled_ms>2500||!gps_pps_live(m,true))return false;
 int64_t age=m->clock.pps_present?m->clock.pps_age_us:m->pps_precision.age_us;
 return age>=0&&age<R2_PPS_FRESH_US&&
   (now-m->sampled_ms)*1000<(uint64_t)(R2_PPS_FRESH_US-age);
}
static bool hot_current(const struct r2_ui_model *m,uint64_t now){
#ifdef R2_GM7_NATIVE
 if(m->gm7_owner)return now>=m->sampled_ms&&now-m->sampled_ms<=2500&&!m->profile_rc&&!m->profile_switching&&m->local_hot_standby;
#endif
 return now>=m->sampled_ms&&now-m->sampled_ms<=2500&&
   !m->profile_rc&&!m->profile_switching&&m->scope_active&&m->role==R2_UI_FOLLOWER&&
   m->local_hot_standby&&m->precision.authorized&&m->precision.map_valid;
}
static bool active_gm_current(const struct r2_ui_model *m,uint64_t now){
#ifdef R2_GM7_NATIVE
 if(m->gm7_owner)return now>=m->sampled_ms&&now-m->sampled_ms<=2500&&!m->profile_rc&&!m->profile_switching&&(m->gm7_known&2);
#endif
 return now>=m->sampled_ms&&now-m->sampled_ms<=2500&&
   !m->profile_rc&&!m->profile_switching&&m->scope_active&&m->role==R2_UI_GM;
}
void r2_ui_holds_update(struct r2_ui_holds *h,const struct r2_ui_model *m,uint64_t now){
 uint32_t stamp=now/1000<UINT32_MAX?(uint32_t)(now/1000)+1:UINT32_MAX;
 bool pps=local_pps_current(m,now);
#ifdef R2_HT1
 pps=pps&&(m->clock.fix_active||m->clock.state==R2_TIME_PPS_HOLD)&&!m->clock.input_error;
#endif
 if(!pps)h->pps_since=0;else if(!h->pps_since||h->pps_since>stamp)h->pps_since=stamp;
 if(!hot_current(m,now))h->hot_since=0;else if(!h->hot_since||h->hot_since>stamp)h->hot_since=stamp;
 if(!active_gm_current(m,now))h->active_since=0;else if(!h->active_since||h->active_since>stamp)h->active_since=stamp;
#ifdef R2_GM7_NATIVE
 if(m->gm7_owner){
  uint32_t *holds[3]={&h->hot_since,&h->active_since,&h->pps_since};
  uint32_t durations[3]={m->gm7_hot_ms,m->gm7_active_ms,m->gm7_pps_ms};
  for(unsigned i=0;i<3;i++)if(*holds[i]&&(m->gm7_known&(1u<<i))&&durations[i]!=UINT32_MAX&&m->gm7_at_ms>=durations[i]){
   uint64_t start=(m->gm7_at_ms-durations[i])/1000+1;*holds[i]=start>UINT32_MAX?UINT32_MAX:(uint32_t)start;
  }
 }
#endif
}
bool r2_ui_witness_page(const struct r2_ui_model *m,unsigned page){
 (void)m;return page==R2_UI_SHADOW_PAGE||page==R2_UI_PRECISION_PAGE;
}
static void hold_text(char out[24],const char *name,uint32_t since,uint64_t now){
 uint64_t seconds=since&&now/1000>=since-1?now/1000-(since-1):0;
 if(seconds/60>9999)snprintf(out,24,"%s >9999m",name);
 else snprintf(out,24,"%s %02u:%02u",name,(unsigned)(seconds/60),(unsigned)(seconds%60));
}
static bool active_hold_label(uint8_t *fb,int y,const char *text){
 if(strlen(text)<=12){R2_UI_BOOL_CALL(row_label4(fb,y,text,C_GREEN));return true;}
 /* Keep four-digit minutes and seconds on one line. Reuse the 5x7 font,
  * trimming only empty glyph columns for unusually long durations. */
 int x=4;
 for(;*text;++text){
  if(*text==' '){x+=3;continue;}
  const uint8_t *g=glyph(*text);int first=0,last=4;
  while(first<4&&!g[first])++first;
  while(last>first&&!g[last])--last;
  for(int col=first;col<=last;++col)for(int row=0;row<7;++row)
   if(g[col]&(1u<<row))R2_UI_BOOL_CALL(pixel(fb,x+col-first,y+row,C_GREEN));
  x+=last-first+2;
 }

 return true;
}
static void shadow_mean(char out[24],const struct r2_shadow_session_view *v,bool valid){
 if(!valid)snprintf(out,24,"--");
 else if(v->mean_tenth_ns>-10000&&v->mean_tenth_ns<10000){int64_t n=v->mean_tenth_ns;snprintf(out,24,"%s%u.%u ns",n<0?"-":"+",(unsigned)((n<0?-n:n)/10),(unsigned)((n<0?-n:n)%10));}
 else {int64_t n=v->mean_tenth_ns/10;char magnitude[16];shadow_value(magnitude,(uint32_t)(n<0?-n:n),true);snprintf(out,24,"%c%s",n<0?'-':'+',magnitude);}
}
static const char *hot_title(const struct r2_ui_model *m,bool fresh,bool hot){
 if(!fresh)return "HOT --";
 if(m->profile_rc||!m->gm_capable)return "HOT OFF";
 if(hot)return "HOT";
 if(m->gm_cold)return "COLD STANDBY";
 return m->role==R2_UI_GM?"ACTIVE GM":"HOT WAIT";
}
static const char *hot_reason(const struct r2_ui_model *m,bool fresh,bool hot){
#ifdef R2_GM7_NATIVE
 if(m->gm7_owner&&!m->profile_rc&&(m->gm7_known&R2_UI_GM7_OWNER_FAULT))return "OWNER FAULT";
#endif
 if(!fresh)return "STATE STALE";
 if(m->profile_rc)return "RC MODE";
 if(hot)return "QUALIFIED";
 if(m->role==R2_UI_GM)return m->hot_ready?"PEER HOT":"NO HOT PEER";
 if(!m->gm_capable)return "CLIENT ONLY";
 if(m->gm_cold)return m->scope_active&&m->precision.authorized&&m->precision.map_valid?"TIMING SYNC":"SYNC WAIT";
 if(!m->clock.fix_active&&m->clock.state!=R2_TIME_PPS_HOLD)return m->clock.rmc_status=='V'?"GPS NO FIX":"GPS WAIT";
 if(!gps_pps_live(m,fresh))return "PPS WAIT";
 if(!m->source_eligible)return "SOURCE DWELL";
 if(m->hot_refusal&1)return "PEER WAIT";
 if(m->hot_refusal&(4|8))return "PEER SOURCE";
 if(m->hot_refusal&16)return "AUTH WAIT";
 if(m->hot_refusal&32)return "BLE MAP WAIT";
 return "CONTROL WAIT";
}
/* Select authenticated serving time independently of local GPS diagnostics. */
void r2_ui_select_ble_time(struct r2_ui_model *m,uint64_t utc,uint64_t at,uint64_t now,uint64_t until,bool valid)
{
 bool local_coarse=m->clock.valid&&!m->ble_time_selected;
 m->ble_time_selected=false;m->ble_valid_until_us=0;
 if(m->role!=R2_UI_FOLLOWER)return;
 m->clock.valid=local_coarse;
 /* The timing owner bounds until using the immutable delivered map/source
  * expiry; presentation does not invent a shorter50ms worker-cadence lease.
  * Keep independently valid local coarse time if BLE output is unavailable. */
 if(!m->scope_active||!m->authenticated_gm||!valid||now<at||now>=until||utc>INT64_MAX-(now-at))return;
 m->clock.utc_us=(int64_t)(utc+now-at);m->clock.valid=true;
 m->ble_time_selected=true;m->ble_valid_until_us=until;m->sync_age_ms=(uint32_t)((now-at)/1000);
}
bool r2_ui_ble_current(const struct r2_ui_model *m,uint64_t now)
{
 return m->ble_time_selected&&now<=UINT64_MAX/1000&&now*1000<m->ble_valid_until_us;
}
#ifdef R2_LORA
static bool lora_watch_selected(const struct r2_ui_model *m){return m->lora.choice==RC8_SELECT_LORA||m->lora.display_held||m->lora.display_acquiring;}
static uint32_t __attribute__((noinline)) lora_gap_ms(void){return R2_LORA_GAP_MS;}
static unsigned lora_sync_phase(const struct r2_ui_model *m,uint64_t now){
 const struct r2_lora_view *v=&m->lora;
 if(v->fault)return UI_LORA_SYNC_FAULT;
 if(!v->requested)return UI_LORA_SYNC_OFF;
 if(now<m->sampled_ms||now-m->sampled_ms>2500||!v->active)return UI_LORA_SYNC_WAIT;
#ifdef R2_LORA_DUAL_PROFILE
 if(v->scanning)return UI_LORA_SYNC_SCAN;
#endif
 if(v->metadata_cached&&v->observer_available){
  if((uint64_t)v->rx_age_ms+now-m->sampled_ms>=lora_gap_ms())return UI_LORA_SYNC_GAP;
  if(!v->context_known)return UI_LORA_SYNC_STALE;
 }
 if(!v->context_known)return UI_LORA_SYNC_META;
 if(!v->link_samples)return UI_LORA_SYNC_PAIR;
 uint64_t age=v->rx_age_ms;
 if(age!=UINT32_MAX)age+=now-m->sampled_ms;
 if(age==UINT32_MAX||age>=lora_gap_ms())return UI_LORA_SYNC_GAP;
 return UI_LORA_SYNC_TRAIN;
}
static const char *lora_sync_text(unsigned phase){
 switch(phase){
#ifdef R2_LORA_DUAL_PROFILE
 case UI_LORA_SYNC_SCAN:return "SCANNING";
#endif
 case UI_LORA_SYNC_META:return "WAIT META";case UI_LORA_SYNC_PAIR:return "WAIT PAIR";
 case UI_LORA_SYNC_TRAIN:return "BUILDING FIT";case UI_LORA_SYNC_GAP:return "PAIR GAP";
 case UI_LORA_SYNC_OFF:return "LORA OFF";case UI_LORA_SYNC_FAULT:return "RADIO FAULT";
 case UI_LORA_SYNC_STALE:return "META STALE";
 default:return "LISTENING";
 }
}
static unsigned lora_fit_seconds(const struct r2_lora_view *v){
#if defined(R2_LORA_PASSIVE_SLOW)||defined(R2_LORA_PASSIVE_FAST)
 if(!v->context_known&&!v->metadata_cached)return 0;
 unsigned limit=v->metadata_cached?R2_LORA_HISTORY_S:R2_LORA_TRAIN_S;
 return v->fit_span_ms/1000>limit?limit:v->fit_span_ms/1000;
#else
 (void)v;return 0;
#endif
}
static void lora_sync_progress(char out[24],const struct r2_lora_view *v){
 snprintf(out,24,"%u/%us",lora_fit_seconds(v),R2_LORA_TRAIN_S);
}
static bool lora_at(const struct r2_ui_model *m,uint64_t now,uint64_t until,int64_t *utc){
 const struct r2_lora_view *v=&m->lora;
 uint64_t at=v->sampled_us/1000,fraction=v->sampled_us%1000;
 if(now<m->sampled_ms||now-m->sampled_ms>2500||!m->platform_ready||m->profile_switching||
    !v->requested||!v->active||v->fault||!v->utc_us||now>UINT64_MAX/1000||
    now<at||v->sampled_us>=until||now>=until/1000||v->utc_us<fraction||
    (now-at)*1000>(uint64_t)INT64_MAX||v->utc_us-fraction>(uint64_t)INT64_MAX-(now-at)*1000)return false;
 if(utc)*utc=(int64_t)(v->utc_us-fraction+(now-at)*1000);
 return true;
}
static bool lora_input_current(const struct r2_ui_model *m,uint64_t now){
 return m->lora.state==RC8_AVAILABLE&&lora_at(m,now,m->lora.until_us,NULL);
}
bool r2_ui_lora_primary(const struct r2_ui_model *m,uint64_t now){
 const struct r2_lora_view *v=&m->lora;
 bool explicit_lora=m->ble_rx_supported&&!m->ble_rx_requested&&v->requested&&!v->transmitter;
 if(!lora_watch_selected(m))return explicit_lora;
 if(explicit_lora)return true;
 bool ble_current=r2_ui_ble_current(m,now);
 bool ble_present=now>=m->sampled_ms&&now-m->sampled_ms<=2500&&m->platform_ready&&
  !m->profile_switching&&m->ble_active&&(!m->ble_rx_supported||m->ble_rx_requested)&&
  (ble_current||m->sync_attempt);
 if(ble_present&&ble_current&&m->profile_rc&&m->clock.valid&&!m->ble_local_holdover)return false;
 /* A retained estimate is still useful on the independent RF page, but may
  * not replace a live BLE acquisition screen. Qualified LoRa can cover
  * acquisition while the RC has no live BLE clock. */
 bool qualified=v->time_valid&&v->quality_known&&!v->display_held&&
  !v->display_acquiring&&lora_input_current(m,now);
#if defined(R2_LORA_PASSIVE_SLOW)||defined(R2_LORA_PASSIVE_FAST)
 qualified=qualified&&v->context_known&&v->rx_age_ms<35000&&
  now-m->sampled_ms<35000-v->rx_age_ms;
#endif
 return !ble_present||qualified||(v->lr_pair&&v->display_acquiring&&!ble_current);
}
static bool lora_current(const struct r2_ui_model *m,uint64_t now){
 const struct r2_lora_view *v=&m->lora;
 if(!lora_watch_selected(m)||v->transmitter)return false;
 if(v->choice==RC8_SELECT_LORA&&v->state==RC8_AVAILABLE)return lora_at(m,now,v->until_us,NULL);
 #ifdef R2_LORA_PASSIVE_SLOW
 /* Explicit same-boot display cache; native freshness remains expired. */
 return v->choice==RC8_SELECT_NONE&&v->state==RC8_EXPIRED&&(v->display_held||v->display_acquiring)&&
  !v->time_valid&&!v->quality_known&&
  (v->display_until_us==UINT64_MAX
#ifdef R2_LORA_DUAL_PROFILE
   ||(v->radio_schedule==8&&(v->display_acquiring||v->display_held)&&v->metadata_cached&&!v->observer_available&&
      (v->lr_pair||(v->context_known&&v->display_until_us<=v->tz_until_us)))
#endif
  )&&lora_at(m,now,v->display_until_us,NULL);
#else
 return v->choice==RC8_SELECT_NONE&&v->state==RC8_EXPIRED&&v->display_held&&
  v->until_us<=UINT64_MAX-(R2_LORA_DISPLAY_HOLD_US-RC8_HOLD_US)&&
  v->display_until_us<=v->until_us+R2_LORA_DISPLAY_HOLD_US-RC8_HOLD_US&&lora_at(m,now,v->display_until_us,NULL);
#endif
}
static bool lora_observer_current(const struct r2_ui_model *m,uint64_t now){
 return !m->lora.transmitter&&m->lora.observer_available&&lora_at(m,now,m->lora.display_until_us,NULL);
}
static uint32_t lora_metric_ns(const struct r2_lora_view *v){
 if(v->lr_fine)return v->prediction_rms_ns;
#ifndef R2_LORA_DUAL_PROFILE
 if(v->metadata_cached)return v->prediction_rms_ns;
#endif
 return v->link_rms_ns;
}
#ifdef R2_LORA_PASSIVE_SLOW
/* Age of the last accepted precision pair, never the frozen fit reference or
 * DISC/META traffic. Keep the UTC/TZ cache while expiring dial presentation. */
static bool lora_precision_recent(const struct r2_ui_model *m,uint64_t now,uint32_t limit_ms){
 const struct r2_lora_view *v=&m->lora;uint64_t at=v->sampled_us/1000;
 return now>=at&&v->rx_age_ms<=limit_ms&&now-at<=limit_ms-v->rx_age_ms;
}
#endif
static bool lora_face_current(const struct r2_ui_model *m,uint64_t now){
 return lora_current(m,now)
#ifdef R2_LORA_PASSIVE_SLOW
  &&(m->lora.metadata_cached||lora_precision_recent(m,now,300000u))
#endif
  ;
}
/* Permit an early watch face using actual pre-update prediction errors.
 * No fitted two-point residual, source grant or change to the trained map. */
static bool lora_early_face(const struct r2_lora_view *v){
 return v->lr_fine||(v->display_acquiring&&v->metadata_cached&&v->observer_available&&
  v->context_known&&v->prediction_n&&v->prediction_rms_ns<10000);
}
static bool lora_dial_current(const struct r2_ui_model *m,uint64_t now){
 return lora_face_current(m,now)&&(!m->lora.metadata_cached||
  ((m->lora.context_known||m->lora.lr_fine)&&((m->lora.quality_known&&!m->lora.display_acquiring)||lora_early_face(&m->lora))&&(uint64_t)m->lora.rx_age_ms+now-m->sampled_ms<lora_gap_ms()));
}
static bool lora_rms_current(const struct r2_ui_model *m,uint64_t now){
 if(m->lora.metadata_cached)return m->lora.prediction_n&&(m->lora.lr_fine||lora_metric_ns(&m->lora))&&lora_metric_ns(&m->lora)!=UINT32_MAX&&
  (lora_observer_current(m,now)||lora_input_current(m,now)||lora_current(m,now));
 return !m->lora.transmitter&&lora_input_current(m,now)&&m->lora.link_samples>=4&&
#if defined(R2_LORA_PASSIVE_FAST)||defined(R2_LORA_PASSIVE_SLOW)
  m->lora.quality_known&&
#endif
  m->lora.fit_age_ms<R2_LORA_FIT_HOLD_MS&&now-m->sampled_ms<R2_LORA_FIT_HOLD_MS-m->lora.fit_age_ms;
}
bool r2_ui_lora_tof_ns(const struct r2_ui_model *m,uint64_t now,uint32_t *ns){
 const struct r2_lora_view *v=&m->lora;
 if(!ns||!lora_input_current(m,now)||v->transmitter||v->choice!=RC8_SELECT_LORA||
    v->rtt_base_count!=2||!v->rtt_life_8s||v->rtt_value_ns>125000000u||
    (!v->rtt_positive&&v->rtt_value_ns<R2_LORA_TOF_FLOOR_NS)||
    (now-v->sampled_us/1000)*1000>=(uint64_t)v->rtt_life_8s*8000000)return false;
 *ns=v->rtt_positive?v->rtt_value_ns:0;return true;
}
#if !defined(R2_LORA_PASSIVE_FAST)&&!defined(R2_LORA_PASSIVE_SLOW)
static void lora_tof_text(char out[24],const char *name,char prefix,uint64_t magnitude){
 const char *unit=magnitude<1000?"ns":magnitude<1000000?"us":"ms";
 uint32_t scale=magnitude<1000?1:magnitude<1000000?1000:1000000;
 /* At most12 glyphs, including sign and units, on the80px display. */
 if(scale==1)snprintf(out,24,"%s %c%uns",name,prefix,(unsigned)magnitude);
 else if(magnitude%scale==0)snprintf(out,24,"%s %c%u%s",name,prefix,(unsigned)(magnitude/scale),unit);
 else if(magnitude/scale<100)snprintf(out,24,"%s %c%u.%02u%s",name,prefix,(unsigned)(magnitude/scale),(unsigned)(magnitude%scale*100/scale),unit);
 else snprintf(out,24,"%s %c%u.%u%s",name,prefix,(unsigned)(magnitude/scale),(unsigned)(magnitude%scale*10/scale),unit);
}
#endif
static void lora_header_name(char out[9],const char *name){
 size_t n=0;while(n<8&&name[n])++n;
 /* Truncate received UTF-8 only between code points. */
 while(n&&((unsigned char)name[n]&0xc0)==0x80)--n;
 memcpy(out,name,n);out[n]=0;
}

#endif
static bool ble_display_time(const struct r2_ui_model *m,uint64_t now,int64_t *utc,bool *coarse)
{
 *coarse=false;
 if(now<m->sampled_ms||now-m->sampled_ms>2500)return false;
 if(m->clock.valid&&m->clock.utc_us>=0&&(!m->ble_time_selected||r2_ui_ble_current(m,now))){
  uint64_t delta=m->ble_time_selected?(now-m->sampled_ms)*1000:0;
  if(delta>(uint64_t)(INT64_MAX-m->clock.utc_us))return false;
  *utc=m->clock.utc_us+(int64_t)delta;*coarse=m->ble_depth_estimate;return true;
 }
 if(!m->coarse_valid||now>UINT64_MAX/1000||now*1000<m->coarse_at_us||
    m->coarse_utc_us>INT64_MAX||now*1000-m->coarse_at_us>(uint64_t)INT64_MAX-m->coarse_utc_us)return false;
#ifdef R2_HT1
 if(m->profile_rc&&m->boundary_clock&&
    (!m->ble_active||m->profile_switching||now*1000>=m->ble_valid_until_us))return false;
#endif
 *utc=(int64_t)(m->coarse_utc_us+now*1000-m->coarse_at_us);*coarse=true;return true;
}
static bool ble_analog(const struct r2_ui_model *m,uint64_t now)
{
 if(now<m->sampled_ms||now-m->sampled_ms>2500||!m->platform_ready||!m->clock.valid||m->clock.utc_us<0||!m->scope_active)return false;
 if(m->role==R2_UI_GM)return m->clock.source_available||m->gm_source_fresh;
 if(m->boundary_clock)return !m->ble_depth_estimate&&m->role==R2_UI_FOLLOWER&&m->authenticated_gm&&r2_ui_ble_current(m,now)&&m->precision.map_valid;
 return m->role==R2_UI_FOLLOWER&&m->authenticated_gm&&r2_ui_ble_current(m,now)&&m->follower_pps_valid&&m->precision.map_valid&&m->sync_age_ms<=2500;
}

bool r2_ui_analog(const struct r2_ui_model *m,uint64_t now)
{
#ifdef R2_LORA
 if(r2_ui_lora_primary(m,now))return lora_dial_current(m,now);
#endif
 return ble_analog(m,now);
}
static bool ble_face_locked(const struct r2_ui_model *m,uint64_t now)
{
 if(m->role==R2_UI_GM||m->boundary_clock)return ble_analog(m,now);
 if(now<m->sampled_ms||now-m->sampled_ms>2500||!m->platform_ready||
    now>UINT64_MAX/1000||now*1000>=m->face_lock_until_us||m->face_rms_ns>200)return false;
 int64_t utc;bool coarse;
 return ble_display_time(m,now,&utc,&coarse);
}

bool r2_ui_face_locked(const struct r2_ui_model *m,uint64_t now)
{
#ifdef R2_LORA
 /* Dial permission is presentation, not BLE/PLL lock or source authority. */
 if(r2_ui_lora_primary(m,now))return lora_dial_current(m,now);
#endif
 return ble_face_locked(m,now);
}
static const char *ble_servo_state(const struct r2_ui_model *m,uint64_t now)
{
 if(m->ble_depth_estimate&&r2_ui_ble_current(m,now))return "RC ESTIMATE";
 if(m->boundary_clock)return ble_analog(m,now)?(m->ble_local_holdover?"LOCAL HOLD":m->rc_source_held?"HELD SOURCE":"RECEIVING"):"ACQUIRING";
 if(ble_face_locked(m,now))return "LOCKED";
 if(now<m->sampled_ms||now-m->sampled_ms>2500||(m->ble_time_selected&&!r2_ui_ble_current(m,now))||!m->scope_active||
    m->role!=R2_UI_FOLLOWER||!m->precision.authorized)return "UNAVAILABLE";
 if(m->precision.locked&&m->precision.map_valid)return "LOCKED";
 /* Initial authorized acquisition is distinct from a previously accepted stale map. */
 if(!m->precision.map_valid&&m->precision.correction_age_valid&&m->precision.correction_age_ms>=1500)return "UNAVAILABLE";
 return "ACQUIRING";
}

const char *r2_ui_servo_state(const struct r2_ui_model *m,uint64_t now)
{
#ifdef R2_LORA
 if(r2_ui_lora_primary(m,now))return lora_current(m,now)?(!lora_face_current(m,now)||(m->lora.display_acquiring&&!m->lora.lr_fine)?"ACQUIRING":m->lora.display_held?"HOLD":"RECEIVING"):"UNAVAILABLE";
#endif
 return ble_servo_state(m,now);
}
#ifdef R2_LORA
bool r2_ui_lora_train_current(const struct r2_ui_model *m,uint64_t now)
{
 if(now<m->sampled_ms||now-m->sampled_ms>2500||!m->lora.active||m->lora.fault||
    !m->lora.time_valid||m->lora.state!=RC8_AVAILABLE)return false;
#if defined(R2_LORA_PASSIVE_FAST)||defined(R2_LORA_PASSIVE_SLOW)
 return m->lora.age_ms<LP_CADENCE_BOUND_US/1000&&
  now-m->sampled_ms<LP_CADENCE_BOUND_US/1000-m->lora.age_ms;
#else
 return true;
#endif
}
#endif
bool r2_ui_saver_allowed(const struct r2_ui_model *m,uint64_t now)
{
#ifdef R2_LORA
 if(r2_ui_lora_primary(m,now))return lora_current(m,now)&&(!m->lora.metadata_cached||lora_dial_current(m,now))
#ifdef R2_LORA_PASSIVE_SLOW
  &&lora_precision_recent(m,now,120000u)
#endif
  ;
#endif
 /* Saver eligibility has no dial loss grace.
  * A follower's local GPS is a witness and cannot stand in for BLE sync. */
 if(!r2_ui_face_locked(m,now)||!r2_ui_analog(m,now)||!m->scope_active||
#ifndef R2_DC_PROFILE
    !m->ble_active||
#endif
    m->profile_switching)return false;
 if(m->role==R2_UI_GM){
  if(!m->gm_source_fresh||!m->clock.pps_present||m->clock.pps_age_us<0||m->clock.pps_age_us>=R2_PPS_FRESH_US)return false;
  return (now-m->sampled_ms)*1000<(uint64_t)(R2_PPS_FRESH_US-m->clock.pps_age_us);
 }
 return m->precision.authorized&&m->precision.map_valid&&
   (m->boundary_clock||(m->precision.locked&&m->follower_pps_valid));
}
bool r2_ui_display_time(const struct r2_ui_model *m,uint64_t now,int64_t *utc,bool *coarse)
{
 *coarse=false;
 if(now<m->sampled_ms||now-m->sampled_ms>2500)return false;
#ifdef R2_LORA
 if(r2_ui_lora_primary(m,now)){
  if(!lora_current(m,now))return false;
  uint64_t value=m->lora.utc_us-m->lora.sampled_us%1000+(now-m->lora.sampled_us/1000)*1000;
  if(value>INT64_MAX)return false;
  *utc=(int64_t)value;*coarse=!m->lora.lr_fine;return true;
 }
#endif
 return ble_display_time(m,now,utc,coarse);
}

#ifdef R2_TZ_WIRE
/* Boot-local presentation only. Unknown updates carry no replacement zone. */
static struct r2_tz display_tz_input(const struct r2_ui_model *m,uint64_t now,uint8_t *source){
 *source=0;
 if(now<m->sampled_ms||now-m->sampled_ms>2500||now>UINT64_MAX/1000)return r2_tz_unknown();
#ifdef R2_LORA
 if(r2_ui_lora_primary(m,now)){
  if((now*1000<m->lora.tz_until_us||m->lora.metadata_cached)&&r2_tz_valid(m->lora.tz)){
   *source=R2_UI_TZ_LORA|(m->lora.tz_observed?R2_UI_TZ_OBSERVED:0)|(now*1000>=m->lora.tz_until_us?R2_UI_TZ_CACHED:0);return m->lora.tz;
  }
  return r2_tz_unknown();
 }
#endif
 if(now*1000<m->tz_until_us&&r2_tz_valid(m->tz)){
  *source=m->role==R2_UI_GM&&m->gm_source_fresh?R2_UI_TZ_LOCAL:R2_UI_TZ_NETWORK;return m->tz;
 }
 return r2_tz_unknown();
}
void r2_ui_display_tz_update(struct r2_ui_model *m,struct r2_tz previous,uint8_t source,bool fresh){
 m->display_tz=r2_tz_valid(previous)?previous:r2_tz_unknown();m->display_tz_source=m->display_tz.id?source:0;
 /* Boot lifetime RAM only. Unknown/expired metadata, unavailable UTC and
  * mode/stop transitions cannot erase a learned geographic preference. */
 if(!fresh)return;
 uint8_t incoming;struct r2_tz value=display_tz_input(m,m->sampled_ms,&incoming);
 if(r2_tz_valid(value)){m->display_tz=value;m->display_tz_source=incoming;}
}
static struct r2_tz watch_zone_input(const struct r2_ui_model *m,uint64_t now,uint8_t *flags){
#ifdef CONFIG_BOARD_HT1
 unsigned v=ht1_runtime();
 if(v>>8){
  *flags=R2_UI_TZ_LOCAL;
  if(v&HT1_RUNTIME_FIXED)return (struct r2_tz){UINT16_MAX,((int)(v>>16)-12)*60};
  return (struct r2_tz){(v>>8)&255,0};
 }
#endif
 return display_tz_input(m,now,flags);
}
struct r2_tz r2_ui_display_zone(const struct r2_ui_model *m,uint64_t now,int64_t utc,uint8_t *flags){
 *flags=0;
 if(now<m->sampled_ms||now-m->sampled_ms>2500)return r2_tz_unknown();
 struct r2_tz value=watch_zone_input(m,now,flags);
 if(!r2_tz_valid(value)&&r2_tz_valid(m->display_tz)){
  value=m->display_tz;*flags=m->display_tz_source|R2_UI_TZ_CACHED;
 }
 if(!r2_tz_valid(value))return r2_tz_unknown();
#ifdef R2_TZ_AUTO
 if(!r2_tz_db_known(value.id))*flags|=R2_UI_TZ_FOREIGN;
 else if(R2_TZ_MODE!=R2_TZ_MANUAL_OFFSET){
  *flags|=R2_UI_TZ_CALENDAR;
  /* Keep identity for diagnostics when its calendar cannot safely convert. */
  if(utc<0||!r2_tz_db_offset(value.id,(uint64_t)utc,&value.offset_min))return value;
 }
#endif
 int64_t local;
 if(r2_tz_local_us(value,utc,&local))*flags|=R2_UI_TZ_LOCAL_VALID;
 return value;
}
static const char *clock_zone_label(struct r2_tz tz){
#ifdef R2_TZ_AUTO
 const char *label=r2_tz_db_label(tz);
 if(label)return label;
#else
 if(tz.id==1)return "UTC";
 if(tz.id==2&&tz.offset_min==-300)return "CDT";
 if(tz.id==2&&tz.offset_min==-360)return "CST";
#endif
 return "LOC";
}
/* The model, USB and every timing owner retain UTC. */
const char *r2_ui_clock_zone(const struct r2_ui_model *m,uint64_t now,int64_t utc,int64_t *shown){
 *shown=utc;uint8_t flags;struct r2_tz tz=r2_ui_display_zone(m,now,utc,&flags);
 if(!(flags&R2_UI_TZ_LOCAL_VALID)||!r2_tz_local_us(tz,utc,shown))return "UTC";
 return clock_zone_label(tz);
}
#endif
static bool sync_display_context(const struct r2_ui_model *m,uint64_t now){
 return m->profile_supported&&m->profile_rc&&m->boundary_clock&&!m->ble_deep_scope&&
   !m->profile_switching&&m->platform_ready&&m->ble_active&&
   now>=m->sampled_ms&&now-m->sampled_ms<=2500;
}
void r2_ui_sync_display_update(struct r2_ui_sync_display *c,const struct r2_ui_model *m,uint64_t now,bool drawn){
 if(!sync_display_context(m,now)||(c->at_ms&&now<c->at_ms)){
  *c=(struct r2_ui_sync_display){0};return;
 }
 int64_t utc;bool coarse;
 if(r2_ui_analog(m,now)&&r2_ui_display_time(m,now,&utc,&coarse)){
  /* Startup gets no grace until an actual analog frame has completed. */
  if(drawn||c->at_ms)*c=(struct r2_ui_sync_display){.utc_us=utc,.at_ms=now};
 }else if(c->at_ms){
  if(!c->loss_ms)c->loss_ms=now;
  /* One original loss deadline; repeated bad models cannot move it. */
  if(now<c->loss_ms||now-c->loss_ms>=500)*c=(struct r2_ui_sync_display){0};
 }
}
bool r2_ui_sync_display_time(const struct r2_ui_sync_display *c,const struct r2_ui_model *m,uint64_t now,int64_t *utc){
#ifdef R2_LORA
 if(r2_ui_lora_primary(m,now))return false;
#endif
 if(!sync_display_context(m,now)||!c->at_ms||!c->loss_ms||now<c->at_ms||
    now<c->loss_ms||now-c->loss_ms>=500||c->utc_us<0)return false;
 uint64_t delta=now-c->at_ms;
 if(delta>(uint64_t)(INT64_MAX-c->utc_us)/1000)return false;
 *utc=c->utc_us+(int64_t)(delta*1000);return true;
}
#ifdef R2_DC_PROFILE
static void dc_age(char out[12],uint32_t ms){
 if(ms==UINT32_MAX)snprintf(out,12,"--");else if(ms<1000)snprintf(out,12,"%ums",ms);
 else if(ms<1000000)snprintf(out,12,"%us",ms/1000);else snprintf(out,12,">999s");
}
#endif
static uint32_t age_ms(int64_t age){return age<0||age/1000>UINT32_MAX?UINT32_MAX:(uint32_t)(age/1000);}
void r2_ui_reception(struct r2_ui_model *m,const struct r2_link_quality_view *q,uint64_t now){
 uint64_t age=q->last_rx&&now>=q->last_rx?(now-q->last_rx)/1000:UINT64_MAX;
 m->ble_rx_age_ms=age>UINT32_MAX?UINT32_MAX:(uint32_t)age;
 m->ble_delivery_per_mille=q->delivery_per_mille>1000?1000:q->delivery_per_mille;
 m->ble_reception_valid=q->samples&&q->last_rx&&now>=q->last_rx;
#ifdef R2_HT1
 m->proximity.rssi_dbm=q->rssi_dbm;
 m->proximity.rssi_valid=q->rssi_valid&&q->last_rx&&now>=q->last_rx;
#endif
}
static void shadow_value(char out[16],uint32_t ns,bool valid){
 if(!valid)snprintf(out,16,"--");
 else if(ns<1000)snprintf(out,16,"%u ns",ns);
 else if(ns<1000000)snprintf(out,16,"%u.%03u us",ns/1000,ns%1000);
 else snprintf(out,16,"%u.%03u ms",ns/1000000,(ns%1000000)/1000);
}
void r2_ui_rf_lamps(uint8_t out[8],const struct r2_ui_model *m,uint64_t now)
{
 memset(out,0,8);
 /* Show the transport latch in every fresh frame, including isolated events. */
 if(m->ble_active&&now>=m->sampled_ms&&now-m->sampled_ms<250)
  for(unsigned i=0;i<8;i++)out[i]=m->lamps[i]&R2_RF_DIRECTION_MASK;
}
#define snprintf raster_snprintf

static bool __attribute__((noinline)) render_snapshot(ui_snapshot_t *s,
 const struct r2_ui_model *m,const struct r2_ui_status *status,uint64_t now,
 bool critical,const struct r2_ui_zone_cache *zone,struct r2_ui_tile_view *view,
 const char **label_zone,unsigned *facts){
#ifndef R2_TZ_WIRE
 (void)zone;
#endif
 bool model_fresh=now>=m->sampled_ms&&now-m->sampled_ms<=2500;
 bool fresh=model_fresh;
 if(m->ble_time_selected&&!r2_ui_ble_current(m,now))fresh=false;
 *s=(ui_snapshot_t){0};
 s->unit_name=m->unit;s->page=status->page;s->rf_help=status->help;
 bool native_precision=status->page==2&&!m->profile_rc;
 bool face_locked=native_precision?ble_face_locked(m,now):r2_ui_face_locked(m,now);
 int64_t grace_utc=0;
 bool sync_grace=r2_ui_sync_display_time(&status->sync_display,m,now,&grace_utc);
 bool face_visible=face_locked||sync_grace;
 bool follower_face=face_locked&&m->role!=R2_UI_GM&&!m->boundary_clock;
 s->native_boundary_clock=m->boundary_clock;s->native_boundary_held=m->rc_source_held||sync_grace;
 s->native_profile_supported=m->profile_supported;s->native_profile_rc=m->profile_rc;
 s->native_rc_serving_clients=m->profile_rc&&!m->profile_switching&&fresh&&
     m->ble_active&&r2_ui_ble_current(m,now)&&m->rc_serving_clients;
 s->native_time_relay_hops=m->time_relay_hops;
 bool metric_current=!m->boundary_clock||r2_ui_ble_current(m,now);
 s->native_pll_locked=metric_current&&fresh&&m->scope_active&&m->role==R2_UI_FOLLOWER&&m->precision.authorized&&m->precision.map_valid&&m->precision.locked;
 s->native_rms_valid=metric_current&&(follower_face||(fresh&&m->scope_active&&m->precision.rms_valid));
 if(!critical)R2_UI_OPTIONAL_CALL(r2_precision_format(s->native_rms,sizeof(s->native_rms),follower_face?m->face_rms_ns:m->precision.rms_ns,s->native_rms_valid));
 if(s->native_rms_valid&&m->precision.rms_ns>9999999)R2_UI_BOOL_CALL(snprintf(s->native_rms,sizeof(s->native_rms),">9999 us"));
 s->die_temperature_valid=model_fresh&&m->temperature_valid;
 s->die_temperature_c=m->temperature_qc/4;
 s->gnss_native_health=true;s->native_served_time=face_visible||(fresh&&m->clock.valid);
 s->native_analog_eligible=face_visible;
 s->native_ble_time=(face_visible&&m->role!=R2_UI_GM)||(fresh&&m->ble_time_selected);
#ifdef R2_LORA
 if(!native_precision&&r2_ui_lora_primary(m,now)){
  s->native_pll_locked=s->native_rms_valid=s->native_ble_time=false;
  s->native_rms_valid=lora_rms_current(m,now);
  if(!critical)R2_UI_OPTIONAL_CALL(r2_precision_format(s->native_rms,sizeof s->native_rms,lora_metric_ns(&m->lora),s->native_rms_valid));
  s->native_served_time=face_locked;
 }
#endif
 s->native_hot_standby=fresh&&m->scope_active&&m->role==R2_UI_FOLLOWER&&m->local_hot_standby&&m->precision.authorized&&m->precision.map_valid;
#ifdef R2_LORA
 if(!native_precision&&r2_ui_lora_primary(m,now))s->native_hot_standby=false;
#endif
 int64_t display_utc=0;bool coarse=false;
 s->utc_valid=r2_ui_display_time(m,now,&display_utc,&coarse);
 s->native_depth_estimate=s->utc_valid&&m->ble_depth_estimate&&r2_ui_ble_current(m,now);
#ifdef R2_LORA
 s->native_depth_estimate=s->native_depth_estimate&&!r2_ui_lora_primary(m,now);
#endif
 if(s->native_depth_estimate){s->native_rms_valid=false;s->native_rms[0]=0;}
 if(sync_grace){s->utc_valid=true;display_utc=grace_utc;coarse=true;}
#ifdef R2_HT1
 s->native_rc_coarse=m->profile_rc&&m->boundary_clock&&m->coarse_valid&&coarse&&s->utc_valid&&!sync_grace;
#ifdef R2_LORA
 s->native_rc_coarse=s->native_rc_coarse&&!r2_ui_lora_primary(m,now);
#endif
#endif
 if(view){view->utc_us=display_utc;view->valid=s->utc_valid;view->coarse=coarse;}
 const char *clock_zone=NULL;
#ifdef R2_TZ_WIRE
 if(status->page==0||status->screensaver){
  int64_t shown=display_utc;clock_zone=s->utc_valid?(critical?tile_zone(zone,m,now,display_utc,&shown):r2_ui_clock_zone(m,now,display_utc,&shown)):"UTC";
#ifdef R2_HT1
  if(!s->utc_valid&&m->profile_rc
#ifdef CONFIG_BOARD_HT1
    &&!(ht1_runtime()>>8)
#endif
    ){
   uint8_t source;
   struct r2_tz tz=display_tz_input(m,now,&source);
   if(r2_tz_valid(tz))clock_zone=clock_zone_label(tz);
  }
#endif
  /* Normalize signed local dates before converting to the dial's day seconds-> */
  int64_t day=INT64_C(86400000000),tod=shown%day;
  if(tod<0)tod+=day;
  if(s->utc_valid)display_utc=tod;
 }
#endif
 s->utc_second=s->utc_valid?(uint32_t)(display_utc/1000000):0;
 s->subsecond_quarter=s->utc_valid?(display_utc%1000000)/250000:0;
 s->state=!s->utc_valid?CLOCK_NO_TIME:s->native_analog_eligible?CLOCK_LOCKED:CLOCK_ACQUIRING;
 if((m->ble_local_holdover&&s->utc_valid)||s->native_depth_estimate)s->state=CLOCK_HOLDOVER;
 bool settling=now>=m->sampled_ms&&now-m->sampled_ms<=2500&&(m->sync_attempt||(m->boundary_clock&&m->ble_active&&!r2_ui_ble_current(m,now)))&&!s->native_analog_eligible;
 if(settling)s->state=CLOCK_ACQUIRING;
 s->native_reason=settling?UI_NATIVE_NONE:coarse&&!face_locked?UI_NATIVE_SOURCE_STALE:!fresh?UI_NATIVE_SOURCE_STALE:!s->utc_valid?UI_NATIVE_NO_TIME:
     m->role==R2_UI_FOLLOWER?UI_NATIVE_PPS_UNASSOCIATED:!m->scope_active?UI_NATIVE_NO_GM:UI_NATIVE_LOCAL_COARSE;
#ifdef R2_LORA_PASSIVE_SLOW
 if(r2_ui_lora_primary(m,now)&&!m->lora.lr_fine&&(m->lora.display_held||m->lora.display_acquiring)&&lora_current(m,now)){
  s->state=m->lora.display_held&&lora_face_current(m,now)?CLOCK_HOLDOVER:CLOCK_ACQUIRING;
  s->native_reason=lora_face_current(m,now)?UI_NATIVE_SOURCE_STALE:UI_NATIVE_NONE;
 }
#endif
 s->boot_elapsed_seconds=now/1000;s->pps_seen=fresh&&m->clock.pps_present;
#ifdef R2_HT1
 s->pps_seen=s->pps_seen&&m->clock.fix_active&&!m->clock.input_error;
#endif
 s->pps_age_ms=age_ms(m->clock.pps_age_us);s->rmc_age_ms=age_ms(m->clock.gps_age_us);
 s->gnss_bytes_seen=m->clock.rx_age_us>=0;s->gnss_rx_age_ms=age_ms(m->clock.rx_age_us);
 s->gnss_sv_seen=m->clock.sats_used;s->gnss_signal_age_s=age_ms(m->clock.gga_age_us)/1000;
 /* The lamp reports only a recent local GNSS PPS edge in every clock role.
  * BLE UTC, map/PLL lock and HOT status cannot synthesize this indication. */
 s->pulse_indicator=r2_ui_local_pulse(m,now)?UI_PULSE_PPS:UI_PULSE_OFF;
 s->ble_mode_known=true;s->ble_mode_enabled=m->ble_active;s->ble_tx_active=m->ble_active;
 s->rf_ble_tx_mode=m->ble_active;
 s->ui_role.grandmaster=fresh&&m->scope_active&&m->role==R2_UI_GM;
 s->native_rx_known=model_fresh&&m->ble_active&&m->ble_reception_valid;
 if(s->native_rx_known&&m->ble_rx_age_ms<1500&&now-m->sampled_ms<1500-m->ble_rx_age_ms)
  s->native_rx_bars=m->ble_delivery_per_mille>=900?4:m->ble_delivery_per_mille>=750?3:m->ble_delivery_per_mille>=500?2:m->ble_delivery_per_mille?1:0;
 /* Cached names survive temporary metadata loss. Only a live RC scope
  * may put a BLE parent in the header, never a search or a local GM. */
 if(m->role!=R2_UI_GM&&(!m->boundary_clock||m->scope_active)&&
    (settling||face_visible||(fresh&&m->role==R2_UI_FOLLOWER&&m->scope_active)))
  R2_UI_BOOL_CALL(snprintf(s->ui_role.header,sizeof(s->ui_role.header),"%s>%.8s",m->unit,m->relay_selected?m->upstream_name:m->root_name));
 else R2_UI_BOOL_CALL(snprintf(s->ui_role.header,sizeof(s->ui_role.header),"%s",m->unit));
#ifdef R2_LORA
 if(r2_ui_lora_primary(m,now)){
  if(!critical){
  char provider[9];R2_UI_OPTIONAL_CALL(lora_header_name(provider,m->upstream_name[0]?m->upstream_name:"--"));
  R2_UI_BOOL_CALL(snprintf(s->ui_role.header,sizeof s->ui_role.header,"%s>%s",m->unit,provider));
  }
  s->ui_role.grandmaster=false;
  s->native_lora_source=true;
#ifdef R2_LORA_DUAL_PROFILE
  s->native_lora_role=lora_role(m,model_fresh);
#endif
  s->native_lora_acquiring=!m->lora.lr_fine&&!(s->native_analog_eligible&&lora_early_face(&m->lora))&&(m->lora.display_acquiring||
   (!m->lora.display_held&&!lora_input_current(m,now))||!lora_face_current(m,now));
  s->native_lora_phase=(uint8_t)lora_sync_phase(m,now);s->native_lora_samples=m->lora.context_known||m->lora.metadata_cached?m->lora.link_samples:0;
  s->native_lora_fit_s=(uint16_t)lora_fit_seconds(&m->lora);
  s->native_lr_fine=m->lora.lr_fine;
  s->native_lora_observed=m->lora.metadata_cached&&lora_observer_current(m,now);
  s->native_lora_pair_s=m->lora.rx_age_ms/1000;s->native_lora_error_s=m->lora.prediction_age_ms==UINT32_MAX?UINT32_MAX:m->lora.prediction_age_ms/1000;
  if(s->native_lora_acquiring)s->native_analog_eligible=false;
  s->native_rms_valid=lora_rms_current(m,now);
  if(!critical)R2_UI_OPTIONAL_CALL(r2_precision_format(s->native_rms,sizeof s->native_rms,lora_metric_ns(&m->lora),s->native_rms_valid));
  if(s->utc_valid&&!m->lora.lr_fine&&m->lora.display_acquiring&&!m->lora.observer_available&&m->lora.metadata_cached)
   R2_UI_BOOL_CALL(snprintf(s->native_rms,sizeof s->native_rms,"COARSE"));
  if(s->native_lora_observed&&!m->lora.prediction_n)R2_UI_BOOL_CALL(snprintf(s->native_rms,sizeof s->native_rms,"NEXT PAIR"));
#ifndef R2_HT1
  bool signal=model_fresh&&m->lora.requested&&m->lora.active&&!m->lora.fault&&m->lora.rssi_valid&&
   m->lora.rx_age_ms<R2_LORA_SIGNAL_HOLD_MS&&now-m->sampled_ms<R2_LORA_SIGNAL_HOLD_MS-m->lora.rx_age_ms;
  s->native_rx_known=signal;s->native_rx_bars=signal?(m->lora.rssi_half_dbm>=-160?4:m->lora.rssi_half_dbm>=-190?3:m->lora.rssi_half_dbm>=-220?2:1):0;
#endif
#ifdef R2_LORA_PASSIVE_SLOW
  if(!m->lora.metadata_cached&&s->native_lora_acquiring){
   if(s->native_lora_phase==UI_LORA_SYNC_TRAIN||s->native_lora_phase==UI_LORA_SYNC_GAP)
    R2_UI_BOOL_CALL(snprintf(s->native_rms,sizeof s->native_rms,"%u/%us",s->native_lora_fit_s,R2_LORA_TRAIN_S));
   else R2_UI_BOOL_CALL(snprintf(s->native_rms,sizeof s->native_rms,"%s",lora_sync_text(s->native_lora_phase)));
  }else if(!m->lora.metadata_cached&&m->lora.display_held&&lora_current(m,now)){
  uint64_t age=(uint64_t)m->lora.age_ms+(now-m->sampled_ms);
  unsigned seconds=age/1000>UINT32_MAX?UINT32_MAX:(unsigned)(age/1000);
  R2_UI_BOOL_CALL(snprintf(s->native_rms,sizeof s->native_rms,"%us",seconds));
  }
#endif
 }
#endif
 if(facts)*facts=(fresh?1u:0u)|(native_precision?2u:0u)|(face_locked?4u:0u);
 *label_zone=clock_zone;
 if(view){
  view->pulse=s->pulse_indicator==UI_PULSE_PPS;view->edge=m->clock.pps_edges;
  view->analog=s->native_analog_eligible&&s->native_served_time&&s->utc_valid;
 }
 if(critical)return true;
 /* DC displays the standard USB client sampling rate. The existing dial
  * renderer colors the entire badge from the live die temperature. */
#ifdef R2_DC_PROFILE
 s->active_ble_slots=32;
#else
 /* Beat value comes from timing owner, not display cadence or control traffic. */
 s->active_ble_slots=fresh?m->precision_beat_hz:0;
#endif
 /* RF diagnostics retain each input's own UTC even when another input is
  * selected for the watch. Never substitute selected LoRa/local pixels-> */
 bool ble_rf=model_fresh&&m->scope_active&&m->clock.valid&&m->clock.utc_us>=0&&
  (r2_ui_ble_current(m,now)||active_gm_current(m,now));
 uint64_t ble_utc=ble_rf?(uint64_t)m->clock.utc_us+(now-m->sampled_ms)*1000:0;
 s->rf_sources.ble=(ui_rf_source_t){.available=ble_rf,.fresh=ble_rf,.utc=true,.second=(uint32_t)(ble_utc/1000000)};
#ifdef R2_LORA
 s->lora_enabled=model_fresh&&m->lora.requested;s->lora_active=model_fresh&&m->lora.active&&!m->lora.fault;
 s->lora_fault=model_fresh&&m->lora.fault;
 s->lora_tx_mode=s->lora_enabled&&m->lora.transmitter;
 s->lora_locked=r2_ui_lora_train_current(m,now);
 int64_t lora_utc=0;bool lora_fresh=lora_input_current(m,now)&&(!m->lora.metadata_cached||m->lora.rx_age_ms<lora_gap_ms());
 bool lora_observed=lora_observer_current(m,now);
 bool observer_fresh=m->lora.metadata_cached&&lora_observed&&m->lora.context_known&&
  m->lora.rx_age_ms<lora_gap_ms()&&now-m->sampled_ms<lora_gap_ms()-m->lora.rx_age_ms;
 lora_fresh=lora_fresh||observer_fresh;
 s->native_rf_lora_estimated=observer_fresh&&!(m->lora.time_valid&&m->lora.quality_known&&m->lora.state==RC8_AVAILABLE);
 bool lora_time=!m->lora.transmitter&&(lora_fresh||lora_current(m,now)||lora_observed);
 if(lora_time)lora_at(m,now,lora_observed?m->lora.display_until_us:(m->lora.display_held||m->lora.display_acquiring)?m->lora.display_until_us:m->lora.until_us,&lora_utc);
 s->rf_sources.lora=(ui_rf_source_t){.available=lora_time,.fresh=lora_fresh,.utc=true,.second=(uint32_t)(lora_utc/1000000)};
 const struct r2_ui_rf_comparison *comparison=&m->rf_comparison;
 bool compare=model_fresh&&ble_rf&&lora_time&&lora_fresh&&now>=comparison->sampled_us/1000&&
  now<comparison->until_us/1000;
 s->rf_sources.delta_valid=compare&&(comparison->flags&R2_UI_RF_DELTA);
 s->rf_sources.drift_valid=s->rf_sources.delta_valid&&(comparison->flags&R2_UI_RF_RATE);
 s->rf_sources.delta_ns=comparison->delta_ns;s->rf_sources.drift_ppb=comparison->drift_ppb;
 s->native_rf_comparison_estimated=s->rf_sources.delta_valid&&(comparison->flags&R2_UI_RF_ESTIMATE);
 if(s->lora_active&&s->lora_enabled&&m->lora.activity_age_ms<250&&now>=m->sampled_ms&&now-m->sampled_ms<250-m->lora.activity_age_ms
#if defined(R2_LORA_PASSIVE_SLOW)||defined(R2_LORA_PASSIVE_FAST)
    &&m->lora.activity_kind>=1&&m->lora.activity_kind<=R2_LORA_ACTIVITY_UNKNOWN
#endif
   ){
#if defined(R2_LORA_PASSIVE_SLOW)||defined(R2_LORA_PASSIVE_FAST)
  unsigned kind=m->lora.activity_kind-1;
#else
  unsigned kind=m->lora.activity_kind==1?UI_RF_TIME:UI_RF_PPS;
#endif
  s->rf_lamps[UI_RF_LORA][kind]=m->lora.transmitter?UI_RF_TX:UI_RF_RX;
 }
#endif
 /* Transport activity remains visible while time/map qualification is absent.
  * A stalled model cannot keep lamps on; no time authority is inferred. */
 r2_ui_rf_lamps(s->rf_lamps[UI_RF_BLE],m,now);
 if(now>=m->sampled_ms&&now-m->sampled_ms<R2_RF_NEW_PACKET_US/1000)
  for(unsigned i=0;i<8;i++)
   if(s->rf_lamps[UI_RF_BLE][i])s->rf_lamps[UI_RF_BLE][i]|=m->lamps[i]&R2_RF_NEW_PACKET;

 return true;
}

#ifdef R2_LORA
#ifdef R2_LORA_DUAL_PROFILE
static const char *lora_rx_status(const struct r2_ui_model *m,uint64_t now,bool fresh){
 const struct r2_lora_view *v=&m->lora;
 if(!fresh)return "STATUS STALE";
 if(!v->active&&!v->fault&&v->requested)return "INHIBITED";
 unsigned phase=lora_sync_phase(m,now);
 if(v->display_acquiring&&!v->observer_available&&lora_current(m,now))return v->lr_fine?"TRACKING":"COARSE";
 if(phase==UI_LORA_SYNC_GAP&&v->observer_available)return "HOLD / EST";
 if(phase!=UI_LORA_SYNC_TRAIN)return lora_sync_text(phase);
 return v->quality_known&&v->time_valid?"MATCHED TIME":v->observer_available?"ACQ / EST":"TRAINING";
}
#endif
static bool lora_tx_page(uint8_t *fb,const struct r2_lora_view *v,bool fresh,bool locked){
 char text[24];const char *value;
   bool current=fresh;
   bool source_ready=current&&v->time_valid;
   const char *state=!current?"STATUS STALE":v->fault||v->tx_wait_reason==R2_LORA_TX_FAULT?"RADIO FAULT":
    !v->requested?"DISABLED":v->tx_wait_reason==R2_LORA_TX_PROFILE?"GM ONLY":
    v->tx_wait_reason==R2_LORA_TX_BLOCKED?"TX BLOCKED":!source_ready?"WAIT SOURCE":
    v->tx_restart_ms?"RESTART WAIT":v->tx_wait_reason==R2_LORA_TX_CAP?"AIRTIME LIMIT":
    !v->active?"STARTING":locked?"TRAIN ACTIVE":"WAIT PAIR";
   R2_UI_BOOL_CALL(row_label4(fb,44,state,current&&(v->fault||v->tx_wait_reason==R2_LORA_TX_FAULT)?C_RED:
    current&&v->requested&&source_ready&&!v->tx_restart_ms&&!v->tx_wait_reason&&locked?C_GREEN:C_AMBER));
   const char *source=v->kind==RC8_SELECTED_BLE?"BLE":v->kind==RC8_OWN_GM?"GM":"NONE";
   R2_UI_BOOL_CALL(snprintf(text,sizeof text,"SOURCE %s",current?source:"--"));
   R2_UI_BOOL_CALL(row_label4(fb,60,text,source_ready?C_CYAN:C_DIM));
   value=text;
   if(current&&v->tx_stats_valid)R2_UI_BOOL_CALL(snprintf(text,sizeof text,"PAIRS %u%s",v->tx_pairs>99999?99999:v->tx_pairs,v->tx_pairs>99999?"+":""));
   else value="PAIRS --";
   R2_UI_BOOL_CALL(row_label4(fb,78,value,C_WHITE));
   uint32_t age=v->age_ms; /* Worker-advanced age at this guarded UI sample. */
   value=text;
   if(!current||v->age_ms==UINT32_MAX)value=current?"NO PAIR YET":"LAST --";
   else if(age>=10000000)value="LAST >9999s";
   else R2_UI_BOOL_CALL(snprintf(text,sizeof text,"LAST %u.%us",(unsigned)(age/1000),(unsigned)(age%1000/100)));
   R2_UI_BOOL_CALL(row_label4(fb,90,value,C_DIM));
   value=text;
   if(current&&v->tx_restart_ms)R2_UI_BOOL_CALL(snprintf(text,sizeof text,"RETRY %us",(v->tx_restart_ms+999)/1000));
   else value="NO ACK MODE";
   R2_UI_BOOL_CALL(row_label4(fb,108,value,current&&v->tx_restart_ms?C_AMBER:C_DIM));
   value=text;
   if(current&&v->tx_stats_valid)R2_UI_BOOL_CALL(snprintf(text,sizeof text,"AIR/1H %u.%us",v->tx_airtime_ms/1000,v->tx_airtime_ms%1000/100));
   else value="AIR/1H --";
   R2_UI_BOOL_CALL(row_label4(fb,122,value,C_DIM));
   R2_UI_BOOL_CALL(row_label4(fb,136,"UTC UNQUAL",C_DIM));
   R2_UI_BOOL_CALL(row_label4(fb,150,"HOLD: MENU",C_AMBER));return true;
}
#endif

#ifdef R2_HT1
#include "ui_ht1.inc"
#elif defined(R2_TIMING_DIAGNOSTICS)
#include "ui_t096_system.inc"
#endif

#ifdef R2_LORA
static bool lora_signal_row(uint8_t *fb,const struct r2_lora_view *v,bool known)
{
 char value[24];
 if(known)R2_UI_BOOL_CALL(snprintf(value,sizeof value,"RSSI %ddBm",v->rssi_half_dbm/2));
 else R2_UI_BOOL_CALL(snprintf(value,sizeof value,"RSSI --"));
 return row_label4(fb,77,value,C_WHITE);
}
#endif

static bool render_full(uint8_t *fb,const struct r2_ui_model *m,const struct r2_ui_status *status,uint64_t now)
{
 ui_snapshot_t s;unsigned facts=0;const char *clock_zone=NULL;
 R2_UI_BOOL_CALL(render_snapshot(&s,m,status,now,false,NULL,NULL,&clock_zone,&facts));

#ifdef R2_UI_PARTIAL_JOBS
 ui_raster.drawing=true;
#endif
 if(!raster_boundary(R2_UI_RENDER_PIXELS))return false;
 bool fresh=(facts&1u)!=0,native_precision=(facts&2u)!=0,face_locked=(facts&4u)!=0;
#ifdef R2_HT1
 return ht1_render(fb,m,status,&s,now,clock_zone,fresh);
#endif
 R2_UI_BOOL_CALL(fill(fb,0,0,80,160,C_BG));
 if(status->menu.open){R2_UI_BOOL_CALL(menu_render(fb,m,status,now));return true;}
#ifdef R2_DC_PROFILE
 if(status->help){
  R2_UI_BOOL_CALL(row_label5(fb,10,"DC GNSS USB",C_WHITE));R2_UI_BOOL_CALL(row_label5(fb,35,"PRESS: PAGE",C_DIM));
  R2_UI_BOOL_CALL(row_label5(fb,60,"4 SEC: OFF",C_AMBER));R2_UI_BOOL_CALL(row_label5(fb,85,"FLASH ONLY",C_DIM));
  R2_UI_BOOL_CALL(row_label5(fb,110,"USB RMS IS",C_WHITE));R2_UI_BOOL_CALL(row_label5(fb,125,"SOF CADENCE",C_WHITE));
  R2_UI_BOOL_CALL(row_label5(fb,148,"PRESS:BACK",C_DIM));return true;
 }
 if(status->page!=0&&!status->screensaver){
  char value[24];R2_UI_BOOL_CALL(row_label4(fb,4,"DC GNSS USB",C_WHITE));
  if(status->page==3){
   R2_UI_BOOL_CALL(row_label4(fb,25,"UPTIME",C_DIM));R2_UI_OPTIONAL_CALL(r2_ui_uptime_text(value,now));R2_UI_BOOL_CALL(row_label4(fb,39,value,C_WHITE));
   R2_UI_BOOL_CALL(row_label4(fb,60,"LAST RESET",C_DIM));R2_UI_BOOL_CALL(row_label4(fb,74,r2_ui_reset_text(m->reset_kind),C_WHITE));
   if(m->temperature_valid)R2_UI_BOOL_CALL(snprintf(value,sizeof value,"DIE %d C",m->temperature_qc/4));else R2_UI_BOOL_CALL(snprintf(value,sizeof value,"DIE --"));
   R2_UI_BOOL_CALL(row_label4(fb,97,value,C_DIM));R2_UI_BOOL_CALL(row_label4(fb,119,"BLE OFF",C_DIM));
   R2_UI_BOOL_CALL(row_label4(fb,136,"FLASH ONLY",C_DIM));R2_UI_BOOL_CALL(row_label4(fb,151,"4 SEC: OFF",C_DIM));return true;
  }
  R2_UI_BOOL_CALL(row_label4(fb,24,fresh&&m->clock.fix_active?"GPS FIX":"GPS WAIT",C_DIM));
  R2_UI_BOOL_CALL(row_label4(fb,40,gps_pps_live(m,fresh)?"PPS LIVE":"PPS WAIT",C_DIM));
  R2_UI_BOOL_CALL(snprintf(value,sizeof value,"SV USED %u",fresh?m->clock.sats_used:0));R2_UI_BOOL_CALL(row_label4(fb,56,value,C_WHITE));
  if(status->page==2){
   dc_age(value,fresh?age_ms(m->clock.gps_age_us):UINT32_MAX);R2_UI_BOOL_CALL(row_label4(fb,77,"RMC AGE",C_DIM));R2_UI_BOOL_CALL(row_label4(fb,91,value,C_WHITE));
   dc_age(value,fresh?age_ms(m->clock.pps_age_us):UINT32_MAX);R2_UI_BOOL_CALL(row_label4(fb,111,"PPS AGE",C_DIM));R2_UI_BOOL_CALL(row_label4(fb,125,value,C_WHITE));
   R2_UI_BOOL_CALL(row_label4(fb,149,"UTC ACC --",C_DIM));return true;
  }
  R2_UI_BOOL_CALL(row_label4(fb,76,m->scope_active&&fresh?"USB SOURCE":"SOURCE WAIT",C_DIM));
  R2_UI_BOOL_CALL(row_label4(fb,92,"USB RMS",C_DIM));R2_UI_BOOL_CALL(row_label4(fb,106,s.native_rms,s.native_rms_valid?C_CYAN:C_DIM));
  R2_UI_BOOL_CALL(snprintf(value,sizeof value,"N %u",fresh?m->precision.samples:0));R2_UI_BOOL_CALL(row_label4(fb,123,value,C_DIM));
  R2_UI_BOOL_CALL(row_label4(fb,138,"HOPS 0",C_DIM));R2_UI_BOOL_CALL(row_label4(fb,151,"UTC ACC --",C_DIM));return true;
 }
#endif
 if(status->screensaver&&r2_ui_saver_allowed(m,now)){
  /* Existing Casio materials/geometry, rigidly translated as one assembly.
   * 13px source strip +2px gap +62px dial +2px gap +13px identity.
   * No digital/dashboard panels are drawn in the saver. */
  int top=(int)r2_ui_saver_top(status->screensaver_position);
  R2_UI_BOOL_CALL(fill(fb,0,0,80,160,UI_COLOR(BLACK)));
  R2_UI_BOOL_CALL(watch_panel(fb,top,13));
  R2_UI_BOOL_CALL(row_label8(fb,top+3,clock_zone?clock_zone:"UTC",C_DIM));
 R2_UI_BOOL_CALL(label(fb,36,top+3,
#ifdef R2_LORA
    r2_ui_lora_primary(m,now)&&lora_current(m,now)?(m->lora.display_acquiring?"ACQ":m->lora.display_held?"HOLD":"LOR"):
#endif
    s.native_ble_time?ble_source_label(s.native_time_relay_hops):"PPS",1,
#ifdef R2_LORA
    r2_ui_lora_primary(m,now)&&(m->lora.display_held||m->lora.display_acquiring)?C_AMBER:
#endif
    C_GREEN));
  R2_UI_BOOL_CALL(draw_pulse_at(fb,s.pulse_indicator,66,(unsigned)(top+2)));
  R2_UI_BOOL_CALL(watch_panel(fb,top+15,62));
  if(s.native_lora_source&&s.native_lora_acquiring)R2_UI_BOOL_CALL(lora_sync_panel(fb,&s,top+15));
  else R2_UI_BOOL_CALL(analog_clock(fb,&s,top+44));
  R2_UI_BOOL_CALL(role_header_at(fb,&s,top+79));return true;
 }
#ifdef R2_LORA
 if(status->page==R2_UI_LORA_PAGE){
  const struct r2_lora_view *v=&m->lora;char text[24];
  R2_UI_BOOL_CALL(watch_panel(fb,1,13));
#if defined(R2_LORA_PASSIVE_FAST)||defined(R2_LORA_PASSIVE_SLOW)
#ifdef R2_LORA_DUAL_PROFILE
  R2_UI_BOOL_CALL(snprintf(text,sizeof text,"LoRa %s",lora_role(m,fresh)));
  R2_UI_BOOL_CALL(row_label8(fb,4,text,C_WHITE));
#else
  R2_UI_BOOL_CALL(row_label4(fb,4,"LoRa TIMING",C_WHITE));
#endif
#else
  R2_UI_BOOL_CALL(label(fb,v->transmitter?13:4,4,v->transmitter?"LoRa RC8":"LoRa RTT EST",1,C_WHITE));
#endif
  R2_UI_BOOL_CALL(snprintf(text,sizeof text,"%s %s",v->transmitter?"TX":"RX",v->requested?"ON":"OFF"));
  R2_UI_BOOL_CALL(label(fb,5,22,text,2,v->requested?C_CYAN:C_DIM));
  if(v->transmitter)return lora_tx_page(fb,v,fresh,s.lora_locked);
#ifdef R2_LORA_DUAL_PROFILE
  const char *state=lora_rx_status(m,now,fresh);
#else
  const char *state=v->fault?"RADIO FAULT":!v->requested?"DISABLED":!v->active?"INHIBITED":v->metadata_cached&&v->observer_available?(v->rx_age_ms>=lora_gap_ms()?"HOLD / EST":!v->context_known?"META STALE":!v->quality_known?"ACQ / EST":"MATCHED TIME"):v->coord_follow?"COORD FOLLOW":v->state==RC8_AVAILABLE?"MATCHED TIME":v->state==RC8_EXPIRED?(v->display_acquiring?"UTC ESTIMATE":v->display_held?"DISPLAY HOLD":"HOLD EXPIRED"):"WAIT PACKETS";
#endif
  R2_UI_BOOL_CALL(row_label4(fb,44,state,C_WHITE));
  int64_t observed_utc=0;bool observer_clock=lora_observer_current(m,now)&&lora_at(m,now,v->display_until_us,&observed_utc);
  if(observer_clock||(v->requested&&v->active&&v->utc_us&&v->until_us>now*1000)){
   uint64_t sec=observer_clock?(uint64_t)observed_utc/1000000:(v->utc_us+(now*1000>=v->sampled_us?now*1000-v->sampled_us:0))/1000000;
   R2_UI_BOOL_CALL(snprintf(text,sizeof text,"%02u:%02u:%02u",(unsigned)(sec/3600%24),(unsigned)(sec/60%60),(unsigned)(sec%60)));
  }else R2_UI_BOOL_CALL(snprintf(text,sizeof text,"--:--:--"));
  R2_UI_BOOL_CALL(row_label4(fb,58,text,C_WHITE));
#ifndef R2_LORA_DUAL_PROFILE
  const char *source=v->kind==RC8_SELECTED_BLE?"BLE":v->kind==RC8_OWN_GM?"GM":"NONE";
#endif
  {
   bool measured=lora_rms_current(m,now);
#ifdef R2_LORA_DUAL_PROFILE
   measured=measured&&v->metadata_cached;
   R2_UI_BOOL_CALL(row_label4(fb,74,"EST RMS",C_DIM));
   R2_UI_OPTIONAL_CALL(shadow_value(text,lora_metric_ns(v),measured));
   R2_UI_BOOL_CALL(row_label4(fb,86,text,measured?C_CYAN:C_DIM));
#else
   uint32_t metric=lora_metric_ns(v);
   if(measured){
    if(metric<1000)R2_UI_BOOL_CALL(snprintf(text,sizeof text,"RMS %uns",metric));
    else if(metric<1000000)R2_UI_BOOL_CALL(snprintf(text,sizeof text,"RMS %u.%uus",metric/1000,metric%1000/100));
    else R2_UI_BOOL_CALL(snprintf(text,sizeof text,"RMS %u.%ums",metric/1000000,metric%1000000/100000));
   }else R2_UI_BOOL_CALL(snprintf(text,sizeof text,"%s",v->observer_available?"NEXT PAIR":v->state==RC8_AVAILABLE&&v->requested&&v->active&&!v->fault?"COLLECTING":"NO TIMING"));
   R2_UI_BOOL_CALL(row_label4(fb,74,text,measured?C_GREEN:C_AMBER));
   if(v->metadata_cached&&measured)R2_UI_BOOL_CALL(snprintf(text,sizeof text,"N%u ERR%us",v->link_samples>99?99:v->link_samples,v->prediction_age_ms/1000>9999?9999:v->prediction_age_ms/1000));
   else if(measured)R2_UI_BOOL_CALL(snprintf(text,sizeof text,"N%u A%u.%us",v->link_samples,v->age_ms/1000,v->age_ms%1000/100));
   else R2_UI_BOOL_CALL(snprintf(text,sizeof text,"LINK RMS"));
   R2_UI_BOOL_CALL(row_label4(fb,86,text,C_DIM));
#endif
  }
#ifdef R2_LORA_DUAL_PROFILE
  const char *mod,*bw;
  lora_radio_rows(v,fresh,text,&mod,&bw);
  R2_UI_BOOL_CALL(row_label4(fb,100,text,C_CYAN));
  R2_UI_BOOL_CALL(row_label4(fb,112,mod,C_WHITE));
  R2_UI_BOOL_CALL(row_label4(fb,124,bw,C_WHITE));
#else
  if(v->parent_tag)R2_UI_BOOL_CALL(snprintf(text,sizeof text,"R%04X P%04X",v->root_tag,v->parent_tag));else R2_UI_BOOL_CALL(snprintf(text,sizeof text,"R%04X P----",v->root_tag));R2_UI_BOOL_CALL(row_label4(fb,100,text,C_DIM));
  if(v->parent_quality)R2_UI_BOOL_CALL(snprintf(text,sizeof text,"%s C%uA%u",source,v->parent_class,v->parent_accuracy));
  else R2_UI_BOOL_CALL(snprintf(text,sizeof text,"%s META %s",source,v->context_known?"OK":v->metadata_cached?"OLD":"?"));
  R2_UI_BOOL_CALL(row_label4(fb,112,text,C_WHITE));
#endif
  {
#if defined(R2_LORA_PASSIVE_FAST)||defined(R2_LORA_PASSIVE_SLOW)
#ifndef R2_LORA_DUAL_PROFILE
   R2_UI_BOOL_CALL(row_label4(fb,124,"PASSIVE RX",C_DIM));
#endif
   R2_UI_BOOL_CALL(row_label4(fb,136,"UTC UNQUAL",C_DIM));
#else
   uint32_t tof;bool estimated=r2_ui_lora_tof_ns(m,now,&tof);
   bool learning=!estimated&&v->rtt_base_count<2&&v->choice==RC8_SELECT_LORA&&lora_input_current(m,now);
   if(estimated)R2_UI_OPTIONAL_CALL(lora_tof_text(text,"ToF",tof?'+':'<',tof?tof:v->rtt_value_ns));
   else if(learning)R2_UI_BOOL_CALL(snprintf(text,sizeof text,"ToF BASE %u/2",v->rtt_base_count));
   else R2_UI_BOOL_CALL(snprintf(text,sizeof text,"ToF --"));
   uint16_t color=estimated?(tof?C_CYAN:C_WHITE):learning?C_AMBER:C_DIM;
   R2_UI_BOOL_CALL(row_label4(fb,124,text,color));
   if(estimated)R2_UI_OPTIONAL_CALL(lora_tof_text(text,"RTT",tof?'+':'<',(uint64_t)(tof?tof:v->rtt_value_ns)*2));
   else if(learning)R2_UI_BOOL_CALL(snprintf(text,sizeof text,"RTT BASE %u/2",v->rtt_base_count));
   else R2_UI_BOOL_CALL(snprintf(text,sizeof text,"RTT --"));
   R2_UI_BOOL_CALL(row_label4(fb,136,text,color));
#endif
  }
  R2_UI_BOOL_CALL(row_label4(fb,150,"HOLD: MENU",C_AMBER));return true;
 }
#endif
 if(status->page==R2_UI_SHADOW_PAGE&&!status->help){
  const struct r2_shadow_session_view *v=&status->shadow;char text[24];
  R2_UI_BOOL_CALL(watch_panel(fb,1,13));R2_UI_BOOL_CALL(label(fb,10,4,"SHADOW PPS",1,C_WHITE));
  const char *state=v->state==R2_SHADOW_GM?"GM: NO TEST":v->state==R2_SHADOW_DWELL?"START IN 1S":v->state==R2_SHADOW_WAIT_PPS?"WAIT PPS":v->state==R2_SHADOW_WAIT_MAP?"WAIT MAP":v->state==R2_SHADOW_SETTLING?"SETTLING 10S":v->state==R2_SHADOW_RUNNING?"MEASURING":v->state==R2_SHADOW_FULL?"SESSION FULL":"READY";
  R2_UI_BOOL_CALL(row_label4(fb,20,state,v->state==R2_SHADOW_RUNNING?C_GREEN:C_AMBER));
  uint64_t secs=v->elapsed_ms/1000;
  if(secs<360000)R2_UI_BOOL_CALL(snprintf(text,sizeof text,"TIME %02u:%02u",(unsigned)(secs/60),(unsigned)(secs%60)));else R2_UI_BOOL_CALL(snprintf(text,sizeof text,"TIME >99H"));
  R2_UI_BOOL_CALL(row_label4(fb,32,text,C_WHITE));
  R2_UI_BOOL_CALL(row_label4(fb,47,"MEAN",C_DIM));
  R2_UI_OPTIONAL_CALL(shadow_mean(text,v,v->valid));
  R2_UI_BOOL_CALL(row_label4(fb,58,text,v->valid?C_CYAN:C_WHITE));
  const unsigned y[3]={72,97,122};const uint32_t values[3]={v->p95_ns,v->p99_ns,v->max_ns};const char *names[3]={"P95 ABS","P99 ABS","MAX ABS"};
  for(unsigned i=0;i<3;i++){char magnitude[16];const char *name=v->approximate&&i<2?(i?"P99 APX":"P95 APX"):names[i];R2_UI_BOOL_CALL(row_label4(fb,y[i],name,C_DIM));R2_UI_OPTIONAL_CALL(shadow_value(magnitude,values[i],v->valid));R2_UI_BOOL_CALL(row_label4(fb,y[i]+11,magnitude,v->valid?C_CYAN:C_WHITE));}
  if(v->state==R2_SHADOW_SETTLING)R2_UI_BOOL_CALL(snprintf(text,sizeof text,"WAIT %us W%u",v->settling_ms>=10000?0:10-v->settling_ms/1000,v->warmup));
  else if(v->samples<100000&&v->skipped<100)R2_UI_BOOL_CALL(snprintf(text,sizeof text,"N%u S%u",v->samples,v->skipped));else R2_UI_BOOL_CALL(snprintf(text,sizeof text,"N %u",v->samples));
  R2_UI_BOOL_CALL(row_label4(fb,150,text,C_DIM));return true;
 }
 if(status->help){
  if(status->page==1){R2_UI_BOOL_CALL(rf_live(fb,&s));return true;}
  R2_UI_BOOL_CALL(watch_panel(fb,1,13));R2_UI_BOOL_CALL(row_label7(fb,4,"CLOCK KEY",C_WHITE));
  R2_UI_BOOL_CALL(row_label5(fb,24,"PRESS: NEXT",C_WHITE));R2_UI_BOOL_CALL(row_label5(fb,40,"HOLD: MENU",C_WHITE));
  R2_UI_BOOL_CALL(row_label5(fb,56,"MENU: OFF",C_AMBER));R2_UI_BOOL_CALL(row_label5(fb,79,"DIAL NEEDS",C_DIM));
  R2_UI_BOOL_CALL(row_label5(fb,93,"VALID TIME",C_WHITE));R2_UI_BOOL_CALL(row_label5(fb,107,"GM BLE LoRa",C_WHITE));
  R2_UI_BOOL_CALL(row_label5(fb,131,"GM/RC: MODE",C_DIM));R2_UI_BOOL_CALL(row_label5(fb,148,"PRESS:BACK",C_DIM));return true;
 }
 if(status->page==0){R2_UI_BOOL_CALL(front_clock(fb,&s,clock_zone));

#ifdef R2_PC_PROFILE
  R2_UI_BOOL_CALL(fill(fb,0,0,80,15,C_BG));R2_UI_BOOL_CALL(label(fb,10,4,"PC AWAKE",1,C_AMBER));
#endif
  if(m->profile_supported&&now<status->profile_flash_until&&((now/400)%2)==0){
   R2_UI_BOOL_CALL(fill(fb,0,0,80,15,C_BG));R2_UI_BOOL_CALL(label(fb,status->profile_target_rc?1:10,4,status->profile_target_rc?"RELAY PROFILE":"GM PROFILE",1,C_AMBER));
  }
  return true;}
 if(status->page==1){R2_UI_BOOL_CALL(rf_live(fb,&s));return true;}
 if(status->page==2){
#ifdef R2_LORA
  if(m->profile_rc&&r2_ui_lora_primary(m,now)){
   char value[24];bool live=lora_current(m,now),fit=lora_rms_current(m,now);
   R2_UI_BOOL_CALL(watch_panel(fb,1,13));R2_UI_BOOL_CALL(label(fb,10,4,"LOR TIMING",1,C_WHITE));
   if(m->lora.metadata_cached){
    const struct r2_lora_view *v=&m->lora;
    R2_UI_BOOL_CALL(row_label4(fb,20,v->fault?"RADIO FAULT":!live?"LORA SYNC":v->rx_age_ms>=lora_gap_ms()?"HOLD / EST":!v->context_known?"META STALE":v->quality_known?"TRACK / REL":"ACQ / EST",v->fault?C_RED:C_AMBER));
    R2_UI_BOOL_CALL(row_label4(fb,33,R2_LORA_RMS_LABEL,C_DIM));
    if(live&&!v->prediction_n)R2_UI_BOOL_CALL(snprintf(value,sizeof value,"NEXT PAIR"));else R2_UI_OPTIONAL_CALL(shadow_value(value,lora_metric_ns(v),fit));
    R2_UI_BOOL_CALL(row_label4(fb,47,value,fit?C_CYAN:C_AMBER));
    R2_UI_BOOL_CALL(snprintf(value,sizeof value,"N%u SPAN%us",v->link_samples>99?99:v->link_samples,lora_fit_seconds(v)));R2_UI_BOOL_CALL(row_label4(fb,61,value,C_DIM));
    R2_UI_BOOL_CALL(lora_signal_row(fb,&m->lora,s.native_rx_known));
    if(v->rx_age_ms==UINT32_MAX)R2_UI_BOOL_CALL(snprintf(value,sizeof value,"PAIR WAIT"));else R2_UI_BOOL_CALL(snprintf(value,sizeof value,"PAIR %us",v->rx_age_ms/1000>9999?9999:v->rx_age_ms/1000));R2_UI_BOOL_CALL(row_label4(fb,91,value,C_DIM));
    if(v->prediction_age_ms==UINT32_MAX)R2_UI_BOOL_CALL(snprintf(value,sizeof value,"ERR UNKNOWN"));else R2_UI_BOOL_CALL(snprintf(value,sizeof value,"ERR AGE%us",v->prediction_age_ms/1000>9999?9999:v->prediction_age_ms/1000));R2_UI_BOOL_CALL(row_label4(fb,106,value,C_DIM));
    R2_UI_BOOL_CALL(row_label4(fb,121,v->context_known?"META LIVE":"META CACHED",C_DIM));R2_UI_BOOL_CALL(row_label4(fb,136,"UTC/RF --",C_DIM));
    R2_UI_BOOL_CALL(row_label4(fb,150,m->profile_rc?"RC MODE":"GM MODE",C_DIM));return true;
   }
   bool syncing=!fit&&!m->lora.display_held;unsigned phase=lora_sync_phase(m,now);
   R2_UI_BOOL_CALL(row_label4(fb,20,m->lora.fault?"RADIO FAULT":syncing?"LORA SYNC":live?(m->lora.display_held?"DISPLAY HOLD":"RECEIVING"):"WAIT PACKETS",m->lora.fault?C_RED:fit?C_GREEN:C_AMBER));
   R2_UI_BOOL_CALL(row_label4(fb,33,syncing?lora_sync_text(phase):"FIT RMS",C_DIM));
   if(syncing)R2_UI_OPTIONAL_CALL(lora_sync_progress(value,&m->lora));else R2_UI_OPTIONAL_CALL(shadow_value(value,lora_metric_ns(&m->lora),fit));
   R2_UI_BOOL_CALL(row_label4(fb,47,value,fit?C_CYAN:C_AMBER));
   R2_UI_BOOL_CALL(snprintf(value,sizeof value,"%u PAIRS",m->lora.context_known?m->lora.link_samples:0));R2_UI_BOOL_CALL(row_label4(fb,61,value,C_DIM));
   R2_UI_BOOL_CALL(lora_signal_row(fb,&m->lora,s.native_rx_known));
   if(!m->lora.context_known||m->lora.rx_age_ms==UINT32_MAX)R2_UI_BOOL_CALL(snprintf(value,sizeof value,"PAIR WAIT"));
   else R2_UI_BOOL_CALL(snprintf(value,sizeof value,"PAIR %u.%us",m->lora.rx_age_ms/1000,m->lora.rx_age_ms%1000/100));
   R2_UI_BOOL_CALL(row_label4(fb,91,value,C_DIM));
   R2_UI_BOOL_CALL(row_label4(fb,106,local_pps_current(m,now)?"PPS LIVE":"PPS WAIT",local_pps_current(m,now)?C_GREEN:C_DIM));
   R2_UI_BOOL_CALL(row_label4(fb,121,"UTC ACC --",C_DIM));R2_UI_BOOL_CALL(row_label4(fb,136,m->profile_rc?"RC MODE":"GM MODE",C_DIM));
   R2_UI_BOOL_CALL(row_label4(fb,150,"RELATIVE FIT",C_DIM));return true;
  }
#endif
  bool gm=m->role==R2_UI_GM;
  bool active=active_gm_current(m,now);
  bool authorized=fresh&&m->scope_active&&m->precision.authorized;
  const char *state=gm?(fresh&&m->gm_source_fresh&&m->pps_precision.rate_valid?"PPS TRACK":"SOURCE WAIT"):
   native_precision?ble_servo_state(m,now):r2_ui_servo_state(m,now);
  char value[24];
  R2_UI_BOOL_CALL(watch_panel(fb,1,13));R2_UI_BOOL_CALL(label(fb,13,4,m->boundary_clock?"RC TIMING":"PRECISION",1,C_WHITE));
  if(!fresh||!m->scope_active)R2_UI_BOOL_CALL(snprintf(value,sizeof(value),"NO TIMING"));
  else if(active)R2_UI_BOOL_CALL(snprintf(value,sizeof(value),"GRANDMASTER"));
  else if(gm)R2_UI_BOOL_CALL(snprintf(value,sizeof(value),"GPS GM"));
  else if(m->time_relay_hops)R2_UI_BOOL_CALL(snprintf(value,sizeof(value),"BLE RC%u",m->time_relay_hops));
  else R2_UI_BOOL_CALL(snprintf(value,sizeof(value),"BLE GM"));
  bool strict_gm=false;
#if defined(R2_GM7_NATIVE)
  strict_gm=m->gm7_owner;
#endif
  bool locked=!gm&&authorized&&m->precision.map_valid&&(m->precision.locked||(!strict_gm&&(face_locked||s.native_hot_standby)));
  R2_UI_BOOL_CALL(row_label4(fb,20,value,active||locked||(gm&&fresh&&m->gm_source_fresh)?C_GREEN:C_AMBER));
  if(locked&&!m->boundary_clock){R2_UI_BOOL_CALL(pair_lock(fb,4,32,C_GREEN));R2_UI_BOOL_CALL(label(fb,17,33,"SoftPLL",1,C_GREEN));}
  else R2_UI_BOOL_CALL(row_label4(fb,33,state,m->boundary_clock?(r2_ui_analog(m,now)&&!m->rc_source_held?C_GREEN:C_AMBER):(gm&&fresh&&m->gm_source_fresh&&m->pps_precision.rate_valid?C_GREEN:C_AMBER)));
  if(m->profile_rc){
   const struct r2_shadow_session_view *v=&status->shadow;
   bool stream=authorized&&m->ble_active&&r2_ui_ble_current(m,now)&&m->precision.map_valid&&m->precision.rms_valid&&m->precision.rms_ns!=UINT32_MAX;
   bool valid=fresh&&local_pps_current(m,now)&&m->clock.fix_active&&m->precision.map_valid&&v->active&&v->valid;
   R2_UI_BOOL_CALL(row_label4(fb,50,"BLE RMS",C_DIM));R2_UI_OPTIONAL_CALL(shadow_value(value,m->precision.rms_ns,stream));R2_UI_BOOL_CALL(row_label4(fb,64,value,stream?C_CYAN:C_DIM));
   R2_UI_BOOL_CALL(row_label4(fb,80,"SHD PPS MEAN",C_DIM));R2_UI_OPTIONAL_CALL(shadow_mean(value,v,valid));R2_UI_BOOL_CALL(row_label4(fb,92,value,valid?C_CYAN:C_DIM));
   if(valid){char rms[16];R2_UI_OPTIONAL_CALL(shadow_value(rms,v->rms_ns,true));R2_UI_BOOL_CALL(snprintf(value,sizeof value,"S-RMS %s",rms));}
   else if(!local_pps_current(m,now))R2_UI_BOOL_CALL(snprintf(value,sizeof value,"WAIT PPS"));
   else if(!m->clock.fix_active)R2_UI_BOOL_CALL(snprintf(value,sizeof value,"WAIT GPS FIX"));
   else if(!fresh||!m->precision.map_valid)R2_UI_BOOL_CALL(snprintf(value,sizeof value,"WAIT BLE MAP"));
   else if(v->state==R2_SHADOW_SETTLING)R2_UI_BOOL_CALL(snprintf(value,sizeof value,"SETTLE %us",v->settling_ms>=10000?0:10-v->settling_ms/1000));
   else R2_UI_BOOL_CALL(snprintf(value,sizeof value,"STARTING"));
   R2_UI_BOOL_CALL(row_label4(fb,104,value,C_DIM));
   R2_UI_BOOL_CALL(snprintf(value,sizeof value,"%s SV%u",!fresh?"GPS --":m->clock.fix_active?"GPS FIX":"GPS WAIT",fresh?m->clock.sats_used:0));R2_UI_BOOL_CALL(row_label4(fb,116,value,fresh&&m->clock.fix_active?C_GREEN:C_AMBER));
   R2_UI_OPTIONAL_CALL(hold_text(value,"PPS",local_pps_current(m,now)?status->holds.pps_since:0,now));R2_UI_BOOL_CALL(row_label4(fb,128,value,C_DIM));
   R2_UI_BOOL_CALL(row_label4(fb,140,"RC MODE",C_DIM));return true;
  }
  bool ble_rms=!gm&&authorized&&m->ble_active&&r2_ui_ble_current(m,now)&&
    m->precision.map_valid&&m->precision.rms_valid&&m->precision.rms_ns!=UINT32_MAX;
  bool beat=gm&&authorized&&m->ble_active&&m->gm_source_fresh&&m->precision.rms_valid&&m->precision.rms_ns!=UINT32_MAX;
  if(gm){R2_UI_BOOL_CALL(bluetooth_badge_at(fb,4,49,beat));R2_UI_BOOL_CALL(label(fb,19,51,"BEAT RMS",1,C_DIM));}
  else R2_UI_BOOL_CALL(row_label4(fb,51,"BLE RMS",C_DIM));
  R2_UI_OPTIONAL_CALL(shadow_value(value,m->precision.rms_ns,gm?beat:ble_rms));
  R2_UI_BOOL_CALL(row_label4(fb,64,value,(gm?beat:ble_rms)?C_CYAN:C_DIM));
  R2_UI_BOOL_CALL(row_label4(fb,83,!fresh?"GPS --":m->clock.fix_active?"GPS FIX":"GPS NO FIX",fresh&&m->clock.fix_active?C_GREEN:C_AMBER));
  R2_UI_BOOL_CALL(snprintf(value,sizeof(value),"SV USED %u",fresh?m->clock.sats_used:0));R2_UI_BOOL_CALL(row_label4(fb,96,value,C_WHITE));
  bool pps=local_pps_current(m,now);
  R2_UI_OPTIONAL_CALL(hold_text(value,"PPS",pps?status->holds.pps_since:0,now));R2_UI_BOOL_CALL(row_label4(fb,109,value,pps?C_GREEN:C_AMBER));
  if(active)R2_UI_OPTIONAL_CALL(hold_text(value,"ACTIVE",status->holds.active_since,now));
  else if(hot_current(m,now))R2_UI_OPTIONAL_CALL(hold_text(value,"HOT",status->holds.hot_since,now));
  else R2_UI_BOOL_CALL(snprintf(value,sizeof value,"%s",hot_title(m,fresh,s.native_hot_standby)));
  if(active)R2_UI_BOOL_CALL(active_hold_label(fb,128,value));else R2_UI_BOOL_CALL(row_label4(fb,128,value,s.native_hot_standby?C_GREEN:m->gm_cold?C_CYAN:C_AMBER));
  const char *why=hot_reason(m,fresh,s.native_hot_standby);
  if(!strcmp(why,"SOURCE DWELL"))R2_UI_BOOL_CALL(snprintf(value,sizeof(value),"DWELL %us",(m->admission_ms+999)/1000));
  else R2_UI_BOOL_CALL(snprintf(value,sizeof(value),"%s",why));
  R2_UI_BOOL_CALL(row_label4(fb,141,value,C_DIM));return true;
 }
#if defined(R2_TIMING_DIAGNOSTICS) && !defined(R2_HT1)
 return t096_system(fb,m,&s,now);
#else
 R2_UI_BOOL_CALL(watch_panel(fb,1,13));R2_UI_BOOL_CALL(row_label7(fb,4,"SYSTEM",C_WHITE));
 char text[16];R2_UI_BOOL_CALL(row_label5(fb,23,"UPTIME",C_DIM));
 R2_UI_OPTIONAL_CALL(r2_ui_uptime_text(text,now));R2_UI_BOOL_CALL(row_label5(fb,35,text,C_WHITE));
 R2_UI_BOOL_CALL(row_label5(fb,51,"LAST RESET",C_DIM));
 R2_UI_BOOL_CALL(row_label5(fb,63,r2_ui_reset_text(m->reset_kind),C_WHITE));
 R2_UI_BOOL_CALL(snprintf(text,sizeof(text),"SAT %u",fresh?m->clock.sats_used:0));R2_UI_BOOL_CALL(row_label5(fb,82,text,C_WHITE));
 R2_UI_BOOL_CALL(snprintf(text,sizeof(text),"RX %u",m->rx));R2_UI_BOOL_CALL(row_label5(fb,94,text,C_WHITE));
 R2_UI_BOOL_CALL(snprintf(text,sizeof(text),"AUTH %u",m->authenticated));R2_UI_BOOL_CALL(row_label5(fb,106,text,C_WHITE));
 R2_UI_BOOL_CALL(snprintf(text,sizeof(text),"DROP %u",m->queue_drops));R2_UI_BOOL_CALL(row_label5(fb,118,text,C_WHITE));
 R2_UI_BOOL_CALL(row_label5(fb,134,m->ble_active?"BLE RUNNING":"BLE STOPPED",C_CYAN));
 R2_UI_BOOL_CALL(row_label5(fb,149,"HOLD: MENU",C_DIM));

 return true;
#endif
}

bool r2_ui_local_pulse(const struct r2_ui_model *m,uint64_t now){
 return now>=m->sampled_ms&&now-m->sampled_ms<=2500&&
#ifdef R2_HT1
  /* The lamp witnesses a local GNSS edge with a current fix, independent of
   * which transport is supplying the watch time. */
  (m->clock.fix_active||m->clock.state==R2_TIME_PPS_HOLD)&&!m->clock.input_error&&
#else
  (!m->ble_time_selected||r2_ui_ble_current(m,now))&&
#endif
  m->clock.pps_present&&
  m->clock.pps_age_us>=0&&m->clock.pps_age_us<250000&&now-m->sampled_ms<250&&
  (uint64_t)m->clock.pps_age_us+(now-m->sampled_ms)*1000<250000;
}
void r2_ui_zone_cache_update(struct r2_ui_zone_cache *c,const struct r2_ui_model *m,uint64_t now){
#ifdef R2_TZ_WIRE
 int64_t utc=0;bool coarse;if(!r2_ui_display_time(m,now,&utc,&coarse)||utc<0)return;
 *c=(struct r2_ui_zone_cache){0};
 c->zone=r2_ui_display_zone(m,now,utc,&c->flags);
 if(!(c->flags&R2_UI_TZ_LOCAL_VALID))return;
 c->until_us=UINT64_MAX;
#ifdef R2_TZ_AUTO
 if(c->flags&R2_UI_TZ_CALENDAR){
  if(!r2_tz_db_offset_span(c->zone.id,(uint64_t)utc,&c->zone.offset_min,&c->first_us,&c->until_us))
   c->until_us=0;
 }
#endif
#else
 *c=(struct r2_ui_zone_cache){0};(void)m;(void)now;
#endif
}
#ifdef R2_TZ_WIRE
static const char *tile_zone(const struct r2_ui_zone_cache *c,const struct r2_ui_model *m,
 uint64_t now,int64_t utc,int64_t *shown){
 *shown=utc;
#ifdef R2_TZ_WIRE
 if(now<m->sampled_ms||now-m->sampled_ms>2500)return "UTC";
 uint8_t flags;struct r2_tz value=watch_zone_input(m,now,&flags);
#ifdef R2_HT1
 bool live=r2_tz_valid(value)&&flags!=R2_UI_TZ_LOCAL;
#endif
 if(!r2_tz_valid(value)&&r2_tz_valid(m->display_tz))value=m->display_tz;
 if(!c||utc<0||!r2_tz_valid(value)||value.id!=c->zone.id||
    !(c->flags&R2_UI_TZ_LOCAL_VALID)||(uint64_t)utc<c->first_us||
    (uint64_t)utc>=c->until_us||
    (!(c->flags&R2_UI_TZ_CALENDAR)&&value.offset_min!=c->zone.offset_min)||
    !r2_tz_local_us(c->zone,utc,shown)){
#ifdef R2_HT1
  if(m->profile_rc&&live&&r2_tz_local_us(value,utc,shown))return clock_zone_label(value);
#endif
  return "UTC";
 }
 return clock_zone_label(c->zone);
#else
 (void)c;(void)m;(void)now;return "UTC";
#endif
}
#endif
#ifdef R2_UI_PARTIAL_JOBS
static bool tile_draw(uint8_t *fb,const struct r2_ui_model *m,const struct r2_ui_status *status,
 uint64_t now,enum r2_ui_tile tile,const struct r2_ui_zone_cache *zone,struct r2_ui_tile_view *view){
 if(tile==R2_UI_TILE_CLEAR){*view=(struct r2_ui_tile_view){0};
  return !fb||fill(fb,ui_raster.x,ui_raster.y,ui_raster.w,ui_raster.h,C_BG);}
 ui_snapshot_t s={0};const char *z;
 R2_UI_BOOL_CALL(render_snapshot(&s,m,status,now,true,zone,view,&z,NULL));
 if(!fb)return true;
 if(tile==R2_UI_TILE_PPS){
#ifdef R2_HT1
  return draw_pulse_at(fb,s.pulse_indicator,ht1_pulse_x(status->screensaver,status->screensaver_position),
                       ht1_pulse_y(status->screensaver,status->screensaver_position));
#endif
  R2_UI_BOOL_CALL(draw_pulse_at(fb,s.pulse_indicator,66,
   status->screensaver?r2_ui_saver_top(status->screensaver_position)+2:19));return true;
 }
 if(tile==R2_UI_TILE_TIME){
  R2_UI_BOOL_CALL(fill(fb,0,16,80,32,C_BG));
  R2_UI_BOOL_CALL(front_clock_time(fb,&s,z));return true;
 }
 if(tile==R2_UI_TILE_LOSS){
  if(view->analog)return true;
#ifdef R2_HT1
  R2_UI_BOOL_CALL(fill(fb,0,0,CANVAS_W,CANVAS_H,C_BG));
  return ht1_watch_dial(fb,&s,status->screensaver?ht1_saver_x(status->screensaver_position):ht1_portrait?3:83,status->screensaver,true,false,status->screensaver_position);
#endif
  int top=status->screensaver?(int)r2_ui_saver_top(status->screensaver_position)+15:54;
  R2_UI_BOOL_CALL(fill(fb,0,0,80,160,C_BG));
  R2_UI_BOOL_CALL(watch_panel(fb,top,62));
  if(!view->analog){
   uint16_t color=s.state==CLOCK_NO_TIME?C_RED:C_AMBER;
   R2_UI_BOOL_CALL(fill(fb,5,top+1,70,57,C_PANEL));
   R2_UI_BOOL_CALL(fill(fb,5,top+1,2,57,color));
   const char *heading=s.native_lora_source?"LORA SYNC":native_clock_reason(&s);
   unsigned n=0;while(heading[n])++n;
   R2_UI_BOOL_CALL(label(fb,(80-(int)n*6)/2,top+8,heading,1,color));
  }
 }

 return true;
}
bool r2_ui_tile_render_rect(uint8_t *fb,const struct r2_ui_model *m,const struct r2_ui_status *s,
 uint64_t now,enum r2_ui_tile tile,const struct r2_ui_zone_cache *zone,struct r2_ui_tile_view *view,
 r2_ui_render_checkpoint_fn checkpoint,void *context,struct r2_ui_rect rect){
 if(ui_raster.active||!rect.w||!rect.h||rect.x+rect.w>CANVAS_W||rect.y+rect.h>CANVAS_H)return false;
 ui_raster.checkpoint=checkpoint;ui_raster.context=context;ui_raster.remaining=80;
 ui_raster.active=true;ui_raster.aborted=false;ui_raster.critical=true;ui_raster.drawing=false;ui_raster.x=0;ui_raster.y=0;ui_raster.w=0;ui_raster.h=0;
 ui_raster.x=rect.x;ui_raster.y=rect.y;ui_raster.w=rect.w;ui_raster.h=rect.h;
 bool complete=tile_draw(fb,m,s,now,tile,zone,view);
 ui_raster.active=false;ui_raster.aborted=false;ui_raster.critical=false;ui_raster.w=0;ui_raster.checkpoint=NULL;ui_raster.context=NULL;
 return complete;
}
bool r2_ui_tile_render(uint8_t *fb,const struct r2_ui_model *m,const struct r2_ui_status *s,
 uint64_t now,enum r2_ui_tile tile,const struct r2_ui_zone_cache *zone,struct r2_ui_tile_view *view,
 r2_ui_render_checkpoint_fn checkpoint,void *context){
 struct r2_ui_rect r={0,16,80,32};
 if(tile==R2_UI_TILE_PPS)r=(struct r2_ui_rect){66,s->screensaver?r2_ui_saver_top(s->screensaver_position)+2:19,9,9};
 else if(tile==R2_UI_TILE_LOSS)r=(struct r2_ui_rect){0,s->screensaver?r2_ui_saver_top(s->screensaver_position)+15:54,80,62};
#ifdef R2_HT1
 if(tile==R2_UI_TILE_PPS)r=(struct r2_ui_rect){ht1_pulse_x(s->screensaver,s->screensaver_position),
                                             ht1_pulse_y(s->screensaver,s->screensaver_position),9,9};
 else if(tile==R2_UI_TILE_LOSS)r=(struct r2_ui_rect){s->screensaver?ht1_saver_x(s->screensaver_position):ht1_portrait?3:83,
                                                   ht1_dial_top(s->screensaver,s->screensaver_position),74,HT1_DIAL_H};
#endif
 return r2_ui_tile_render_rect(fb,m,s,now,tile,zone,view,checkpoint,context,r);
}
bool r2_ui_render_try(uint8_t *fb,const struct r2_ui_model *m,
 const struct r2_ui_status *s,uint64_t now,r2_ui_render_checkpoint_fn checkpoint,
 void *context){
 if(ui_raster.active)return false;
 ui_raster.checkpoint=checkpoint;ui_raster.context=context;
 ui_raster.remaining=80;ui_raster.aborted=false;ui_raster.active=true;ui_raster.critical=false;ui_raster.drawing=false;ui_raster.w=0;
 bool complete=render_full(fb,m,s,now);
 ui_raster.active=false;ui_raster.aborted=false;ui_raster.checkpoint=NULL;ui_raster.context=NULL;
 return complete;
}

#endif

void r2_ui_render(uint8_t *fb,const struct r2_ui_model *m,const struct r2_ui_status *s,uint64_t now){(void)render_full(fb,m,s,now);}
