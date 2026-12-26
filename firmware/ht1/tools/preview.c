/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
 * Synthetic review frames from the same palette and renderer as HT1. */
#include "ui.h"
#include "ui_ht1_layout.h"
#include "ht1_timing_diag.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../../t096/src/ht1_peer_scan.inc"
#ifdef R2_HT1_MINIMAP
#include "ht1_map_data.h"
#include "lora_passive.h"
#endif

static uint8_t frame[R2_UI_FRAME_BYTES];
static uint64_t now=125000;
static struct ht1_timing_diag preview_timing;
static unsigned preview_runtime;
unsigned ht1_runtime(void){return preview_runtime;}

void ht1_timing_diag_snapshot(struct ht1_timing_diag *out){*out=preview_timing;}

static void save_frame(const char *dir,const char *name,const struct r2_ui_model *m,const struct r2_ui_status *s)
{
 char path[512];
 int n=snprintf(path,sizeof path,"%s/%s%s.ppm",dir,ht1_portrait?"portrait-":"",name);
 assert(n>0&&(size_t)n<sizeof path);
 r2_ui_render(frame,m,s,now);
 FILE *f=fopen(path,"wb");
 assert(f);
 fprintf(f,"P6\n%u %u\n255\n",HT1_WIDTH,HT1_HEIGHT);
 uint8_t row[R2_UI_WIDTH*2];
 for(unsigned y=0;y<HT1_HEIGHT;y++){
  assert(r2_ui_expand_rgb565(row,sizeof row,frame+y*HT1_WIDTH,HT1_WIDTH));
  for(unsigned x=0;x<HT1_WIDTH;x++){
   unsigned p=row[2*x]*256+row[2*x+1];
   fputc((p>>11)*255/31,f);
   fputc(((p>>5)&63)*255/63,f);
   fputc((p&31)*255/31,f);
  }
 }
 assert(!fclose(f));
}

static void verify_geometry(const struct r2_ui_model *m,struct r2_ui_status *s)
{
 static uint8_t tile[R2_UI_FRAME_BYTES];
 struct r2_ui_tile_view view;
 struct r2_ui_zone_cache zone={0};
 unsigned x=ht1_pulse_x(s->screensaver,s->screensaver_position),y=ht1_pulse_y(s->screensaver,s->screensaver_position);
 memset(tile,255,sizeof tile);
 r2_ui_render(frame,m,s,now);
 assert(r2_ui_tile_render(tile,m,s,now,R2_UI_TILE_PPS,&zone,&view,NULL,NULL));
 for(unsigned row=0;row<HT1_HEIGHT;row++)for(unsigned col=0;col<HT1_WIDTH;col++){
  unsigned i=row*HT1_WIDTH+col;
  if(row>=y&&row<y+9&&col>=x&&col<x+9)
   assert(tile[i]==frame[i]);
  else assert(tile[i]==255);
 }
 if(s->screensaver)return;
 r2_ui_zone_cache_update(&zone,m,now);
 memset(tile,255,sizeof tile);
 assert(r2_ui_tile_render(tile,m,s,now,R2_UI_TILE_TIME,&zone,&view,NULL,NULL));
 for(unsigned row=0;row<HT1_HEIGHT;row++)for(unsigned col=0;col<HT1_WIDTH;col++){
  unsigned i=row*HT1_WIDTH+col;
  bool time=col<80&&row>=16&&row<48;
  assert(tile[i]==(time?frame[i]:255));
 }
}


static void save(const char *dir,const char *name,const struct r2_ui_model *m,const struct r2_ui_status *s)
{
 ht1_portrait=true;
 save_frame(dir,name,m,s);
 ht1_portrait=false;
 save_frame(dir,name,m,s);
}

static void verify_regions(const struct r2_ui_model *m,struct r2_ui_status *s)
{
 ht1_portrait=true;
 verify_geometry(m,s);
 ht1_portrait=false;
 verify_geometry(m,s);
}

static void preview_instrument(const char *dir,struct r2_ui_model m)
{
 struct r2_ui_status s={.page=R2_UI_INSTRUMENT_PAGE,.battery_level=HT1_BATTERY_HIGH,
  .activity=HT1_MOVED,.heading=3,.right=32,.top=94,.face=-12};
 m.sampled_ms=now;
 m.clock.mono_us=now*1000;
 m.map_position=(struct r2_position){.valid=true,.received_us=m.clock.mono_us-100000,
  .latitude_e7=356789123,.longitude_e7=-1062415678};
 m.clock.input_error=0;m.clock.fix_active=true;m.gnss_dimension=3;
 m.clock.sats_used=12;m.clock.gga_age_us=100000;
 m.clock.gsv_peak_dbhz=43;m.clock.gsv_at_s=now/1000;
 assert(ht1_compass_page(&m,&s,now));
 s.menu.open=true;assert(!ht1_compass_page(&m,&s,now));s.menu.open=false;
 s.screensaver=true;assert(!ht1_compass_page(&m,&s,now));s.screensaver=false;
 save(dir,"instrument",&m,&s);
 s.heading=1;s.right=s.face=0;s.top=100;s.activity=HT1_STILL;
 m.imu_quiet_s=754;
 save(dir,"instrument-level",&m,&s);
 m.imu_quiet_s=3600;
 save(dir,"instrument-hour",&m,&s);
 m.imu_quiet_s=2*86400+23*3600;
 save(dir,"instrument-days",&m,&s);
 m.imu_quiet_s=754;
 assert(frame[39*160+20]==R2_UI_COLOR_WHITE);
 assert(frame[30*160+24]==R2_UI_COLOR_SKY&&frame[48*160+24]==R2_UI_COLOR_EARTH);
 s.top=0;
 for(int face=-100;face<=100;face+=200){
  s.face=face;
  save(dir,face>0?"instrument-flat":"instrument-down",&m,&s);
  for(int y=-24;y<=24;y++)for(int x=-24;x<=24;x++){
   if(x*x+y*y>24*24)continue;
   unsigned ink=frame[(39+y)*160+39+x];
   assert(ink==(face>0?R2_UI_COLOR_EARTH:R2_UI_COLOR_SKY)||
          ink==R2_UI_COLOR_AMBER||ink==R2_UI_COLOR_BLACK);
  }
 }
 s.face=0;s.top=100;m.imu_quiet_s=0;
 m.map_position.received_us=m.clock.mono_us-R2_GPS_FRESH_US;
 m.clock.gga_age_us=R2_GPS_FRESH_US;m.clock.gsv_peak_dbhz=24;
 s.heading=0;s.activity=HT1_SETTLING;
 save(dir,"instrument-search",&m,&s);
 m.clock.gsv_at_s-=3;s.activity=HT1_NO_IMU;s.top=0;
 save(dir,"instrument-off",&m,&s);
 for(unsigned i=0;i<16;i++){s.heading=i+1;r2_ui_render(frame,&m,&s,now);}
}

