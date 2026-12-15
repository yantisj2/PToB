/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "ht1_timing_diag.h"

static bool system_right(uint8_t *fb,int y,const char *text,uint16_t ink)
{
 return label(fb,75-(int)strlen(text)*6,y,text,1,ink);
}

static const char *system_loss_reason(const struct ht1_timing_diag *d)
{
 switch(d->last_cause){
 case HT1_TIMING_ROAM: return "PARENT ROAM";
 case HT1_TIMING_SOURCE: return "GNSS LOST";
 case HT1_TIMING_SYNC_LOST: return "SYNC LOST";
 case HT1_TIMING_ADMISSION: return "JOIN FAILED";
 case HT1_TIMING_RENEWAL: return "LEASE ENDED";
 case HT1_TIMING_INTERNAL: return "DEVICE FAULT";
 case HT1_TIMING_CORRECTIONS: break;
 default: return "NO CAUSE YET";
 }
 uint32_t f=d->last_gap_flags;
 if(!(f&HT1_GAP_EVIDENCE_VALID))return "MAP EXPIRED";
 if(f&HT1_GAP_MAP_REFUSED)return "MAP REFUSED";
 if(f&HT1_GAP_FIT_WAIT)return "FIT WAIT";
 if(f&HT1_GAP_PAIR)return "PAIR STALLED";
 if(f&HT1_GAP_SOURCE_EXPIRED)return "SOURCE ENDED";
 if(f&(HT1_GAP_TIMESTAMP_AGE|HT1_GAP_FRESHNESS|HT1_GAP_NONMONOTONIC))return "STALE PAIR";
 if(f&HT1_GAP_FOLLOWUP)return "PAIR GAP";
 if(f&HT1_GAP_ORIGINAL)return "FOLLOWUP GAP";
 if(f&HT1_GAP_PARENT)return "INPUT GATE";
 if(f&HT1_GAP_DECODE)return "NO PARENT";
 if(f&HT1_GAP_QUEUED)return "DECODE GAP";
 return f&HT1_GAP_WINDOW?"NO FRAME":"NO RX WINDOW";
}

static void system_age(char text[16],uint64_t ms)
{
 uint32_t seconds=(uint32_t)(ms/1000);
 const char *unit="s";
 if(seconds>=86400){seconds/=86400;unit="d";}
 else if(seconds>=3600){seconds/=3600;unit="h";}
 else if(seconds>=60){seconds/=60;unit="m";}
 (void)snprintf(text,16,"%u%s",seconds,unit);
}

static bool t096_system(uint8_t *fb,const struct r2_ui_model *m,const ui_snapshot_t *s,uint64_t now)
{
 struct ht1_timing_diag d;
 R2_UI_OPTIONAL_CALL(ht1_timing_diag_snapshot(&d));
 bool live=d.state==HT1_TIMING_LIVE,lost=d.state==HT1_TIMING_LOST;
 bool lora=s->native_lora_source&&s->native_analog_eligible;
 bool held=!lora&&!live&&m->ble_local_holdover;
 bool estimate=s->native_depth_estimate;
 bool available=s->utc_valid&&(live||lora||held||estimate);
 bool local=!lora&&d.path==HT1_TIMING_GNSS;
 uint16_t ink=available?(held||estimate?C_AMBER:lora?C_CYAN:C_GREEN):lost?C_RED:C_AMBER;
 char text[16];

 R2_UI_BOOL_CALL(watch_panel(fb,1,13));
 R2_UI_BOOL_CALL(row_label7(fb,4,"SYSTEM",C_WHITE));
 R2_UI_BOOL_CALL(system_right(fb,4,m->profile_rc?"RC":"GM",C_DIM));
 R2_UI_BOOL_CALL(watch_panel(fb,17,34));
 if(available){
  const char *name=local?"LOCAL":lora||m->relay_selected?m->upstream_name:m->root_name;
  const char *kind=lora?"LORA":estimate?"EST":local?"GNSS":held?"HOLD":ble_source_label(s->native_time_relay_hops);
  R2_UI_BOOL_CALL(snprintf(text,sizeof text,"%.7s",*name?name:"--"));
  R2_UI_BOOL_CALL(row_label7(fb,23,text,C_WHITE));
  R2_UI_BOOL_CALL(system_right(fb,23,kind,ink));
  unsigned second=s->utc_second%86400u;
  R2_UI_BOOL_CALL(snprintf(text,sizeof text,"%02u:%02u:%02u",second/3600,second/60%60,second%60));
 }else{
  R2_UI_BOOL_CALL(row_label7(fb,23,lost?"TIMING LOST":"WAITING",ink));
  R2_UI_BOOL_CALL(snprintf(text,sizeof text,"--:--:--"));
 }
 R2_UI_BOOL_CALL(row_label7(fb,38,"UTC",C_DIM));
 R2_UI_BOOL_CALL(system_right(fb,38,text,available?C_WHITE:C_DIM));
 R2_UI_BOOL_CALL(row_label5(fb,59,"LOSS",C_DIM));
 if(d.losses){
  system_age(text,now>=d.last_loss_ms?now-d.last_loss_ms:0);
  R2_UI_BOOL_CALL(system_right(fb,59,text,C_WHITE));
  R2_UI_BOOL_CALL(row_label5(fb,72,system_loss_reason(&d),lost&&!lora?C_RED:C_AMBER));
  if(lost)R2_UI_BOOL_CALL(system_right(fb,85,"ONGOING",C_RED));
  else if(d.last_duration_ms){
   if(d.last_duration_ms<1000)R2_UI_BOOL_CALL(snprintf(text,sizeof text,"%ums",d.last_duration_ms));
   else system_age(text,d.last_duration_ms);
   R2_UI_BOOL_CALL(system_right(fb,85,text,C_WHITE));
  }
 }else R2_UI_BOOL_CALL(row_label5(fb,72,"NO LOSSES",C_WHITE));
 if(d.last_roam_ms&&d.last_cause!=HT1_TIMING_ROAM)R2_UI_BOOL_CALL(row_label5(fb,85,"ROAM",C_AMBER));
 R2_UI_BOOL_CALL(fill(fb,5,97,70,1,C_BEZEL));
 static const char *const names[]={"LOSSES","INPUT","DEVICE","UNKNOWN"};
 const uint16_t counts[]={d.losses,d.external_losses,d.internal_losses,d.unknown_losses};
 for(unsigned i=0;i<4;i++){
  int y=105+(int)i*13;
  R2_UI_BOOL_CALL(row_label5(fb,y,names[i],C_DIM));
  R2_UI_BOOL_CALL(snprintf(text,sizeof text,"%u",(unsigned)counts[i]));
  R2_UI_BOOL_CALL(system_right(fb,y,text,counts[i]&&i>=2?(i==2?C_RED:C_AMBER):C_WHITE));
 }
 return true;
}
