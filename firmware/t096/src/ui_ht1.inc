/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
 * HT1 presentation of the common nRF52 UI snapshots. */
#include "ui_ht1_layout.h"

/* The normal HT1 font uses unit scale. Share that argument at one
 * call site while retaining the raster's clipping and cancellation. */
static bool __attribute__((noinline)) ht1_label(uint8_t *fb,int x,int y,const char *text,uint16_t ink)
{
 return label(fb,x,y,text,1,ink);
}

static bool ht1_panel(uint8_t *fb,int x,int y,int w,int h)
{
 return round_panel(fb,x,y,w,h,C_PANEL,C_BEZEL);
}
static bool ht1_center(uint8_t *fb,int x,int w,int y,const char *text,uint16_t ink)
{
 return ht1_label(fb,x+(w-(int)strlen(text)*6+1)/2,y,text,ink);
}
static bool ht1_compact_metric(uint8_t *fb,int x,int y,const char *value,unsigned width,uint16_t ink);

static int ht1_header_advance(char c)
{
 return c==' '?3:c=='I'?4:6;
}
static int ht1_header_width(const char *text)
{
 int width=0;
 for(;*text;text++)width+=ht1_header_advance(*text);
 return width;
}
static bool ht1_header_text(uint8_t *fb,int x,const char *text,uint16_t ink)
{
 for(;*text;++text){
  if(*text!=' ')R2_UI_BOOL_CALL(ht1_compact_metric(fb,x-(*text=='I'),4,text,1,ink));
  x+=ht1_header_advance(*text);
 }
 return true;
}

static bool ht1_battery_at(uint8_t *fb,unsigned level,int x,int y)
{
 static const struct ui_stroke body[]={
  {1,0,HT1_BATTERY_W-3,1},{1,6,HT1_BATTERY_W-3,1},
  {0,1,1,5},{HT1_BATTERY_W-2,1,1,5},{HT1_BATTERY_W-1,2,1,3}
 };
 static const struct ui_stroke plug[]={{3,3,2,1},{5,2,4,3},{9,2,2,1},{9,4,2,1}};
 uint16_t edge=level==HT1_BATTERY_LOW?C_AMBER:C_DIM;
 R2_UI_BOOL_CALL(draw_strokes(fb,x,y,edge,body,0x1f));
 if(level==HT1_BATTERY_USB)return draw_strokes(fb,x,y,C_WHITE,plug,0x0f);
 if(level==HT1_BATTERY_UNKNOWN)return fill(fb,x+5,y+3,5,1,C_DIM);
 for(unsigned i=0;i<HT1_BATTERY_HIGH;i++)
  R2_UI_BOOL_CALL(fill(fb,x+2+(int)i*3,y+2,2,3,i<level?edge:C_BEZEL));
 return true;
}