static void preview_system(const char *dir,struct r2_ui_model m)
{
 struct r2_ui_status s={.page=R2_UI_SYSTEM_PAGE,.battery_level=HT1_BATTERY_HIGH};
 assert(r2_ui_next_page(R2_UI_LORA_PAGE)==R2_UI_SYSTEM_PAGE);
 assert(r2_ui_next_page(R2_UI_SYSTEM_PAGE)==R2_UI_MINIMAP_PAGE);
 assert(r2_ui_next_page(R2_UI_MINIMAP_PAGE)==R2_UI_INSTRUMENT_PAGE);
 assert(r2_ui_next_page(R2_UI_INSTRUMENT_PAGE)==0);
 preview_timing=(struct ht1_timing_diag){.state=HT1_TIMING_LIVE,.path=HT1_TIMING_GNSS};
 save(dir,"system-gnss",&m,&s);
 preview_timing=(struct ht1_timing_diag){0};
 m.profile_rc=true;
 save(dir,"system-wait",&m,&s);
 m.role=R2_UI_FOLLOWER;m.boundary_clock=true;m.authenticated_gm=true;
 m.ble_time_selected=true;m.ble_valid_until_us=(now+1000)*1000;m.time_relay_hops=2;
 m.relay_selected=true;
 memcpy(m.upstream_name,"TC-03",6);
 preview_timing=(struct ht1_timing_diag){.last_loss_ms=now-42000,.last_duration_ms=460,
  .losses=23,.external_losses=4,.internal_losses=1,.unknown_losses=18,
  .state=HT1_TIMING_LIVE,.path=HT1_TIMING_BLE,.last_cause=HT1_TIMING_CORRECTIONS};
 save(dir,"system-live",&m,&s);
 m.ble_time_selected=false;m.clock.valid=false;m.precision.map_valid=false;
 preview_timing.state=HT1_TIMING_LOST;
 preview_timing.last_loss_ms=now-2000;
 preview_timing.last_duration_ms=0;
 preview_timing.last_gap_flags=HT1_GAP_EVIDENCE_VALID|HT1_GAP_WINDOW|HT1_GAP_QUEUED|
  HT1_GAP_CAPTURE|HT1_GAP_DECODE|HT1_GAP_PARENT|HT1_GAP_ORIGINAL;
 save(dir,"system-loss",&m,&s);
 struct r2_ui_model backup=m;
 memcpy(backup.upstream_name,"TC-02",6);
 backup.lora=(struct r2_lora_view){.requested=true,.active=true,.sampled_us=now*1000,
  .until_us=(now+5000)*1000,.choice=RC8_SELECT_LORA,.state=RC8_AVAILABLE,
  .utc_us=36642750000LL,.time_valid=true,.context_known=true,.quality_known=true};
 assert(r2_ui_lora_primary(&backup,now)&&r2_ui_analog(&backup,now));
 save(dir,"system-lora",&backup,&s);
 preview_timing.last_cause=HT1_TIMING_INTERNAL;
 preview_timing.internal_losses=23;
 preview_timing.external_losses=0;
 preview_timing.unknown_losses=0;
 preview_timing.losses=23;
 s.battery_level=HT1_BATTERY_USB;
 save(dir,"system-fault",&m,&s);
}

static void verify_battery(const char *dir,struct r2_ui_model m)
{
 const int16_t raw[HT1_BATTERY_SAMPLES]={4095,2621,-25,2625,2619,2621,3450,2622};
 assert(ht1_battery_mv(raw)==3763);
 const unsigned nominal[]={0,3400,3650,3890,4120};
 for(unsigned i=HT1_BATTERY_LOW;i<=HT1_BATTERY_HIGH;i++){
  struct ht1_battery_filter f={0};
  ht1_battery_observe(&f,nominal[i],1000);
  assert(ht1_battery_recent(&f,1000)==i);
 }
 struct ht1_battery_filter f={0};
 ht1_battery_observe(&f,3810,1000);
 ht1_battery_observe(&f,3750,6000);
 assert(ht1_battery_recent(&f,6000)==HT1_BATTERY_LEVEL_3);
 ht1_battery_observe(&f,3600,11000);
 ht1_battery_observe(&f,4900,16000); /* Invalid sample interrupts confirmation. */
 ht1_battery_observe(&f,3600,21000);
 assert(ht1_battery_recent(&f,21000)==HT1_BATTERY_LEVEL_3);
 ht1_battery_observe(&f,3600,26000);
 assert(ht1_battery_recent(&f,26000)==HT1_BATTERY_LEVEL_2);
 assert(ht1_battery_recent(&f,46000)==HT1_BATTERY_UNKNOWN);
 f.sampled_ms=UINT32_MAX-10;
 assert(ht1_battery_recent(&f,20)==HT1_BATTERY_LEVEL_2);

 const char *names[]={"battery-unknown","battery-one","battery-two","battery-three",
                      "battery-four","battery-usb"};
 struct r2_ui_status s={0};
 for(unsigned i=HT1_BATTERY_UNKNOWN;i<=HT1_BATTERY_USB;i++){
  s.battery_level=(uint8_t)i;
  save(dir,names[i],&m,&s);
  if(i>=HT1_BATTERY_LOW&&i<=HT1_BATTERY_HIGH){
   for(unsigned bar=0;bar<HT1_BATTERY_HIGH;bar++){
    unsigned p=(HT1_BATTERY_Y+2)*R2_UI_WIDTH+HT1_BATTERY_X+2+bar*3;
    uint8_t on=i==HT1_BATTERY_LOW?R2_UI_COLOR_AMBER:R2_UI_COLOR_DIM;
    assert(frame[p]==(bar<i?on:R2_UI_COLOR_BEZEL));
   }
  }
 }
 const struct r2_ui_status screens[]={
  {0},{.page=1},{.page=1,.help=true},{.help=true},
  {.page=R2_UI_PRECISION_PAGE},{.page=R2_UI_SHADOW_PAGE},{.page=R2_UI_LORA_PAGE},
  {.page=R2_UI_MINIMAP_PAGE},
  {.menu.open=true},{.menu.open=true,.menu.ble=true},{.menu.open=true,.menu.lora=true},
 };
 static uint8_t baseline[R2_UI_FRAME_BYTES];
 for(unsigned i=0;i<sizeof screens/sizeof screens[0];i++){
  s=screens[i];
  r2_ui_render(baseline,&m,&s,now);
  s.battery_level=HT1_BATTERY_LOW;
  r2_ui_render(frame,&m,&s,now);
  assert(frame[(HT1_BATTERY_Y+2)*R2_UI_WIDTH+HT1_BATTERY_X+2]==R2_UI_COLOR_AMBER);
  for(unsigned y=0;y<R2_UI_HEIGHT;y++)for(unsigned x=0;x<R2_UI_WIDTH;x++)
   if(x<HT1_BATTERY_X||x>=HT1_BATTERY_X+HT1_BATTERY_W||
      y<HT1_BATTERY_Y||y>=HT1_BATTERY_Y+HT1_BATTERY_H)
    assert(frame[y*R2_UI_WIDTH+x]==baseline[y*R2_UI_WIDTH+x]);
 }
 assert(r2_ui_saver_allowed(&m,now));
 for(unsigned pos=0;pos<3;pos++){
  s=(struct r2_ui_status){.screensaver=true,.screensaver_position=pos};
  r2_ui_render(baseline,&m,&s,now);
  s.battery_level=HT1_BATTERY_USB;
  r2_ui_render(frame,&m,&s,now);
  assert(!memcmp(baseline,frame,sizeof frame));
 }
 s=(struct r2_ui_status){.page=R2_UI_MINIMAP_PAGE};
 m.ble_rx_requested=false;
 r2_ui_render(baseline,&m,&s,now);
 s.battery_level=HT1_BATTERY_USB;
 r2_ui_render(frame,&m,&s,now);
 assert(!memcmp(baseline,frame,sizeof frame));
}

