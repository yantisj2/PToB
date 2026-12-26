/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "ht1_timing_diag.h"

static bool ht1_system_right(uint8_t *fb,int y,const char *text,uint16_t ink)
{
 return ht1_label(fb,(ht1_portrait?75:153)-(int)strlen(text)*6,y,text,ink);
}

static const char *ht1_gap_stage(uint32_t flags)
{
 if(!(flags&HT1_GAP_EVIDENCE_VALID))return "MAP EXPIRED";
 if(flags&HT1_GAP_MAP_REFUSED)return "MAP REFUSED";
 if(flags&HT1_GAP_FIT_WAIT)return "FIT WAIT";
 if(flags&HT1_GAP_PAIR)return "PAIR NO UPDATE";
 if(flags&HT1_GAP_SOURCE_EXPIRED)return "SOURCE EXPIRED";
 if(flags&(HT1_GAP_TIMESTAMP_AGE|HT1_GAP_FRESHNESS|HT1_GAP_NONMONOTONIC))return "STALE CORRECTION";
 if(flags&HT1_GAP_FOLLOWUP)return "PAIR GAP";
 if(flags&HT1_GAP_ORIGINAL)return "FOLLOW-UP GAP";
 if(flags&HT1_GAP_PARENT)return "INPUT GATE";
 if(flags&HT1_GAP_DECODE)return "PARENT NOT SEEN";
 if(flags&HT1_GAP_QUEUED)return "CAPTURE / DECODE";
 return flags&HT1_GAP_WINDOW?"NO FRAME QUEUED":"NO WINDOW SEEN";
}