static bool ht1_battery(uint8_t *fb,unsigned level)
{
 return ht1_battery_at(fb,level,ht1_portrait?56:HT1_BATTERY_X,HT1_BATTERY_Y);
}
static bool ht1_mast_labels(uint8_t *fb,const char *title,const char *right,uint16_t ink,unsigned battery,int right_min)
{
 if(ht1_portrait){
  R2_UI_BOOL_CALL(ht1_panel(fb,3,1,74,13));
  if(ht1_header_width(title)<=48)R2_UI_BOOL_CALL(ht1_header_text(fb,6,title,C_WHITE));
  else R2_UI_BOOL_CALL(ht1_compact_metric(fb,5,4,title,10,C_WHITE));
  R2_UI_BOOL_CALL(ht1_center(fb,0,80,19,right,ink));
  return ht1_battery_at(fb,battery,58,4);
 }
 R2_UI_BOOL_CALL(ht1_panel(fb,3,1,154,13));
 int title_chars=(int)strlen(title),right_chars=(int)strlen(right),end=HT1_BATTERY_X-2;
 int title_end=8+ht1_header_width(title)+3;
 int start=end-ht1_header_width(right);
 bool compact=start<title_end||start<right_min;
 if(compact)start=end-right_chars*5;
 if(start<title_end)R2_UI_BOOL_CALL(ht1_compact_metric(fb,8,4,title,(unsigned)title_chars,C_WHITE));
 else R2_UI_BOOL_CALL(ht1_header_text(fb,8,title,C_WHITE));
 if(compact)R2_UI_BOOL_CALL(ht1_compact_metric(fb,start,4,right,(unsigned)right_chars,ink));
 else R2_UI_BOOL_CALL(ht1_header_text(fb,start,right,ink));
 return ht1_battery(fb,battery);
}
static bool __attribute__((noinline)) ht1_mast(uint8_t *fb,const char *title,const char *right,uint16_t ink,unsigned battery)
{
 return ht1_mast_labels(fb,title,right,ink,battery,0);
}
static bool ht1_lora_receiving(const struct r2_ui_model *m,uint64_t now)
{
 const struct r2_lora_view *v=&m->lora;
 return now>=m->sampled_ms&&now-m->sampled_ms<=2500&&m->platform_ready&&
  !m->profile_switching&&v->requested&&v->active&&!v->fault&&!v->transmitter;
}
static unsigned ht1_lora_rssi_bars(const struct r2_lora_view *v,uint64_t now)
{
 uint64_t sampled=v->sampled_us/1000;
 if(!v->rssi_valid||v->rx_age_ms>=R2_LORA_SIGNAL_HOLD_MS||now<sampled||
    now-sampled>=R2_LORA_SIGNAL_HOLD_MS-v->rx_age_ms)return 0;
 return v->rssi_half_dbm>=-160?4:v->rssi_half_dbm>=-190?3:v->rssi_half_dbm>=-220?2:1;
}
static bool ht1_watch_reception(uint8_t *fb,const struct r2_ui_model *m,const ui_snapshot_t *s,
                                uint64_t now,int dial_x,int bottom)
{
 if(s->ui_role.grandmaster)return true;
 /* Prefer recent selected-parent BLE delivery. LoRa RSSI can be live
  * before LoRa supplies usable time. */
 bool ble_rx=m->platform_ready&&!m->profile_switching&&(!m->ble_rx_supported||m->ble_rx_requested);
 unsigned bars=ble_rx?s->native_rx_bars:0;
 if(!bars&&ht1_lora_receiving(m,now))bars=ht1_lora_rssi_bars(&m->lora,now);
 for(unsigned i=0;i<4;i++){
  int x=dial_x+HT1_WATCH_BARS_X+(int)i*4,h=2+(int)i*2;
  R2_UI_BOOL_CALL(fill(fb,x,bottom-h,3,h,i<bars?C_BLUE:C_BEZEL));
 }
 return true;
}
static bool ht1_watch_dial(uint8_t *fb,const ui_snapshot_t *s,int x,bool saver,bool urgent,bool fix,unsigned position)
{
 int dy=ht1_dial_top(saver,position)-HT1_DIAL_Y;
 R2_UI_BOOL_CALL(ht1_panel(fb,x,HT1_DIAL_Y+dy,74,HT1_DIAL_H));
 if(s->native_analog_eligible&&s->native_served_time&&s->utc_valid)
  return analog_clock_at(fb,s,x+37,dy+(saver?42:ht1_portrait?45:46));

 bool fault=s->native_lora_phase==UI_LORA_SYNC_FAULT;
 const char *heading=!s->native_lora_source?native_clock_reason(s):fault?"RADIO FAULT":
  s->utc_valid&&s->native_lora_acquiring&&!s->native_lora_observed?"LORA COARSE":"LORA SYNC";
 unsigned color=(s->native_lora_source?fault:s->state==CLOCK_NO_TIME)?C_RED:C_AMBER;
 R2_UI_BOOL_CALL(ht1_center(fb,x,74,dy+24,heading,color));
 if(urgent)return true;
 if(s->native_lora_source){
  char progress[24];
  R2_UI_BOOL_CALL(snprintf(progress,sizeof progress,"%u PAIR%s",s->native_lora_samples,s->native_lora_samples==1?"":"S"));
  R2_UI_BOOL_CALL(ht1_center(fb,x,74,dy+42,fault?"CHECK RADIO":lora_sync_text(s->native_lora_phase),C_WHITE));
  return ht1_center(fb,x,74,dy+57,progress,C_DIM);
 }
 return ht1_center(fb,x,74,dy+57,!s->pps_seen?"PPS WAIT":s->pps_age_ms>=1500?"PPS STALE":fix?"PPS LOCK":"PPS EDGE",C_DIM);
}
static bool ht1_watch(uint8_t *fb,const struct r2_ui_model *m,const struct r2_ui_status *st,
                      const ui_snapshot_t *s,const char *zone,uint64_t now)
{
 bool fix=now>=m->sampled_ms&&now-m->sampled_ms<=2500&&m->clock.fix_active&&!m->clock.input_error;
 if(st->screensaver&&r2_ui_saver_allowed(m,now)){
  int x=ht1_saver_x(st->screensaver_position),dy=ht1_saver_offset(st->screensaver_position);
  R2_UI_BOOL_CALL(fill(fb,0,0,HT1_WIDTH,HT1_HEIGHT,UI_COLOR(BLACK)));
  R2_UI_BOOL_CALL(ht1_panel(fb,x,dy+1,74,13));
  R2_UI_BOOL_CALL(ht1_label(fb,x+4,dy+4,zone?zone:"UTC",C_DIM));
  const char *source=s->native_lora_source?(s->native_lora_acquiring?"ACQ":s->state==CLOCK_HOLDOVER?"HOLD":"LOR"):
                     s->native_ble_time?ble_source_label(s->native_time_relay_hops):"PPS";
  R2_UI_BOOL_CALL(ht1_label(fb,x+26,dy+4,source,s->state==CLOCK_LOCKED?C_GREEN:C_AMBER));
  R2_UI_BOOL_CALL(draw_pulse_at(fb,s->pulse_indicator,ht1_pulse_x(true,st->screensaver_position),dy+HT1_SAVER_PULSE_Y));
  R2_UI_BOOL_CALL(ht1_watch_dial(fb,s,x,true,false,fix,st->screensaver_position));
  R2_UI_BOOL_CALL(ht1_watch_reception(fb,m,s,now,x,dy+HT1_SAVER_BARS_BOTTOM));
  /* Small identity window below the movement plane of the hands. */
  char identity[13];
  const char *name=strchr(s->ui_role.header,'>');
  R2_UI_BOOL_CALL(snprintf(identity,sizeof identity,"%.12s",name?name+1:s->unit_name));
  return ht1_center(fb,x,74,dy+(ht1_portrait?70:71),identity,C_DIM);
 }
 const char *role=s->ui_role.grandmaster?"Grandmaster":s->ui_role.header;
 const char *mode=m->profile_rc?"RC":s->native_hot_standby?"HOT":s->ui_role.grandmaster?s->unit_name:"GM";
#ifdef R2_LORA_DUAL_PROFILE
 if(s->native_lora_role)mode=s->native_lora_role;
#endif
 unsigned mode_ink=s->native_hot_standby||s->native_rc_serving_clients?C_GREEN:C_DIM;
 if(now<st->profile_flash_until&&(now/400)%2==0){
  mode=st->profile_target_rc?"TO RC":"TO GM";
  mode_ink=C_AMBER;
 }
 if(ht1_portrait){
  R2_UI_BOOL_CALL(role_header(fb,s));
  R2_UI_BOOL_CALL(front_clock_time(fb,s,zone));
  R2_UI_BOOL_CALL(ht1_watch_dial(fb,s,3,false,false,fix,0));
  R2_UI_BOOL_CALL(ht1_watch_reception(fb,m,s,now,3,114));
  R2_UI_BOOL_CALL(watch_panel(fb,118,39));
  R2_UI_BOOL_CALL(bluetooth_badge(fb,s->ble_tx_active));
  R2_UI_BOOL_CALL(fill(fb,22,122,1,9,C_BEZEL));
  R2_UI_BOOL_CALL(fill(fb,8,143,64,1,C_BEZEL));
  R2_UI_BOOL_CALL(ht1_label(fb,10,147,mode,mode_ink));
  R2_UI_BOOL_CALL(fill(fb,41,147,1,7,C_BEZEL));
  R2_UI_BOOL_CALL(ht1_battery_at(fb,st->battery_level,52,147));
 }else{
 R2_UI_BOOL_CALL(ht1_mast_labels(fb,role,mode,mode_ink,st->battery_level,s->ui_role.marker_depth?105:0));
 if(s->ui_role.marker_depth){
  char hop[2]={(char)('0'+s->ui_role.marker_depth),0};
  R2_UI_BOOL_CALL(inset_badge(fb,95,3,9,9,s->ui_role.marker_solid?C_CYAN:C_LCD));
  R2_UI_BOOL_CALL(ht1_label(fb,97,4,hop,s->ui_role.marker_solid?C_BG:C_CYAN));
 }
 R2_UI_BOOL_CALL(front_clock_time(fb,s,zone));
 R2_UI_BOOL_CALL(ht1_watch_dial(fb,s,83,false,false,fix,0));
 R2_UI_BOOL_CALL(ht1_panel(fb,3,53,74,25));
 R2_UI_BOOL_CALL(bluetooth_badge_at(fb,7,56,s->ble_tx_active));
 }
 const char *metric=s->native_lora_source?(s->native_lora_observed?R2_LORA_RMS_LABEL:s->native_lora_acquiring?"SYNCING":
                    s->state==CLOCK_HOLDOVER?"REF AGE":s->native_lr_fine?"PRED RMS":"FIT RMS"):s->ui_role.grandmaster?"BEAT RMS":"SYNC RMS";
 if(ht1_portrait){
  int x=(80-(int)strlen(s->native_rms)*6-(s->native_pll_locked?11:0))/2;
  R2_UI_BOOL_CALL(ht1_label(fb,26,122,metric,C_DIM));
  if(s->ui_role.grandmaster&&!s->native_pll_locked&&s->die_temperature_valid){
   char temp[8];
   R2_UI_BOOL_CALL(snprintf(temp,sizeof temp,"%dC",s->die_temperature_c));
   R2_UI_BOOL_CALL(ht1_label(fb,73-(int)strlen(temp)*6,133,temp,C_DIM));
   x=8;
  }
  if(s->native_pll_locked){R2_UI_BOOL_CALL(pair_lock(fb,x,132,C_GREEN));x+=11;}
  return ht1_label(fb,x,133,s->native_rms,s->native_rms_valid?C_CYAN:s->native_lora_acquiring?C_AMBER:C_DIM);
 }
 R2_UI_BOOL_CALL(ht1_label(fb,23,56,metric,C_DIM));
 R2_UI_BOOL_CALL(row_label8(fb,68,s->native_rms,s->native_rms_valid?C_CYAN:s->native_lora_acquiring?C_AMBER:C_DIM));
 if(s->native_pll_locked){
  R2_UI_BOOL_CALL(pair_lock(fb,65,67,C_GREEN));
 }
 else if(s->ui_role.grandmaster&&s->die_temperature_valid){
  char temp[8];
  R2_UI_BOOL_CALL(snprintf(temp,sizeof temp,"%dC",s->die_temperature_c));
  R2_UI_BOOL_CALL(ht1_label(fb,74-(int)strlen(temp)*6,68,temp,C_DIM));
 }
 return ht1_watch_reception(fb,m,s,now,83,HT1_WATCH_BARS_BOTTOM);
}