static void rf_example(struct r2_ui_model *m)
{
 m->lamps[0]=1;m->lamps[1]=2;m->lamps[5]=1;m->lamps[7]=2;
 m->lora.state=RC8_AVAILABLE;m->lora.time_valid=true;m->lora.quality_known=true;m->lora.context_known=true;
 m->lora.until_us=130000000;m->lora.sampled_us=125000000;m->lora.utc_us=36642750002LL;
 m->rf_comparison=(struct r2_ui_rf_comparison){.sampled_us=125000000,.until_us=126000000,
  .delta_ns=-1840,.drift_ppb=42,.flags=R2_UI_RF_DELTA|R2_UI_RF_RATE};
}

static bool selected_text_lit(void)
{
 for(unsigned y=68;y<75;y++)for(unsigned x=88;x<153;x++)
  if(frame[y*R2_UI_WIDTH+x]==R2_UI_COLOR_GREEN)return true;
 return false;
}

static void preview_gm_status(const char *dir,struct r2_ui_model m,struct r2_ui_status s)
{
 const size_t gm_lamp=44*R2_UI_WIDTH+30,src_lamp=44*R2_UI_WIDTH+44;
 const size_t lr_lamp=44*R2_UI_WIDTH+58,rt_lamp=44*R2_UI_WIDTH+72;
 const size_t hot_lamp=44*R2_UI_WIDTH+118,fl_lamp=44*R2_UI_WIDTH+148;
 rf_example(&m);
 m.gm7_known|=R2_UI_GM7_HOT_SELECTED;
 m.precision.authorized=m.precision.correction_age_valid=m.precision.map_valid=m.precision.locked=false;
 s.page=1;
 save(dir,"ble-panel-gm",&m,&s);
 assert(frame[gm_lamp]==R2_UI_COLOR_WHITE&&frame[src_lamp]==R2_UI_COLOR_WHITE&&
        frame[lr_lamp]==R2_UI_COLOR_WHITE&&frame[rt_lamp]==R2_UI_COLOR_WHITE&&
        frame[hot_lamp]==R2_UI_COLOR_WHITE&&frame[fl_lamp]==R2_UI_COLOR_LCD);
 m.gm7_known&=~R2_UI_GM7_HOT_SELECTED;
 save(dir,"ble-panel-gm-no-hot",&m,&s);
 assert(frame[gm_lamp]==R2_UI_COLOR_WHITE&&frame[lr_lamp]==R2_UI_COLOR_WHITE&&
        frame[hot_lamp]==R2_UI_COLOR_LCD);
 m.lora.until_us=now*1000;
 m.pps_precision.rate_valid=m.source_eligible=false;
 m.queue_drops=1;
 r2_ui_render(frame,&m,&s,now);
 assert(frame[src_lamp]==R2_UI_COLOR_LCD&&frame[lr_lamp]==R2_UI_COLOR_LCD&&frame[rt_lamp]==R2_UI_COLOR_LCD&&
        frame[fl_lamp]==R2_UI_COLOR_RED);
 m.gm7_known|=R2_UI_GM7_HOT_SELECTED;
 m.profile_switching=true;
 r2_ui_render(frame,&m,&s,now);
 assert(frame[gm_lamp]==R2_UI_COLOR_LCD&&frame[hot_lamp]==R2_UI_COLOR_LCD);
 m.profile_switching=false;
 r2_ui_render(frame,&m,&s,now+2501);
 assert(frame[gm_lamp]==R2_UI_COLOR_LCD&&frame[hot_lamp]==R2_UI_COLOR_LCD);
}

static void assert_dial_bars(unsigned dial_x,unsigned bottom,unsigned bars)
{
 for(unsigned i=0;i<4;i++)
  assert(frame[(bottom-1)*R2_UI_WIDTH+dial_x+HT1_WATCH_BARS_X+i*4]==
         (i<bars?R2_UI_COLOR_BLUE:R2_UI_COLOR_BEZEL));
}

static void verify_watch_bars(const struct r2_ui_model *m,uint64_t at,unsigned bars)
{
 const struct r2_ui_status status={0};
 if(r2_ui_saver_allowed(m,at)){
  struct r2_ui_status saver={.screensaver=true,.screensaver_position=1};
  r2_ui_render(frame,m,&saver,at);
  assert_dial_bars(ht1_saver_x(1),HT1_SAVER_BARS_BOTTOM,bars);
 }
 r2_ui_render(frame,m,&status,at);
 assert_dial_bars(83,HT1_WATCH_BARS_BOTTOM,bars);
}

static void verify_watch_reception(struct r2_ui_model m)
{
 assert(r2_ui_face_locked(&m,now));
 m.ble_rx_age_ms=1000;
 m.lora=(struct r2_lora_view){.requested=true,.active=true,.sampled_us=now*1000,
  .rssi_valid=true,.rssi_half_dbm=-202,.rx_age_ms=R2_LORA_SIGNAL_HOLD_MS-600};
 assert(!r2_ui_lora_primary(&m,now));
 verify_watch_bars(&m,now,4);
 for(unsigned y=69;y<76;y++)for(unsigned x=87;x<104;x++)
  assert(frame[y*R2_UI_WIDTH+x]==R2_UI_COLOR_PANEL);
 verify_watch_bars(&m,now+499,4);
 verify_watch_bars(&m,now+500,2);
 m.ble_rx_age_ms=0;
 verify_watch_bars(&m,now+500,4);
 m.ble_rx_requested=false;
 verify_watch_bars(&m,now+599,2);
 verify_watch_bars(&m,now+600,0);

 m.lora.rx_age_ms=50;
 m.lora.choice=RC8_SELECT_LORA;
 m.ble_time_selected=false;
 m.ble_rx_requested=true;
 assert(r2_ui_lora_primary(&m,now));
 verify_watch_bars(&m,now,4);
 m.ble_rx_requested=false;
 m.lora.transmitter=true;
 verify_watch_bars(&m,now,0);
 m.lora.transmitter=false;
 m.lora.fault=true;
 verify_watch_bars(&m,now,0);

 m.clock.valid=m.precision.map_valid=false;
 m.ble_rx_requested=m.sync_attempt=true;
 m.ble_reception_valid=m.lora.requested=false;
 verify_watch_bars(&m,now,0);
 for(unsigned x=84;x<156;x++)assert(frame[44*R2_UI_WIDTH+x]==R2_UI_COLOR_PANEL);
}