static bool ht1_system(uint8_t *fb,const struct r2_ui_model *m,
 const struct r2_ui_status *st,const ui_snapshot_t *s,uint64_t now)
{
 struct ht1_timing_diag diag;
 R2_UI_OPTIONAL_CALL(ht1_timing_diag_snapshot(&diag));
 const bool lost=diag.state==HT1_TIMING_LOST;
 const bool live=diag.state==HT1_TIMING_LIVE;
 const bool backup=s->native_lora_source&&s->native_analog_eligible;
 const bool held=!backup&&!live&&m->ble_local_holdover;
 const bool estimate=s->native_depth_estimate;
 const bool sourced=s->utc_valid&&(backup||held||live||estimate);
 uint16_t ink=sourced?(held||estimate?C_AMBER:backup?C_CYAN:C_GREEN):lost?C_RED:C_AMBER;
 R2_UI_BOOL_CALL(ht1_mast(fb,"STABILITY",m->profile_rc?"RC":"GM",C_DIM,st->battery_level));
 const bool p=ht1_portrait;
 R2_UI_BOOL_CALL(ht1_panel(fb,3,p?30:16,p?74:154,p?30:16));
 R2_UI_BOOL_CALL(inset_badge(fb,p?6:8,p?34:19,10,10,ink));
 if(sourced){
  const bool local=!backup&&diag.path==HT1_TIMING_GNSS;
  const char *name=local?"LOCAL":backup||m->relay_selected?m->upstream_name:m->root_name;
  const char *kind=backup?"LORA":estimate?"EST":local?"GNSS":held?"HOLD":ble_source_label(s->native_time_relay_hops);
  ui_rf_source_t utc={.second=s->utc_second,.available=true};
  R2_UI_BOOL_CALL(ht1_compact_metric(fb,p?19:23,p?36:21,*name?name:"--",7,C_WHITE));
  R2_UI_BOOL_CALL(ht1_compact_metric(fb,p?54:63,p?36:21,kind,4,ink));
  R2_UI_BOOL_CALL(ht1_compact_metric(fb,p?7:86,p?48:21,"UTC",3,C_DIM));
  R2_UI_BOOL_CALL(ht1_panel_time(fb,p?26:105,p?48:21,&utc,held||estimate));
 }else if(p){
  R2_UI_BOOL_CALL(ht1_label(fb,20,36,"TIMING",C_WHITE));
  R2_UI_BOOL_CALL(ht1_center(fb,0,80,48,lost?"LOST":"WAITING",ink));
 }else R2_UI_BOOL_CALL(ht1_label(fb,24,21,lost?"TIMING LOST":"WAITING FOR TIME",C_WHITE));

 if(diag.losses){
  static const char *const causes[]={
   [HT1_TIMING_SYNC_LOST]="BLE SYNC LOST",
   [HT1_TIMING_RENEWAL]="PERMIT EXPIRED",
   [HT1_TIMING_INTERNAL]="DEVICE FAULT",
   [HT1_TIMING_SOURCE]="GNSS SOURCE LOST",
   [HT1_TIMING_ROAM]="PARENT ROAM",
  };
  char age[14],duration[12];
  uint64_t seconds=now>=diag.last_loss_ms?(now-diag.last_loss_ms)/1000:0;
  unsigned recent=seconds>UINT32_MAX?UINT32_MAX:(unsigned)seconds;
  const char *unit="s";
  if(recent>=86400){recent/=86400;unit="d";}
  else if(recent>=3600){recent/=3600;unit="h";}
  else if(recent>=60){recent/=60;unit="m";}
  R2_UI_BOOL_CALL(snprintf(age,sizeof age,"%u%s AGO",recent,unit));
  R2_UI_BOOL_CALL(ht1_label(fb,p?5:8,p?64:36,"LAST LOSS",C_DIM));
  if(diag.last_roam_ms&&diag.last_cause!=HT1_TIMING_ROAM)
   R2_UI_BOOL_CALL(ht1_label(fb,p?5:65,p?74:36,"ROAM",C_AMBER));
  R2_UI_BOOL_CALL(ht1_system_right(fb,p?74:36,age,C_WHITE));
  const char *cause=diag.last_cause==HT1_TIMING_CORRECTIONS?ht1_gap_stage(diag.last_gap_flags):
   diag.last_cause<sizeof causes/sizeof causes[0]?causes[diag.last_cause]:NULL;
  uint16_t cause_ink=lost&&!backup?C_RED:C_AMBER;
  if(!cause)cause="CAUSE UNKNOWN";
  if(p){
   const char *split=strchr(cause,' ');
   if(strlen(cause)>12&&split){
    R2_UI_BOOL_CALL(ht1_compact_metric(fb,5,84,cause,(unsigned)(split-cause),cause_ink));
    cause=split+1;
   }
   if(strlen(cause)>11)R2_UI_BOOL_CALL(ht1_compact_metric(fb,5,94,cause,14,cause_ink));
   else R2_UI_BOOL_CALL(ht1_label(fb,5,94,cause,cause_ink));
  }else R2_UI_BOOL_CALL(row_label8(fb,46,cause,cause_ink));
  if(lost)R2_UI_BOOL_CALL(ht1_system_right(fb,p?104:46,"ONGOING",cause_ink));
  else if(diag.last_duration_ms){
   unsigned length=diag.last_duration_ms;
   const char *units="ms";
   if(length>=60000){length/=60000;units="m";}
   else if(length>=1000){length/=1000;units="s";}
   R2_UI_BOOL_CALL(snprintf(duration,sizeof duration,"%u%s",length,units));
   R2_UI_BOOL_CALL(ht1_system_right(fb,p?104:46,duration,C_WHITE));
  }
 }else R2_UI_BOOL_CALL(ht1_label(fb,p?2:8,p?83:41,diag.last_roam_ms?"PARENT ROAM":"NO LOSSES YET",C_DIM));

 R2_UI_BOOL_CALL(fill(fb,6,p?114:56,p?68:148,1,C_BEZEL));
 static const char *const keys[]={"LOSSES","INPUT","DEVICE","UNKNOWN"};
 const uint16_t counts[]={diag.losses,diag.external_losses,diag.internal_losses,diag.unknown_losses};
 for(unsigned i=0;i<sizeof counts/sizeof counts[0];i++){
  char count[6];
  int x=p?2+(int)(i%2)*38:4+(int)i*38;
  int y=p?118+(int)(i/2)*21:61;
  if(p?i%2:i)R2_UI_BOOL_CALL(fill(fb,x,y-1,1,16,C_BEZEL));
  int width=(int)strlen(keys[i])*5;
  R2_UI_BOOL_CALL(ht1_compact_metric(fb,x+(38-width)/2,y,keys[i],7,C_DIM));
  R2_UI_BOOL_CALL(snprintf(count,sizeof count,"%u",(unsigned)counts[i]));
  R2_UI_BOOL_CALL(ht1_center(fb,x,38,y+10,count,counts[i]&&i==2?C_RED:C_WHITE));
 }
 return true;
}