static bool ht1_led(uint8_t *fb,int x,int y,int width,const char *legend,unsigned color)
{
 if(ht1_portrait&&strlen(legend)==3)
  R2_UI_BOOL_CALL(ht1_compact_metric(fb,x+2,y+11,legend,3,C_DIM));
 else R2_UI_BOOL_CALL(ht1_center(fb,x,width,y+11,legend,C_DIM));
 return inset_badge(fb,x+(width-10)/2,y,10,10,color);
}
static bool ht1_hot_peer_selected(const struct r2_ui_model *m)
{
#ifdef R2_GM7_NATIVE
 return (m->gm7_known&R2_UI_GM7_HOT_SELECTED)!=0;
#else
 return m->hot_ready;
#endif
}
static bool ht1_panel_time(uint8_t *fb,int x,int y,const ui_rf_source_t *source,bool held)
{
 char time[9]="--:--:--";
 if(source->available){
  unsigned sod=source->second%86400u;
  R2_UI_BOOL_CALL(snprintf(time,sizeof time,"%02u:%02u:%02u",sod/3600,sod/60%60,sod%60));
 }
 return ht1_label(fb,x,y,time,held?C_AMBER:source->available?C_WHITE:C_DIM);
}
/* Presentation only. A missing refresh never advances the saved deadline. */
struct r2_ht1_rf_value {uint64_t until_ms;int64_t value;};
static struct r2_ht1_rf_hold {
 struct r2_ht1_rf_value ble,lora,delta,rate;
 uint32_t context,control;
 uint16_t emitter_tag;
 bool estimated,enabled;
} ht1_rf_hold;

void r2_ui_ht1_rf_scope(uint32_t context,uint32_t control)
{
 if(!ht1_rf_hold.enabled||ht1_rf_hold.context!=context||ht1_rf_hold.control!=control)
  ht1_rf_hold=(struct r2_ht1_rf_hold){.context=context,.control=control,.enabled=true};
}

static bool __attribute__((noinline)) ht1_hold_value(struct r2_ht1_rf_value *cache,bool live,int64_t *value,uint64_t now)
{
 if(live){*cache=(struct r2_ht1_rf_value){now+3000,*value};return false;}
 if(now>=cache->until_ms)return false;
 *value=cache->value;return true;
}
static bool ht1_hold_clock(struct r2_ht1_rf_value *cache,ui_rf_source_t *source,uint64_t now)
{
 int64_t second=source->second;
 if(!ht1_hold_value(cache,source->available,&second,now))return false;
 source->second=(uint32_t)second;source->available=true;return true;
}
/* Seven signed digits fit beside a fixed unit; larger values use the
 * incumbent compact metric formatter. Four-column ink plus one gap. */