static bool cyan_in_plot_half(unsigned low,unsigned high)
{
 for(unsigned y=17;y<66;++y)for(unsigned x=low;x<high;++x)
  if(frame[y*R2_UI_WIDTH+x]==R2_UI_COLOR_CYAN)return true;
 return false;
}

static void verify_scan_wrap(void)
{
 struct ht1_peer_scan scan={0};
 struct r2_ht1_peers heard={0};
 const uint32_t first=(UINT32_C(1)<<23)-128;
 ht1_scan_note(&scan,3,first,-60,0,0,false);
 ht1_scan_copy(&scan,&heard,first+256);
 assert(heard.peers[0].id==3&&heard.peers[0].seen_ms==first);
 ht1_scan_expire(&scan,first+R2_HT1_PEER_CACHE_MS-1);
 ht1_scan_copy(&scan,&heard,first+R2_HT1_PEER_CACHE_MS-1);
 assert(heard.peers[0].id==3);
 ht1_scan_expire(&scan,first+R2_HT1_PEER_CACHE_MS);
 ht1_scan_copy(&scan,&heard,first+R2_HT1_PEER_CACHE_MS);
 assert(!heard.peers[0].id);
}

static void verify_proximity(const char *dir,struct r2_ui_model m)
{
 verify_scan_wrap();
 const uint64_t start=now;
 const struct r2_ui_status s={.page=R2_UI_MINIMAP_PAGE,.battery_level=HT1_BATTERY_LEVEL_3};
 const struct r2_ui_model empty={0};
 /* IDs are synthetic keys from the public registry example. */
 struct ht1_peer_scan scan={0};
 struct r2_ht1_peers heard={0};
 ht1_scan_note(&scan,3,start,-60,0,0,true);
 ht1_scan_note(&scan,4,start,-79,0,0,false);
 ht1_scan_note(&scan,5,start,-88,2,R2_HT1_PEER_RELAY,false);
 ht1_scan_note(&scan,6,start,-73,1,R2_HT1_PEER_RELAY|R2_HT1_PEER_PUBLISHING,false);
 ht1_scan_note(&scan,0,start,-55,0,0,false);
 ht1_scan_note(&scan,4,start,127,0,0,false);
 ht1_scan_note(&scan,5,start,0,0,0,false);
 ht1_scan_note(&scan,7,start,-43,0,0,false);
 ht1_scan_copy(&scan,&heard,start);
 for(unsigned i=0;i<R2_HT1_PEERS;++i)assert(heard.peers[i].id==3+i);
 assert(heard.peers[1].rssi_dbm==-79&&heard.peers[2].depth==2);
 m.profile_rc=m.ble_rx_requested=m.ble_active=m.clock.valid=m.ble_time_selected=true;
 m.sampled_ms=start;m.ble_valid_until_us=(start+1000)*1000;
 m.time_relay_hops=0;
 m.lora=(struct r2_lora_view){0};
 m.proximity=(struct r2_ht1_proximity){.root=3,.parent=3,.relay_depth=1};
 struct r2_link_quality_view quality={.last_rx=start*1000,.samples=5,.received=78,
  .delivery_per_mille=977,.rssi_valid=true,.rssi_dbm=-60};
 r2_ui_reception(&m,&quality,start*1000);
 r2_ui_ht1_track(&m,&empty,start);
 assert(m.proximity.root==3&&!m.proximity.map_after_ms);
 m.proximity.peers=&heard;
 assert(!ht1_compass_page(&m,&s,now));
 save(dir,"proximity-direct",&m,&s);
 assert(frame[40*R2_UI_WIDTH+46]==R2_UI_COLOR_WHITE);
 assert(frame[72*R2_UI_WIDTH+6]==R2_UI_COLOR_PANEL);
 uint8_t loss_row[24];
 memcpy(loss_row,frame+73*R2_UI_WIDTH+132,sizeof loss_row);
 assert(cyan_in_plot_half(47,91)&&!cyan_in_plot_half(4,46));
 /* Update in reverse report order while a candidate filter is selected. */
 m.ble_min_hop=2;
 for(unsigned i=R2_HT1_PEERS;i>0;--i){
  const struct r2_ht1_peer *p=&heard.peers[i-1];
  ht1_scan_note(&scan,p->id,start+10,(int8_t)(p->rssi_dbm-2),p->depth,p->flags,false);
 }
 ht1_scan_copy(&scan,&heard,start+10);
 for(unsigned i=0;i<R2_HT1_PEERS;++i)assert(heard.peers[i].id==3+i);
 now=start+11;
 r2_ui_render(frame,&m,&s,now);
 assert(cyan_in_plot_half(47,91)&&!cyan_in_plot_half(4,46));
 assert(heard.peers[0].rssi_dbm==-60);
 struct r2_ui_model handoff=m;
 handoff.proximity.parent=6;
 r2_ui_render(frame,&handoff,&s,now);
 assert(!cyan_in_plot_half(47,91)&&cyan_in_plot_half(4,46));

 struct r2_ui_model lost=m;
 now=start+1000;lost.sampled_ms=now;
 lost.ble_local_holdover=true;lost.ble_valid_until_us=(now+1000)*1000;
 lost.lora=(struct r2_lora_view){.requested=true,.active=true,.sampled_us=now*1000,
  .choice=RC8_SELECT_LORA,.state=RC8_AVAILABLE,.until_us=(now+100000)*1000,
  .utc_us=36642750000LL,.time_valid=true,.quality_known=true,.context_known=true,
  .rssi_valid=true,.rssi_half_dbm=-172,.rx_age_ms=50,.link_samples=7,.link_rms_ns=1840};
 assert(r2_ui_lora_primary(&lost,now));
 r2_ui_ht1_track(&lost,&m,now);
 uint64_t deadline=now+90000;
 assert(lost.proximity.map_after_ms==deadline&&lost.proximity.root==3);
 lost.proximity.peers=&heard;
 assert(!ht1_compass_page(&lost,&s,now));
 save(dir,"proximity-roam",&lost,&s);
 assert(frame[72*R2_UI_WIDTH+6]==R2_UI_COLOR_BG);

 struct r2_ui_model still_lost=lost;
 still_lost.profile_switching=true;
 now=deadline-1;
 still_lost.sampled_ms=now;still_lost.lora.sampled_us=now*1000;
 still_lost.ble_local_holdover=still_lost.ble_time_selected=false;
 r2_ui_ht1_track(&still_lost,&lost,now);
 assert(still_lost.proximity.map_after_ms==deadline);
 r2_ui_render(frame,&still_lost,&s,now);
 assert(frame[40*R2_UI_WIDTH+46]==R2_UI_COLOR_WHITE);
 still_lost.profile_switching=false;
 ++now;
 r2_ui_render(frame,&still_lost,&s,now);
 uint8_t map[R2_UI_FRAME_BYTES];
 memcpy(map,frame,sizeof map);
 struct r2_ui_model off=still_lost;
 off.ble_rx_requested=false;
 r2_ui_ht1_track(&off,&still_lost,now);
 assert(!off.proximity.root&&!off.proximity.map_after_ms);
#ifdef R2_HT1_MINIMAP
 assert(ht1_compass_page(&still_lost,&s,now));
 assert(ht1_compass_page(&off,&s,now));
 struct r2_ui_status hidden=s;
 hidden.help=true;assert(!ht1_compass_page(&off,&hidden,now));
 hidden=s;hidden.menu.open=true;assert(!ht1_compass_page(&off,&hidden,now));
 hidden=s;hidden.screensaver=true;assert(!ht1_compass_page(&off,&hidden,now));
 hidden=s;hidden.screen_off=true;assert(!ht1_compass_page(&off,&hidden,now));
 hidden=s;hidden.page=0;assert(!ht1_compass_page(&off,&hidden,now));
#else
 assert(!ht1_compass_page(&off,&s,now));
#endif
 save(dir,"proximity-ble-off",&off,&s);
 assert(!memcmp(map,frame,sizeof map));
 off.proximity.map_after_ms=now+90000;
 r2_ui_render(frame,&off,&s,now);
 assert(!memcmp(map,frame,sizeof map));

 struct r2_ui_model enabled=still_lost;
 r2_ui_ht1_track(&enabled,&off,now);
 assert(enabled.proximity.map_after_ms==now+90000&&!enabled.proximity.root);
 r2_ui_render(frame,&enabled,&s,now);
 assert(frame[40*R2_UI_WIDTH+46]==R2_UI_COLOR_WHITE);

 now=start+17000;m.sampled_ms=now;m.ble_valid_until_us=(now+1000)*1000;
 m.proximity.parent=6;m.proximity.relay_depth=2;m.time_relay_hops=1;
 quality=(struct r2_link_quality_view){.last_rx=now*1000,.received=1,.rssi_valid=true,.rssi_dbm=-67};
 r2_ui_reception(&m,&quality,now*1000);
 r2_ui_ht1_track(&m,&lost,now);
 assert(!m.proximity.map_after_ms&&m.proximity.root==3);
 r2_ui_render(frame,&m,&s,now);
 assert(memcmp(loss_row,frame+73*R2_UI_WIDTH+132,sizeof loss_row));
 quality.samples=3;quality.delivery_per_mille=917;
 r2_ui_reception(&m,&quality,now*1000);
 /* The previous observations expired. A new authenticated timing report
  * can also enter without a preceding discovery advertisement. */
 ht1_scan_expire(&scan,now);
 ht1_scan_note(&scan,6,now,-67,1,R2_HT1_PEER_RELAY|R2_HT1_PEER_PUBLISHING,true);
 ht1_scan_copy(&scan,&heard,now);
 assert(heard.peers[0].id==6);
 m.proximity.peers=&heard;
 save(dir,"proximity-relay",&m,&s);
 assert(frame[72*R2_UI_WIDTH+6]==R2_UI_COLOR_PANEL);
 m.proximity.relay_depth=0;
 save(dir,"proximity-rx",&m,&s);
 m.profile_rc=false;m.scope_active=true;m.role=R2_UI_GM;
 m.proximity.peers=NULL;
 save(dir,"proximity-gm",&m,&s);
 assert(frame[40*R2_UI_WIDTH+46]==R2_UI_COLOR_WHITE);
 now=start;
}

#ifdef R2_HT1_MINIMAP
#ifdef R2_UI_PARTIAL_JOBS
static bool stop_chart(void *context,enum r2_ui_render_stage stage)
{
 unsigned *remaining=context;
 return stage!=R2_UI_RENDER_PIXELS || --*remaining!=0;
}

/* Refusing any chart checkpoint must leave the boundary pixel and all
 * subsequent scratch bytes untouched, including across row references. */
static void verify_chart_yields(const struct r2_ui_model *m,const struct r2_ui_status *s)
{
 for(unsigned portrait=0;portrait<2;portrait++){
  ht1_portrait=portrait;
  for(unsigned n=1;n<=HT1_MAP_H*R2_UI_WIDTH/80;n++){
   unsigned remaining=n+1; /* Initial render_full boundary precedes drawing. */
   memset(frame,0xff,sizeof frame);
   assert(!r2_ui_render_try(frame,m,s,now,stop_chart,&remaining));
   assert(!remaining);
   for(unsigned i=0;i<sizeof frame;i++)assert((frame[i]==0xff)==(i>=n*80-1));
  }
 }
 ht1_portrait=false;
}
#endif

static void verify_minimap(const char *dir,struct r2_ui_model m)
{
 assert(sizeof ht1_map_runs>0);
 const struct r2_ui_status status={.page=R2_UI_MINIMAP_PAGE};
 struct r2_ui_status s=status;
 m.ble_rx_requested=false;
 m.clock.fix_active=true;
 m.clock.mono_us=now*1000;
 m.map_position=(struct r2_position){.valid=true,.received_us=m.clock.mono_us-100000,
  .latitude_e7=HT1_MAP_LAT_E7+HT1_MAP_LAT_SPAN_E7/4,
  .longitude_e7=HT1_MAP_LON_E7+HT1_MAP_LON_SPAN_E7/8};
 m.lora=(struct r2_lora_view){.requested=true,.active=true,.sampled_us=now*1000,
  .until_us=(now+5000)*1000,.state=RC8_AVAILABLE,.utc_us=36642750002LL,
  .context_known=true,.time_valid=true,.quality_known=true,.link_samples=7,.link_rms_ns=1840,
  .rssi_valid=true,.rssi_half_dbm=-172,.rx_age_ms=50,.activity_kind=LP_FOLLOW,.activity_age_ms=50};
 const unsigned column=(HT1_MAP_LON_SPAN_E7+HT1_MAP_LON_SPAN_E7/8)*R2_UI_WIDTH/(2*HT1_MAP_LON_SPAN_E7);
 const unsigned marker=24*R2_UI_WIDTH+column;
 const unsigned tx=(HT1_MAP_H/2-4)*R2_UI_WIDTH+R2_UI_WIDTH/2;
 const unsigned tx_label=69*R2_UI_WIDTH+48;
 const unsigned bar=71*R2_UI_WIDTH+35;
 s.heading=3; /* North-east. */
#ifdef R2_UI_PARTIAL_JOBS
 verify_chart_yields(&m,&s);
#endif
 save(dir,"map-live",&m,&s);
 assert(frame[marker-4*R2_UI_WIDTH+4]==R2_UI_COLOR_CYAN);
 for(unsigned h=1;h<=16;h++){
  s.heading=h;
  r2_ui_render(frame,&m,&s,now);
  assert(frame[marker]==R2_UI_COLOR_CYAN);
  if(h==1)assert(frame[marker-6*R2_UI_WIDTH]==R2_UI_COLOR_CYAN);
  if(h==9)assert(frame[marker+6*R2_UI_WIDTH]==R2_UI_COLOR_CYAN);
 }
 s.heading=0;
 r2_ui_render(frame,&m,&s,now);
 assert(frame[marker]==R2_UI_COLOR_CYAN&&frame[tx]==R2_UI_COLOR_GREEN&&frame[bar]==R2_UI_COLOR_CYAN);
 assert(frame[tx_label]==R2_UI_COLOR_GREEN);
 struct r2_ui_model expiring=m;
 expiring.lora.rx_age_ms=R2_LORA_SIGNAL_HOLD_MS-500;
 expiring.lora.activity_age_ms=expiring.lora.rx_age_ms;
 r2_ui_render(frame,&expiring,&s,now+499);
 assert(frame[tx]==R2_UI_COLOR_GREEN);
 r2_ui_render(frame,&expiring,&s,now+500);
 assert(frame[tx]==R2_UI_COLOR_AMBER&&frame[70*R2_UI_WIDTH+4]==R2_UI_COLOR_AMBER);

 m.map_position.latitude_e7=HT1_MAP_LAT_E7+2*HT1_MAP_LAT_SPAN_E7;
 save(dir,"map-outside",&m,&s);
 assert(frame[marker]!=R2_UI_COLOR_CYAN&&frame[tx]==R2_UI_COLOR_GREEN);
 uint8_t outside[HT1_MAP_H*R2_UI_WIDTH];
 memcpy(outside,frame,sizeof outside);
 uint8_t range[10*R2_UI_WIDTH];
 memcpy(range,frame+67*R2_UI_WIDTH,sizeof range);

 m.clock.mono_us=m.map_position.received_us+R2_GPS_FRESH_US;
 m.map_position.latitude_e7=HT1_MAP_LAT_E7;
 save(dir,"map-no-fix",&m,&s);
 assert(!memcmp(outside,frame,sizeof outside));
 assert(memcmp(range,frame+67*R2_UI_WIDTH,sizeof range));

 m.clock.mono_us=now*1000;
 const struct r2_lora_view live=m.lora;
 m.lora.rx_age_ms=UINT32_MAX;
 m.lora.rssi_valid=false;
 m.lora.activity_age_ms=128000;
 m.lora.until_us=now*1000;
 save(dir,"map-no-radio",&m,&s);
 assert(frame[bar]!=R2_UI_COLOR_CYAN&&frame[tx]==R2_UI_COLOR_AMBER);
 assert(frame[tx_label]==R2_UI_COLOR_AMBER&&frame[70*R2_UI_WIDTH+4]==R2_UI_COLOR_AMBER);
 uint8_t timer_row[7][44];
 for(unsigned y=0;y<7;y++)memcpy(timer_row[y],frame+(69+y)*R2_UI_WIDTH,sizeof timer_row[y]);
 r2_ui_render(frame,&m,&s,now+1000);
 bool changed=false;
 for(unsigned y=0;y<7;y++)changed|=memcmp(timer_row[y],frame+(69+y)*R2_UI_WIDTH,sizeof timer_row[y])!=0;
 assert(changed&&frame[tx]==R2_UI_COLOR_AMBER);
 m.lora.activity_kind=0;
 r2_ui_render(frame,&m,&s,now);
 assert(frame[70*R2_UI_WIDTH+4]==R2_UI_COLOR_DIM);
 m.lora=live;
 r2_ui_render(frame,&m,&s,now);
 assert(frame[bar]==R2_UI_COLOR_CYAN&&frame[tx]==R2_UI_COLOR_GREEN);

 m.map_position.latitude_e7=HT1_MAP_LAT_E7-HT1_MAP_LAT_SPAN_E7;
 m.map_position.longitude_e7=HT1_MAP_LON_E7+HT1_MAP_LON_SPAN_E7;
 s.heading=6;
 r2_ui_render(frame,&m,&s,now);
 assert(frame[HT1_MAP_H*R2_UI_WIDTH-1]==R2_UI_COLOR_CYAN);
 assert(frame[(HT1_MAP_H+1)*R2_UI_WIDTH-1]==R2_UI_COLOR_MAP_DIVIDER);
 ++m.map_position.longitude_e7;
 r2_ui_render(frame,&m,&s,now);
 assert(!memcmp(outside,frame,sizeof outside));
}
#endif