static bool ht1_compact_metric(uint8_t *fb,int x,int y,const char *value,unsigned width,uint16_t ink)
{
 for(unsigned i=0;i<width&&value[i];i++,x+=5){
  const uint8_t *g=glyph(value[i]);
  for(unsigned col=0;col<5;col++)for(unsigned row=0;row<7;row++)
   if(g[col]&(1u<<row))R2_UI_BOOL_CALL(pixel(fb,x+(int)col,y+(int)row,ink));
 }
 return true;
}
static bool ht1_led_panel(uint8_t *fb,const struct r2_ui_model *m,const ui_snapshot_t *s,uint64_t now,unsigned battery)
{
 static const char *const packet[]={"GM7","TIM","RQ","CH","PF","CO","AD","RC7"};
 static const int widths[]={18,14,14,14,14,17,14,17,14,14};
 static const char *const rx_keys[]={"BLE","AU","RN","MP","PL","PPS","FX","HOT","TZ","FL"};
 static const char *const gm_keys[]={"BLE","GM","SR","LR","RT","PPS","FX","HOT","TZ","FL"};
 bool gm=!m->profile_rc&&m->role==R2_UI_GM;
 bool active=gm&&active_gm_current(m,now);
 const char *const *keys=gm?gm_keys:rx_keys;
 bool fresh=now>=m->sampled_ms&&now-m->sampled_ms<=2500;
 bool timed=fresh&&r2_ui_ble_current(m,now);
 bool pps=!m->clock.input_error&&local_pps_current(m,now);
 bool meta=false;
#ifdef R2_TZ_WIRE
 meta=fresh&&m->tz_until_us>now*1000&&r2_tz_valid(m->tz);
#endif
 bool auth=fresh&&m->scope_active&&m->precision.authorized;
 bool states[]={fresh&&m->ble_active,
                gm?active:auth,
                gm?fresh&&!m->profile_switching&&m->source_eligible:
                   timed&&m->precision.correction_age_valid&&m->precision.correction_age_ms<1500,
                gm?s->rf_sources.lora.available&&s->rf_sources.lora.fresh:auth&&m->precision.map_valid,
                gm?pps&&m->pps_precision.rate_valid:s->native_pll_locked,
                pps,
                fresh&&!m->clock.input_error&&m->clock.fix_active,
                gm?active&&ht1_hot_peer_selected(m):hot_current(m,now),
                meta,fresh&&!!(m->queue_drops
#ifdef R2_GM7_NATIVE
                  ||(m->gm7_known&R2_UI_GM7_OWNER_FAULT)
#endif
                )};
 ui_rf_comparison_t rf=s->rf_sources;
 bool ble_held=false,lora_held=false,delta_held=false,rate_held=false;
 bool estimated=s->native_rf_comparison_estimated;
 struct r2_ht1_rf_hold *hold=&ht1_rf_hold;
 if(hold->enabled&&!s->rf_help&&fresh&&!m->profile_switching){
  if(m->ble_active&&(!m->profile_rc||m->ble_rx_requested))ble_held=ht1_hold_clock(&hold->ble,&rf.ble,now);
  else hold->ble.until_ms=0;
  if(m->lora.emitter_tag&&hold->emitter_tag!=m->lora.emitter_tag){
   hold->emitter_tag=m->lora.emitter_tag;
   hold->lora.until_ms=hold->delta.until_ms=hold->rate.until_ms=0;
  }
  if(s->lora_enabled&&!s->lora_tx_mode&&!s->lora_fault)lora_held=ht1_hold_clock(&hold->lora,&rf.lora,now);
  else hold->lora.until_ms=0;
  if(hold->ble.until_ms&&hold->lora.until_ms){
   if(rf.delta_valid)hold->estimated=estimated;
   delta_held=ht1_hold_value(&hold->delta,rf.delta_valid,&rf.delta_ns,now);
   rate_held=ht1_hold_value(&hold->rate,rf.drift_valid,&rf.drift_ppb,now);
   if(delta_held)estimated=hold->estimated;
  }else hold->delta.until_ms=hold->rate.until_ms=0;
 }
 bool holding=ble_held||lora_held||delta_held||rate_held;
 const char *state_label=m->profile_rc?(holding?"RC HOLD":"RC"):
                         holding?"GM HOLD":active?"ACTIVE GM":"GM";
 R2_UI_BOOL_CALL(ht1_mast(fb,s->rf_help?"PANEL KEY":ht1_portrait?"BLE / SYS":"BLE / SYSTEM",state_label,holding?C_AMBER:C_DIM,battery));
 if(ht1_portrait){
  R2_UI_BOOL_CALL(ht1_panel(fb,3,30,74,43));
  R2_UI_BOOL_CALL(ht1_panel(fb,1,75,78,43));
 }else{
 R2_UI_BOOL_CALL(ht1_panel(fb,3,16,154,43));
 R2_UI_BOOL_CALL(fill(fb,5,18,150,1,C_BEZEL));
 }
 for(unsigned i=0;i<8;i++){
  unsigned activity=s->rf_lamps[UI_RF_BLE][i]&R2_RF_DIRECTION_MASK;
  unsigned color=activity==UI_RF_RX?C_BLUE:activity==UI_RF_TX?C_GREEN:C_LCD;
  R2_UI_BOOL_CALL(ht1_led(fb,ht1_portrait?4+(int)(i%4)*18:8+(int)i*18,ht1_portrait?33+(int)(i/4)*20:20,18,packet[i],color));
 }
 int x=5;
 for(unsigned i=0;i<sizeof widths/sizeof widths[0];i++){
  unsigned color=states[i]?(i==sizeof widths/sizeof widths[0]-1?C_RED:C_WHITE):C_LCD;
  int chars=(int)strlen(keys[i]),width=widths[i];
  if(ht1_portrait)x=2+(int)(i%5)*15;
  int y=ht1_portrait?78+(int)(i/5)*20:39;
  if(ht1_portrait)width=15;
  R2_UI_BOOL_CALL(ht1_compact_metric(fb,x+(width-5*chars)/2,y+11,keys[i],(unsigned)chars,C_DIM));
  R2_UI_BOOL_CALL(inset_badge(fb,x+(width-10)/2,y,10,10,color));
  x+=width;
 }
 if(s->rf_help){
  if(ht1_portrait){
   static const char *const names[]={"BLUE RX","GREEN TX","WHITE STATE","RED FAULT"};
   static const uint16_t inks[]={C_BLUE,C_GREEN,C_WHITE,C_RED};
   for(int i=0;i<4;i++)R2_UI_BOOL_CALL(ht1_center(fb,0,80,120+10*i,names[i],inks[i]));
   return true;
  }
  R2_UI_BOOL_CALL(row_label7(fb,61,"BLUE RX / GREEN TX",C_WHITE));
  return row_label7(fb,71,"WHITE STATE / RED FAULT",C_DIM);
 }
 const int dy=ht1_portrait?60:0;
 R2_UI_BOOL_CALL(ht1_label(fb,5,61+dy,"BLE",C_BLUE));
 R2_UI_BOOL_CALL(ht1_panel_time(fb,28,61+dy,&rf.ble,ble_held));
 R2_UI_BOOL_CALL(ht1_label(fb,5,72+dy,"LOR",C_DIM));
 if(s->lora_tx_mode||s->lora_fault)
  R2_UI_BOOL_CALL(ht1_label(fb,28,72+dy,s->lora_fault?"FAULT":s->lora_locked?"TX ON":"TX WAIT",s->lora_fault?C_RED:C_AMBER));
 else R2_UI_BOOL_CALL(ht1_panel_time(fb,28,72+dy,&rf.lora,lora_held));
 if(!ht1_portrait)R2_UI_BOOL_CALL(fill(fb,79,60,1,19,C_BEZEL));
 const int dx=ht1_portrait?-80:0,lower=ht1_portrait?80:0;
 char delta[16],rate[16];
 R2_UI_OPTIONAL_CALL(rf_signed(delta,rf.delta_ns));
 R2_UI_OPTIONAL_CALL(rf_signed(rate,rf.drift_ppb));
 R2_UI_BOOL_CALL(ht1_label(fb,84+dx,61+lower,estimated?"EST":"D  ",C_DIM));
 R2_UI_BOOL_CALL(ht1_compact_metric(fb,104+dx,61+lower,rf.delta_valid||delta_held?delta:"--",7,estimated||delta_held?C_AMBER:C_CYAN));
 R2_UI_BOOL_CALL(ht1_label(fb,143+dx,61+lower,"ns",C_DIM));
 R2_UI_BOOL_CALL(ht1_label(fb,84+dx,72+lower,"DRF",C_DIM));
 R2_UI_BOOL_CALL(ht1_compact_metric(fb,107+dx,72+lower,rf.drift_valid||rate_held?rate:"--",7,estimated||rate_held?C_AMBER:C_CYAN));
 /* The legacy font has no lowercase p or b. */
 if(ht1_portrait)return ht1_compact_metric(fb,63,152,"PPB",3,C_DIM);
 return ht1_label(fb,142,72,"ppb",C_DIM);
}

static bool ht1_value(uint8_t *fb,int x,int y,const char *key,const char *value,uint16_t ink)
{
 R2_UI_BOOL_CALL(ht1_label(fb,x,y,key,C_DIM));
 return ht1_label(fb,x,y+9,value,ink);
}
static bool ht1_gnss_precision(uint8_t *fb,const struct r2_ui_model *m,bool fresh,bool fix)
{
 const int lift=ht1_portrait?14:0;
 char nav[16];
 const char *state=m->clock.input_error?"RX FAULT":!fresh?"STALE":
   m->clock.rx_age_us<0||m->clock.rx_age_us>=2000000?"NO RX":"ACQUIRING";
 if(fix){
  const char *mode=m->gnss_dimension==3&&m->clock.sats_used>=4?"3D":m->gnss_dimension==2?"2D":"FIX";
  R2_UI_BOOL_CALL(snprintf(nav,sizeof nav,"%s %u SV",mode,m->clock.sats_used));
  state=nav;
 }
 return ht1_value(fb,8,57+lift,"GNSS",state,fix?C_GREEN:m->clock.input_error?C_RED:C_AMBER);
}
static bool __attribute__((noinline)) ht1_metric_panels(uint8_t *fb)
{
 const bool portrait=ht1_portrait;
 R2_UI_BOOL_CALL(ht1_panel(fb,3,portrait?30:16,74,62));
 return ht1_panel(fb,portrait?3:83,portrait?96:16,74,62);
}
static bool ht1_precision(uint8_t *fb,const struct r2_ui_model *m,const struct r2_ui_status *st,
                          const ui_snapshot_t *s,uint64_t now,bool fresh)
{
 bool gm=!m->profile_rc&&m->role==R2_UI_GM;
 bool active=gm&&active_gm_current(m,now),hot=hot_current(m,now);
 bool gps=fresh&&m->clock.fix_active&&!m->clock.input_error;
 bool hold=fresh&&m->clock.state==R2_TIME_PPS_HOLD;
 bool edge=!m->clock.input_error&&local_pps_current(m,now),pps=(gps||hold)&&edge;
 bool auth=fresh&&m->scope_active&&m->precision.authorized;
 bool rms=auth&&m->ble_active&&m->precision.rms_valid&&m->precision.rms_ns!=UINT32_MAX&&
          (gm?m->gm_source_fresh:r2_ui_ble_current(m,now)&&m->precision.map_valid);
 const char *servo=gm?(m->gm_source_fresh&&m->pps_precision.rate_valid?"PPS TRACK":"SOURCE WAIT"):ble_servo_state(m,now);
 R2_UI_BOOL_CALL(ht1_mast(fb,"PRECISION",m->profile_rc?"RC":hot?"HOT":"GM",hot?C_GREEN:C_DIM,st->battery_level));
 const int lift=ht1_portrait?14:0,left=ht1_portrait?80:0,lower=lift+(ht1_portrait?66:0);
 R2_UI_BOOL_CALL(ht1_metric_panels(fb));
 char tmp[24],value[16];
 R2_UI_BOOL_CALL(ht1_gnss_precision(fb,m,fresh,gps));
 R2_UI_OPTIONAL_CALL(hold_text(tmp,"",st->holds.pps_since,now));
 R2_UI_BOOL_CALL(ht1_value(fb,88-left,21+lower,pps&&hold?"PPS HOLD":edge&&!pps?"PPS EDGE":"PPS LOCK",
    pps?(st->holds.pps_since?tmp+1:"STARTING"):edge?"WAIT FIX":"WAIT EDGE",pps?C_GREEN:edge?C_WHITE:C_DIM));
 if(m->profile_rc&&s->native_lora_source){
  bool measured=lora_rms_current(m,now);
  R2_UI_BOOL_CALL(row_label8(fb,21+lift,s->native_lora_acquiring?"LORA ACQ":s->state==CLOCK_HOLDOVER?"LORA HOLD":"LORA RX",C_AMBER));
  R2_UI_OPTIONAL_CALL(shadow_value(value,lora_metric_ns(&m->lora),measured));
  R2_UI_BOOL_CALL(snprintf(tmp,sizeof tmp,"%u PAIR%s",s->native_lora_samples,s->native_lora_samples==1?"":"S"));
  R2_UI_BOOL_CALL(ht1_value(fb,88-left,40+lower,"LORA",tmp,C_DIM));
  R2_UI_BOOL_CALL(ht1_value(fb,8,35+lift,m->lora.metadata_cached?R2_LORA_RMS_LABEL:"FIT RMS",value,measured?C_CYAN:C_DIM));
  return ht1_label(fb,88-left,66+lower,"UTC ACC --",C_DIM);
 }
 R2_UI_BOOL_CALL(row_label8(fb,21+lift,servo,s->native_pll_locked||(gm&&m->gm_source_fresh)?C_GREEN:C_AMBER));
 if(s->native_pll_locked)R2_UI_BOOL_CALL(pair_lock(fb,65,20+lift,C_GREEN));
 R2_UI_OPTIONAL_CALL(shadow_value(value,m->precision.rms_ns,rms));
 R2_UI_BOOL_CALL(ht1_value(fb,8,35+lift,gm?"BEAT RMS":"BLE RMS",value,rms?C_CYAN:C_DIM));
 if(m->profile_rc){
  const struct r2_shadow_session_view *v=&st->shadow;
  bool valid=pps&&m->precision.map_valid&&v->active&&v->valid;
  R2_UI_BOOL_CALL(ht1_value(fb,88-left,40+lower,"HOT PEER","GM ONLY",C_DIM));
  if(!valid)return ht1_label(fb,88-left,64+lower,!pps?"SHD WAIT":!m->precision.map_valid?"WAIT MAP":"SETTLING",C_AMBER);
  R2_UI_OPTIONAL_CALL(shadow_mean(tmp,v,true));
  R2_UI_BOOL_CALL(ht1_label(fb,88-left,64+lower,"SHD",C_DIM));
  return ht1_compact_metric(fb,111-left,64+lower,tmp,9,C_CYAN);
 }
 const char *role=active?"ACTIVE GM":hot?"HOT STANDBY":hot_title(m,fresh,false);
 R2_UI_OPTIONAL_CALL(hold_text(tmp,"",active?st->holds.active_since:hot?st->holds.hot_since:0,now));
 R2_UI_BOOL_CALL(ht1_value(fb,88-left,40+lower,role,active||hot?tmp+1:"--",active||hot?C_GREEN:C_DIM));
 if(active){
  bool selected=ht1_hot_peer_selected(m);
  return ht1_value(fb,88-left,59+lower,"HOT PEER",selected?"SELECTED":"NONE",selected?C_GREEN:C_DIM);
 }
 const char *reason=hot_reason(m,fresh,hot);
 if(!strcmp(reason,"SOURCE DWELL")){
  R2_UI_BOOL_CALL(snprintf(tmp,sizeof tmp,"DWELL %us",(m->admission_ms+999u)/1000u));
  reason=tmp;
 }
 return ht1_label(fb,88-left,66+lower,reason,active||hot?C_DIM:C_AMBER);
}