int main(int argc,char **argv)
{
 assert(argc==2);
 const char *dir=argv[1];
 struct r2_ui_model m={.sampled_ms=125000,.unit="HT1-1",.platform_ready=true,.bt_ready=true,
  .scope_active=true,.ble_active=true,.ble_rx_supported=true,.ble_rx_requested=true,
  .profile_supported=true,.role=R2_UI_GM,.gm7_owner=true,.gm7_known=6,.gm7_at_ms=125000,
  .gm7_active_ms=75000,.gm7_pps_ms=113000,.gm_source_fresh=true,.gm_capable=true,
  .source_eligible=true,.precision_beat_hz=16,.temperature_valid=true,.temperature_qc=93,.gnss_dimension=3,
  .clock={.valid=true,.utc_us=36642750000LL,.source_available=true,.fix_active=true,
    .sats_used=18,.pps_present=true,.pps_age_us=100000,.gps_age_us=100000,
    .rx_age_us=50000,.gga_age_us=100000,.state=R2_TIME_SYNCED},
  .precision={.authorized=true,.map_valid=true,.fit_valid=true,.locked=true,
    .rms_valid=true,.rms_ns=63,.samples=64,.correction_age_valid=true,.correction_age_ms=40},
  .pps_precision={.epoch=1,.age_us=100000,.rate_valid=true,.samples=64,.prediction_rms_ns=100},
  .lora={.requested=true,.active=true},
  .tz={.id=2,.offset_min=-300},.tz_until_us=126000000};
 struct r2_ui_status s={.battery_level=HT1_BATTERY_HIGH};
 verify_battery(dir,m);
 preview_system(dir,m);
 r2_ui_holds_update(&s.holds,&m,now);
 assert(r2_ui_face_locked(&m,now));
 struct r2_ui_model pulse=m;
 assert(r2_ui_local_pulse(&pulse,now)&&!r2_ui_local_pulse(&pulse,now+150));
 pulse.clock.fix_active=false;
 assert(!r2_ui_local_pulse(&pulse,now));
 verify_regions(&pulse,&s);
 pulse.clock.fix_active=true;
 pulse.clock.input_error=-1;
 assert(!r2_ui_local_pulse(&pulse,now));
 pulse.clock.input_error=0;
 pulse.ble_time_selected=true;
 pulse.ble_valid_until_us=now*1000;
 assert(!r2_ui_ble_current(&pulse,now)&&r2_ui_local_pulse(&pulse,now));
 pulse.clock.pps_present=false;
 assert(!r2_ui_local_pulse(&pulse,now));
 save(dir,"clock-gm",&m,&s);
 s.help=true;save(dir,"clock-key",&m,&s);s.help=false;
 verify_regions(&m,&s);
 preview_gm_status(dir,m,s);
 s.page=R2_UI_PRECISION_PAGE;
 m.gm7_known|=R2_UI_GM7_HOT_SELECTED;
 save(dir,"precision-active",&m,&s);
 assert(selected_text_lit());
 r2_ui_render(frame,&m,&s,now+2501);
 assert(!selected_text_lit());
 m.gm7_known&=~R2_UI_GM7_HOT_SELECTED;
 save(dir,"precision-active-no-hot",&m,&s);
 assert(!selected_text_lit());

 m.role=R2_UI_FOLLOWER;
 m.authenticated_gm=true;
 m.follower_pps_valid=true;
 m.local_hot_standby=true;
 m.gm7_known=5;
 m.gm7_hot_ms=83000;
 m.face_lock_until_us=126000000;
 m.face_rms_ns=63;
 m.ble_reception_valid=true;
 m.ble_delivery_per_mille=975;
 strcpy(m.root_name,"TC-03");
 r2_ui_select_ble_time(&m,36642750000LL,125000000,125000000,126000000,true);
 r2_ui_holds_update(&s.holds,&m,now);
 save(dir,"precision-hot",&m,&s);
 s.page=0;
 save(dir,"clock-hot",&m,&s);

 s.page=1;
 rf_example(&m);
 const size_t pps_lamp=44*R2_UI_WIDTH+87;
 const size_t fix_lamp=44*R2_UI_WIDTH+105;
 r2_ui_render(frame,&m,&s,now);
 uint8_t pps_on=frame[pps_lamp];
 uint8_t fix_on=frame[fix_lamp];
 struct r2_ui_model panel_pps=m;
 panel_pps.clock.fix_active=false;
 save(dir,"ble-panel-pps-wait",&panel_pps,&s);
 assert(frame[pps_lamp]==pps_on); /* Physical PPS remains visible while GNSS acquires. */
 assert(frame[fix_lamp]!=fix_on);
 panel_pps.clock.fix_active=true;
 panel_pps.ble_valid_until_us=now*1000;
 r2_ui_render(frame,&panel_pps,&s,now);
 assert(frame[pps_lamp]==pps_on);
 panel_pps.clock.pps_age_us=R2_PPS_FRESH_US;
 r2_ui_render(frame,&panel_pps,&s,now);
 assert(frame[pps_lamp]!=pps_on);
 r2_ui_ht1_rf_scope(1,1);
 save(dir,"ble-panel",&m,&s);
 m.ble_valid_until_us=now*1000;
 m.rf_comparison.until_us=now*1000;
 now+=500;
 save(dir,"ble-panel-held",&m,&s);
 uint8_t held_ble[48];
 memcpy(held_ble,frame+61*R2_UI_WIDTH+28,sizeof held_ble);
 now+=2499;
 m.sampled_ms=now;
 r2_ui_render(frame,&m,&s,now);
 assert(!memcmp(held_ble,frame+61*R2_UI_WIDTH+28,sizeof held_ble));
 ++now;
 m.sampled_ms=now;
 r2_ui_render(frame,&m,&s,now);
 assert(memcmp(held_ble,frame+61*R2_UI_WIDTH+28,sizeof held_ble));
 now-=3000;
 m.sampled_ms=now;
 m.ble_valid_until_us=126000000;
 r2_ui_ht1_rf_scope(1,2);
 m.rf_comparison.until_us=125000000;
 save(dir,"ble-panel-expired",&m,&s);
 s.help=true;
 save(dir,"ble-key",&m,&s);
 s.help=false;
 s.page=0;

 m.profile_rc=m.boundary_clock=m.relay_selected=m.rc_serving_clients=true;
 m.time_relay_hops=1;
 strcpy(m.upstream_name,"TC-03");
 verify_regions(&m,&s);
 save(dir,"clock-rc",&m,&s);
 assert_dial_bars(83,HT1_WATCH_BARS_BOTTOM,4);
 assert(r2_ui_saver_allowed(&m,now));
 struct r2_ui_status saver=s;
 saver.screensaver=true;
 const char *saver_frames[]={"saver-left","saver-center","saver-right"};
 for(unsigned pos=0;pos<3;pos++){
  saver.screensaver_position=pos;
  save(dir,saver_frames[pos],&m,&saver);
  assert_dial_bars(ht1_saver_x(pos),HT1_SAVER_BARS_BOTTOM,4);
  verify_regions(&m,&saver);
 }
 struct r2_ui_model longest=m;
 strcpy(longest.upstream_name,"PARENT08");
 struct r2_ui_status switching=s;
 switching.battery_level=HT1_BATTERY_LOW;
 switching.profile_flash_until=now+850; /* 125000 ms falls in the on phase. */
 save(dir,"battery-profile-switch",&longest,&switching);
 verify_watch_reception(m);
 s.page=R2_UI_PRECISION_PAGE;
 s.shadow=(struct r2_shadow_session_view){.state=R2_SHADOW_RUNNING,.active=true,.valid=true,
  .elapsed_ms=82900,.samples=72,.skipped=1,.mean_tenth_ns=-195,.p95_ns=31,.p99_ns=46,.max_ns=53,.rms_ns=24};
 save(dir,"precision-rc",&m,&s);
 struct r2_ui_model acquiring=m;
 acquiring.clock.fix_active=false;acquiring.clock.sats_used=0;acquiring.gnss_dimension=1;
 save(dir,"precision-rc-acq",&acquiring,&s);
 acquiring.clock.state=R2_TIME_PPS_HOLD;
 assert(r2_ui_local_pulse(&acquiring,now));
 save(dir,"precision-rc-hold",&acquiring,&s);
 acquiring.clock.state=R2_TIME_UNSET;
 acquiring.lora.choice=RC8_SELECT_LORA;
 acquiring.ble_time_selected=false;acquiring.ble_rx_requested=false;
 assert(r2_ui_lora_primary(&acquiring,now));
 save(dir,"precision-rc-lora",&acquiring,&s);
 acquiring.lora.choice=RC8_SELECT_NONE;acquiring.clock.pps_present=false;acquiring.pps_precision.epoch=0;
 acquiring.ble_rx_requested=true;
 save(dir,"precision-rc-no-pps",&acquiring,&s);
 s.page=R2_UI_SHADOW_PAGE;
 save(dir,"shadow-pps",&m,&s);
 save(dir,"shadow-pps-no-fix",&acquiring,&s);
 struct r2_ui_status full=s;
 full.shadow.state=R2_SHADOW_FULL;
 full.battery_level=HT1_BATTERY_LEVEL_3;
 save(dir,"battery-shadow-full",&m,&full);
 s.menu=(struct r2_ui_menu){.open=true,.item=R2_MENU_LORA,.seconds=4};
 save(dir,"menu-rc",&m,&s);
 s.menu.item=R2_MENU_SETTINGS;save(dir,"menu-settings-entry",&m,&s);
 s.menu.settings=HT1_SETTINGS;s.menu.item=0;save(dir,"menu-settings",&m,&s);
 s.menu.choice[HT1_ZONE_ID]=2;s.menu.choice[HT1_HOUR]=12;
 s.menu.settings=HT1_TZ;save(dir,"menu-timezone",&m,&s);
 s.menu.settings=HT1_GROUP;s.menu.item=10;save(dir,"menu-zones",&m,&s);
 s.menu.settings=HT1_ZONE;s.menu.group=ht1_zone_index(2)/10;s.menu.item=ht1_zone_index(2)%10;
 save(dir,"menu-city",&m,&s);
 s.menu.settings=HT1_OFFSET;s.menu.item=24;save(dir,"menu-offset",&m,&s);
 s.menu.choice[HT1_GPS_OFF]=s.menu.choice[HT1_SYNC]=1;
 s.menu.settings=HT1_SETTINGS;s.menu.item=2;save(dir,"menu-sync",&m,&s);
 preview_runtime=HT1_FORCE_GNSS|HT1_FORCE_PPS;
 save(dir,"menu-forced",&m,&s);
 preview_runtime=0;
 s.menu.settings=HT1_SAVER;s.menu.item=2;save(dir,"menu-saver",&m,&s);
 s.menu.settings=HT1_OFF;s.menu.item=HT1_NEVER;save(dir,"menu-display",&m,&s);
 s.menu.item=HT1_BACK;save(dir,"menu-display-back",&m,&s);
 s.menu.settings=HT1_ROOT;
 s.menu.item=R2_MENU_BLE;save(dir,"menu-ble",&m,&s);
 s.menu.ble=true;s.menu.item=R2_BLE_RX;save(dir,"ble-menu-auto",&m,&s);
 m.ble_min_hop=2;s.menu.item=R2_BLE_HOP3;s.menu.hold_percent=54;save(dir,"ble-menu-hop",&m,&s);
 m.ble_rx_requested=false;s.menu.item=R2_BLE_RX;s.menu.hold_percent=0;save(dir,"ble-menu-off",&m,&s);
 m.ble_rx_requested=true;m.ble_min_hop=0;s.menu.ble=false;
 s.menu.lora=true;s.menu.item=R2_MENU_MODE;
 save(dir,"menu-lora-rc",&m,&s);
 m.profile_rc=false;
 s.menu.item=R2_MENU_POWER;s.menu.hold_percent=55;
 save(dir,"menu-lora-gm",&m,&s);
 s.menu.open=false;
 s.page=R2_UI_LORA_PAGE;
 m.lora.link_samples=7;m.lora.link_rms_ns=1840;
 save(dir,"lora-rx",&m,&s);
 struct r2_ui_status usb=s;
 usb.battery_level=HT1_BATTERY_USB;
 save(dir,"battery-lora-usb",&m,&usb);
#ifdef R2_HT1_MINIMAP
 verify_minimap(dir,m);
#else
 s.page=R2_UI_MINIMAP_PAGE;
 struct r2_ui_model map_off=m;map_off.ble_rx_requested=false;
 save(dir,"map-not-loaded",&map_off,&s);
 s.page=R2_UI_LORA_PAGE;
#endif
 preview_instrument(dir,m);
 verify_proximity(dir,m);
 m.lora.transmitter=true;
 m.lora.active=false;
 save(dir,"lora-tx",&m,&s);
 m.lora=(struct r2_lora_view){0};
 s.page=0;
 m.sync_attempt=true;m.scope_active=false;m.clock.valid=false;m.follower_pps_valid=false;
 m.precision.map_valid=false;
 save(dir,"clock-sync",&m,&s);
 m.profile_rc=m.boundary_clock=true;
 m.rc_serving_clients=m.ble_time_selected=false;
 m.tz=(struct r2_tz){.id=2,.offset_min=-360};
 save(dir,"clock-zone-wait",&m,&s);
 m.ble_valid_until_us=now*1000+500000;
 m.coarse_valid=true;m.coarse_at_us=now*1000;m.coarse_utc_us=INT64_C(1796929642750000);
 int64_t coarse_utc;bool coarse;
 assert(r2_ui_display_time(&m,now,&coarse_utc,&coarse)&&coarse&&coarse_utc==(int64_t)m.coarse_utc_us);
 assert(!r2_ui_face_locked(&m,now)&&!r2_ui_saver_allowed(&m,now));
 assert(!r2_ui_display_time(&m,now+500,&coarse_utc,&coarse));
 save(dir,"clock-rc-coarse",&m,&s);
 struct r2_ui_zone_cache empty_zone={0};struct r2_ui_tile_view coarse_tile;
 static uint8_t coarse_frame[R2_UI_FRAME_BYTES];
 assert(r2_ui_tile_render(coarse_frame,&m,&s,now,R2_UI_TILE_TIME,&empty_zone,&coarse_tile,NULL,NULL));
 assert(coarse_tile.valid&&coarse_tile.coarse&&!coarse_tile.analog);
 for(unsigned y=HT1_TIME_Y;y<HT1_TIME_Y+HT1_TIME_H;y++)
  assert(!memcmp(coarse_frame+y*R2_UI_WIDTH,frame+y*R2_UI_WIDTH,HT1_TIME_W));
 m.coarse_valid=false;
 m.clock.pps_present=false;m.sync_attempt=false;
 m.clock.fix_active=false;m.clock.sats_used=0;
 now+=3000;
 save(dir,"clock-stale",&m,&s);
 m.sampled_ms=now;m.ble_active=m.ble_rx_requested=m.ble_time_selected=false;
 m.profile_rc=true;m.lora=(struct r2_lora_view){.requested=true,.active=true,
  .state=RC8_EXPIRED,.display_acquiring=true,.display_until_us=UINT64_MAX,
  .sampled_us=now*1000,.utc_us=36642750000LL,.context_known=true,.link_samples=3,
  .rssi_valid=true,.rssi_half_dbm=-172,.rx_age_ms=6000,.fit_span_ms=60000};
 save(dir,"clock-lora-acq",&m,&s);
 m.lora.display_acquiring=false;m.lora.display_held=true;
 m.lora.rssi_valid=false;
 m.lora.rx_age_ms=40000;
 save(dir,"clock-lora-hold",&m,&s);
 return 0;
}