static bool ht1_shadow(uint8_t *fb,const struct r2_shadow_session_view *v,bool gnss_fix,bool hold,unsigned battery)
{
 const char *state=v->state==R2_SHADOW_GM?"GM: NO TEST":v->state==R2_SHADOW_DWELL?"START IN 1S":
  v->state==R2_SHADOW_WAIT_PPS?"WAIT PPS":v->state==R2_SHADOW_WAIT_MAP?"WAIT MAP":
  v->state==R2_SHADOW_SETTLING?"SETTLING":v->state==R2_SHADOW_RUNNING?(gnss_fix?"MEASURING":hold?"PPS HOLD":"PPS NO FIX"):
  v->state==R2_SHADOW_FULL?"SESSION FULL":"READY";
 R2_UI_BOOL_CALL(ht1_mast(fb,"SHADOW PPS",state,v->active&&gnss_fix?C_GREEN:C_AMBER,battery));
 const int lift=ht1_portrait?14:0,left=ht1_portrait?80:0,lower=lift+(ht1_portrait?66:0);
 R2_UI_BOOL_CALL(ht1_metric_panels(fb));
 char tmp[24],rms[16];
 uint64_t seconds=v->elapsed_ms/1000;
 R2_UI_BOOL_CALL(snprintf(tmp,sizeof tmp,"TIME %02u:%02u",(unsigned)((seconds/60)%100),(unsigned)(seconds%60)));
 R2_UI_BOOL_CALL(row_label8(fb,21+lift,seconds<6000?tmp:"TIME >99M",C_DIM));
 R2_UI_OPTIONAL_CALL(shadow_mean(tmp,v,v->valid));
 R2_UI_BOOL_CALL(ht1_value(fb,8,35+lift,"MEAN",tmp,v->valid?C_CYAN:C_DIM));
 R2_UI_OPTIONAL_CALL(shadow_value(rms,v->rms_ns,v->valid));
 R2_UI_BOOL_CALL(ht1_compact_metric(fb,5,54+lift,rms,10,v->valid?C_CYAN:C_DIM));
 R2_UI_BOOL_CALL(ht1_label(fb,57,54+lift,"RMS",C_DIM));
 if(v->state==R2_SHADOW_SETTLING&&v->settling_ms>=10000)
  R2_UI_BOOL_CALL(snprintf(tmp,sizeof tmp,"WAIT PAIRS"));
 else if(v->state==R2_SHADOW_SETTLING)
  R2_UI_BOOL_CALL(snprintf(tmp,sizeof tmp,"%us W%u",10-v->settling_ms/1000,v->warmup));
 else R2_UI_BOOL_CALL(snprintf(tmp,sizeof tmp,"N%u S%u",v->samples,v->skipped));
 R2_UI_BOOL_CALL(row_label8(fb,67+lift,tmp,C_DIM));
 const uint32_t values[]={v->p95_ns,v->p99_ns,v->max_ns};
 const char *const names[]={v->approximate?"P95 APX":"P95 ABS",v->approximate?"P99 APX":"P99 ABS","MAX ABS"};
 for(unsigned i=0;i<3;i++){
  R2_UI_OPTIONAL_CALL(shadow_value(rms,values[i],v->valid));
  R2_UI_BOOL_CALL(ht1_value(fb,88-left,20+lower+(int)i*19,names[i],rms,v->valid?C_CYAN:C_DIM));
 }
 return true;
}

static bool ht1_lora(uint8_t *fb,const struct r2_ui_model *m,const ui_snapshot_t *s,uint64_t now,bool fresh,unsigned battery)
{
 const struct r2_lora_view *v=&m->lora;
 const char *status=v->fault?"RADIO FAULT":!v->requested?"DISABLED":
  v->transmitter?(v->tx_restart_ms?"RESTART HOLD":v->tx_wait_reason==R2_LORA_TX_CAP?"AIRTIME CAP":
                  s->lora_locked&&v->active?"TRANSMITTING":"SOURCE WAIT"):!v->active?"INHIBITED":
  s->native_rf_lora_estimated?"HOLD / EST":s->rf_sources.lora.available?"MATCHED TIME":"WAIT PACKETS";
 const char *role=m->profile_rc?"RC":"GM";
#ifdef R2_LORA_DUAL_PROFILE
 role=lora_role(m,fresh);
 if(!v->transmitter)status=lora_rx_status(m,now,fresh);
 else if(!fresh)status="STATUS STALE";
#endif
 R2_UI_BOOL_CALL(ht1_mast(fb,ht1_portrait?(v->transmitter?"LoRa TX":"LoRa RX"):v->transmitter?"LoRa TX TIMING":"LoRa RX TIMING",role,C_DIM,battery));
 const int col=ht1_portrait?8:88;
 const uint16_t ink=v->fault?C_RED:v->active?C_CYAN:C_AMBER;
 if(ht1_portrait){
  R2_UI_BOOL_CALL(ht1_panel(fb,3,30,74,36));
  int y=v->transmitter?44:37;
  if(strlen(status)>11)R2_UI_BOOL_CALL(ht1_compact_metric(fb,10,y,status,12,ink));
  else R2_UI_BOOL_CALL(ht1_center(fb,0,80,y,status,ink));
  R2_UI_BOOL_CALL(ht1_panel(fb,3,69,74,68));
  R2_UI_BOOL_CALL(fill(fb,8,102,64,1,C_BEZEL));
 }else{
  R2_UI_BOOL_CALL(ht1_panel(fb,3,16,154,62));
  R2_UI_BOOL_CALL(row_label8(fb,22,status,ink));
 }
 char value[24];
 if(v->transmitter){
  R2_UI_BOOL_CALL(snprintf(value,sizeof value,"%u",v->tx_pairs));
  R2_UI_BOOL_CALL(ht1_value(fb,8,ht1_portrait?77:40,"PAIRS TX",fresh&&v->tx_stats_valid?value:"--",C_WHITE));
  R2_UI_BOOL_CALL(snprintf(value,sizeof value,"%u.%us",v->tx_airtime_ms/1000,v->tx_airtime_ms%1000/100));
  R2_UI_BOOL_CALL(ht1_value(fb,col,ht1_portrait?111:40,"AIR / 1H",fresh&&v->tx_stats_valid?value:"--",C_WHITE));
 }else{
  R2_UI_BOOL_CALL(ht1_panel_time(fb,ht1_portrait?16:96,ht1_portrait?51:22,&s->rf_sources.lora,false));
#ifdef R2_LORA_DUAL_PROFILE
  const char *mod,*bw;
  lora_radio_rows(v,fresh,value,&mod,&bw);
  R2_UI_BOOL_CALL(row_label8(fb,ht1_portrait?79:38,value,C_CYAN));
  R2_UI_BOOL_CALL(row_label8(fb,ht1_portrait?93:52,mod,C_WHITE));
  R2_UI_BOOL_CALL(ht1_label(fb,ht1_portrait?8:88,ht1_portrait?115:52,bw,C_WHITE));
#else
  bool measured=lora_rms_current(m,now);
  char rms[16];
  R2_UI_OPTIONAL_CALL(shadow_value(rms,lora_metric_ns(v),measured));
  R2_UI_BOOL_CALL(ht1_value(fb,8,ht1_portrait?77:40,v->metadata_cached?R2_LORA_RMS_LABEL:"LINK RMS",rms,measured?C_CYAN:C_DIM));
  R2_UI_BOOL_CALL(snprintf(value,sizeof value,"%u PAIRS",v->link_samples));
  R2_UI_BOOL_CALL(ht1_value(fb,col,ht1_portrait?111:40,v->context_known?"META LIVE":v->metadata_cached?"META CACHED":"META WAIT",value,C_WHITE));
#endif
 }
 return row_label8(fb,ht1_portrait?145:66,"UTC ACC --",C_DIM);
}

/* Short city labels from data/manifest.json, in ht1_zone_order. */
/* One packed string per ten-city menu page. At most nine short scans. */
static const char *const ht1_city_pages[]={
 "ADAK\0AMSTERDAM\0ANCHORAGE\0ANDORRA\0ATHENS\0ATIKOKAN\0AZORES\0BAHIA BAND\0BELIZE\0BERLIN",
 "BEULAH\0BLANC SAB\0BOISE\0BRATISLAVA\0BRUSSELS\0BUCHAREST\0BUDAPEST\0BUSINGEN\0CAMBRDG BAY\0CANARY",
 "CANCUN\0CD JUAREZ\0CENTER\0CEUTA\0CHICAGO\0CHIHUAHUA\0COPENHAGEN\0COSTA RICA\0CRESTON\0DAWSON",
 "DAWSON CRK\0DENVER\0DETROIT\0DUBLIN\0EDMONTON\0EL SALVADOR\0FAMAGUSTA\0FORT NELSON\0GLACE BAY\0GOOSE BAY",
 "GUAM\0GUATEMALA\0HALIFAX\0HELSINKI\0HERMOSILLO\0HONOLULU\0INDIANAP\0INUVIK\0IQALUIT\0JUNEAU",
 "KNOX\0LISBON\0LJUBLJANA\0LONDON\0LOS ANGELES\0LOUISVILLE\0LUXEMBOURG\0MADEIRA\0MADRID\0MALTA",
 "MANAGUA\0MARENGO\0MATAMOROS\0MAZATLAN\0MENOMINEE\0MERIDA\0METLAKATLA\0MEXICO CITY\0MONACO\0MONCTON",
 "MONTERREY\0MONTICELLO\0NEW SALEM\0NEW YORK\0NICOSIA\0NOME\0OJINAGA\0OSLO\0PAGO PAGO\0PANAMA",
 "PARIS\0PETERSBURG\0PHOENIX\0PRAGUE\0PUERTO RICO\0RANKIN IN\0REGINA\0RESOLUTE\0REYKJAVIK\0RIGA",
 "ROME\0SAIPAN\0SAN MARINO\0SITKA\0SOFIA\0ST JOHNS\0ST THOMAS\0STOCKHOLM\0SWIFT CURR\0TALLINN",
 "TEGUCIGALPA\0TELL CITY\0TIJUANA\0TORONTO\0UTC\0VADUZ\0VANCOUVER\0VATICAN\0VEVAY\0VIENNA",
 "VILNIUS\0VINCENNES\0WARSAW\0WHITEHORSE\0WINAMAC\0WINNIPEG\0YAKUTAT\0ZAGREB\0ZURICH",
};
_Static_assert(sizeof ht1_city_pages/sizeof *ht1_city_pages==(HT1_ZONE_COUNT+9)/10,"HT1 zone pages");
static const char *ht1_city(unsigned index)
{
 const char *name=ht1_city_pages[index/10];
 for(unsigned i=index%10;i;i--)name+=strlen(name)+1;
 return name;
}
static bool ht1_menu(uint8_t *fb,const struct r2_ui_model *m,const struct r2_ui_status *st,uint64_t now)
{
 const struct r2_ui_menu *menu=&st->menu;
 static const char *const title[]={"MENU","SETTINGS","SAVER","DISPLAY","TIMEZONE","ZONES","CITY","OFFSET"};
 static const char *const timers[]={"30 SEC","2 MIN","5 MIN","15 MIN","30 MIN","NEVER","BACK"};
 const uint8_t *c=menu->choice;
 unsigned forced=ht1_runtime();
 static const char *const settings[]={"TIMEZONE >","GNSS ON","LED GNSS","SCREENSAVER>","DISPLAY OFF>","BACK"};
 static const char *const tz[]={"AUTO ON","SELECT ZONE","UTC OFFSET","BACK"};
 unsigned city=ht1_zone_index(c[HT1_ZONE_ID]);
 unsigned page=menu->settings;
 const char *heading=menu->range?"PROFILE":menu->ble?"BLE":menu->lora?"LoRa":title[page];
 R2_UI_BOOL_CALL(ht1_mast(fb,heading,m->profile_rc?"HT1 RC":"HT1 GM",C_CYAN,st->battery_level));
 const char *items[]={m->profile_rc?"GM MODE":"RC MODE","POWER OFF",
                      "BLE >","LoRa >","SETTINGS >","EXIT"};
 unsigned enabled=r2_ui_menu_controls(m,menu);
 if(menu->lora){
  items[R2_MENU_MODE]=!m->lora.transmitter&&m->lora.requested?"RX OFF":"RX ON";
  items[R2_MENU_POWER]=m->lora.transmitter&&m->lora.requested?"TX OFF":"TX ON";
#ifdef R2_LORA_DUAL_PROFILE
  items[R2_LORA_RANGE]="PROFILE >";
  if(menu->range)for(unsigned i=0;i<4;i++)items[i]=lora_range_label(&m->lora,i);
#endif
  items[R2_MENU_EXIT]="BACK";
 }
 if(menu->ble)R2_UI_BOOL_CALL(ble_menu_rows(fb,m,menu));
 else {
  unsigned count=page?ht1_count(menu):R2_MENU_ITEMS;
  unsigned first=0,row=0;
  unsigned rows=ht1_portrait?7:5;
  if(!menu->lora&&count>rows){
   /* Keep the focused row visible and indicate the viewing window. */
   if(menu->item>=rows-1)first=menu->item==count-1?count-rows:menu->item-rows+2;
   if(!ht1_portrait){
   R2_UI_BOOL_CALL(fill(fb,85,16,2,60,C_BEZEL));
   R2_UI_BOOL_CALL(fill(fb,85,16+60*first/count,2,300/count,C_CYAN));
   }
  }
  for(unsigned i=first;i<count&&row<5u+2u*ht1_portrait;i++){
   if(!page&&!(enabled&(1u<<i)))continue;
   unsigned style=i==menu->item?MENU_FOCUS:0;
   if(i==R2_MENU_POWER&&!menu->lora&&!page)style|=MENU_POWER_FOCUS;
   char buf[16];
   const char *name="BACK";
   if(!page)name=items[i];
   else if(page==HT1_SETTINGS){
    name=settings[i];
    if(i==HT1_SET_GPS&&c[HT1_GPS_OFF])name="GNSS OFF";
    if(i==HT1_SET_LED&&c[HT1_SYNC])name="LED SYNC";
    if(i==HT1_SET_GPS&&(forced&HT1_FORCE_GNSS)){name="GNSS ON";style|=MENU_DISABLED;}
    if(i==HT1_SET_LED&&(forced&HT1_FORCE_PPS)){name="LED PPS";style|=MENU_DISABLED;}
   }
   else if(page==HT1_TZ){
    name=i==0&&c[HT1_MANUAL]?"AUTO OFF":tz[i];
    if(i==(c[HT1_MANUAL]?1u+c[HT1_FIXED]:0u))style|=MENU_CURRENT;
   }else if(page<=HT1_OFF){
    if(i==ht1_choice(menu,page))style|=MENU_CURRENT;
    name=timers[i];
   }else if(i+1<count){
    if(page==HT1_GROUP){
     R2_UI_BOOL_CALL(snprintf(buf,sizeof buf,"%.3s - %.3s",ht1_city(i*10),ht1_city(i==11?118:i*10+9)));
     name=buf;if(i==city/10)style|=MENU_CURRENT;
    }else if(page==HT1_ZONE){
     unsigned n=menu->group*10+i;name=ht1_city(n);if(n==city)style|=MENU_CURRENT;
    }else{
     R2_UI_BOOL_CALL(snprintf(buf,sizeof buf,"UTC%+d",(int)i-12));
     name=buf;if(i==c[HT1_HOUR])style|=MENU_CURRENT;
    }
   }
   int pitch=ht1_portrait?13:12;
   R2_UI_BOOL_CALL(menu_row(fb,(ht1_portrait?31:16)+(int)row++*pitch,pitch,name,style,menu->hold_percent));
  }
 }
 R2_UI_BOOL_CALL(ht1_panel(fb,ht1_portrait?3:88,ht1_portrait?124:16,ht1_portrait?74:69,ht1_portrait?35:59));
 R2_UI_BOOL_CALL(ht1_label(fb,ht1_portrait?8:93,ht1_portrait?128:21,"TAP NEXT",C_CYAN));
 R2_UI_BOOL_CALL(ht1_label(fb,ht1_portrait?8:93,ht1_portrait?138:34,menu_hold_hint(st),C_WHITE));
 const char *note=menu->ble?(!m->ble_rx_requested?"BLE RX OFF":m->profile_rc?"BLE RX ON":"RC ONLY"):
                  menu->lora&&m->profile_rc?"RX ONLY":m->lora.fault?"RADIO FAULT":
                  m->lora.transmitter?(m->lora.active?"LoRa TX ON":"TX WAIT"):
                  m->lora.requested?(m->lora.active?"LoRa RX ON":"RX WAIT"):"LoRa OFF";
 unsigned ink=C_DIM;char offset[12];
 if(menu->save){note=menu->save==1?"SAVING":"NOT SAVED";ink=C_AMBER;}
 else if(page){
  if(page==HT1_SETTINGS&&menu->item>=HT1_SET_SAVER&&menu->item<HT1_SET_BACK)
   note=timers[ht1_choice(menu,HT1_SAVER+menu->item-HT1_SET_SAVER)];
  else if(page==HT1_OFF||page==HT1_SAVER)note=timers[ht1_choice(menu,page)];
  else if(page==HT1_SETTINGS&&((menu->item==HT1_SET_GPS&&(forced&HT1_FORCE_GNSS))||
          (menu->item==HT1_SET_LED&&(forced&HT1_FORCE_PPS))))note="GM AUTO";
  else if(page==HT1_SETTINGS&&menu->item)note=menu->item==HT1_SET_BACK?"MENU":"TOGGLE";
  else if(!c[HT1_MANUAL])note="AUTO";
  else if(!c[HT1_FIXED])note=ht1_city(city);
  else {R2_UI_BOOL_CALL(snprintf(offset,sizeof offset,"UTC%+d",(int)c[HT1_HOUR]-12));note=offset;}
  ink=C_GREEN;
 }else if(m->profile_switching){note="SWITCHING";ink=C_AMBER;}
 else if(now<st->menu_result_until){
  if(st->menu_result){note="CHANGE FAIL";ink=C_AMBER;}
  else if(st->menu_result_item==R2_MENU_BLE){note=m->ble_rx_requested?"BLE RX ON":"BLE RX OFF";ink=C_GREEN;}
  else if(st->menu_result_item==R2_MENU_HOP_RESULT){note=ble_hop_name(m->ble_min_hop);ink=C_GREEN;}
  else if(st->menu_result_item==R2_MENU_MODE){note=m->profile_rc?"RC MODE":"GM MODE";ink=C_GREEN;}
 }
 return ht1_label(fb,ht1_portrait?8:93,ht1_portrait?148:61,note,ink);
}

#include "ui_ht1_instrument.inc"
#include "ui_ht1_minimap.inc"
#include "ui_ht1_proximity.inc"
#ifdef R2_TIMING_DIAGNOSTICS
#include "ui_ht1_system.inc"
#endif

static bool ht1_render(uint8_t *fb,const struct r2_ui_model *m,const struct r2_ui_status *st,
                       const ui_snapshot_t *s,uint64_t now,const char *zone,bool fresh)
{
 if(st->page==R2_UI_MINIMAP_PAGE&&!st->menu.open&&!st->help&&
    !(st->screensaver&&r2_ui_saver_allowed(m,now))){
  if(!ht1_chart_selected(m,now))
   return ht1_proximity(fb,m,now,m->profile_rc&&r2_ui_ht1_ble_live(m,now),
                        m->profile_rc&&r2_ui_lora_primary(m,now),st->battery_level);
  return ht1_minimap(fb,m,now,st->heading);
 }
 R2_UI_BOOL_CALL(fill(fb,0,0,HT1_WIDTH,HT1_HEIGHT,C_BG));
 if(st->menu.open)return ht1_menu(fb,m,st,now);
 if(st->screensaver&&r2_ui_saver_allowed(m,now))return ht1_watch(fb,m,st,s,zone,now);
 if(st->page==1)return ht1_led_panel(fb,m,s,now,st->battery_level);
 if(st->help){
  R2_UI_BOOL_CALL(ht1_mast(fb,"CLOCK KEY","HT1-1",C_DIM,st->battery_level));
  if(ht1_portrait){
   R2_UI_BOOL_CALL(ht1_value(fb,8,39,"TAP","NEXT",C_WHITE));
   R2_UI_BOOL_CALL(ht1_value(fb,8,70,"HOLD 3S","MENU",C_WHITE));
   R2_UI_BOOL_CALL(ht1_value(fb,8,101,"PPS LAMP","LOCAL EDGE",C_WHITE));
   return row_label8(fb,142,"TAP BACK",C_DIM);
  }
  R2_UI_BOOL_CALL(row_label8(fb,24,"TAP NEXT   HOLD 3S MENU",C_WHITE));
  R2_UI_BOOL_CALL(row_label8(fb,42,"PPS LAMP = LOCAL EDGE",C_DIM));
  return row_label8(fb,60,"TAP BACK",C_DIM);
 }
 if(st->page==R2_UI_INSTRUMENT_PAGE)return ht1_instrument(fb,m,st,now);
 if(st->page==0)return ht1_watch(fb,m,st,s,zone,now);
 if(st->page==R2_UI_PRECISION_PAGE)return ht1_precision(fb,m,st,s,now,fresh);
 if(st->page==R2_UI_SHADOW_PAGE)return ht1_shadow(fb,&st->shadow,fresh&&m->clock.fix_active&&!m->clock.input_error,
                                                  fresh&&m->clock.state==R2_TIME_PPS_HOLD,st->battery_level);
#ifdef R2_TIMING_DIAGNOSTICS
 if(st->page==R2_UI_SYSTEM_PAGE)return ht1_system(fb,m,st,s,now);
#endif
 return ht1_lora(fb,m,s,now,fresh,st->battery_level);
}
