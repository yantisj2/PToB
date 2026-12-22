/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include <assert.h>
#include <string.h>
#define HT1_TIMER_FIXTURE
#include "ui.h"
static uint32_t words[1024];
static bool program(unsigned slot,uint32_t value){return false;}
#include "../../t096/src/ht1_preferences.c"
#include "../../t096/src/ui_render.c"
void ht1_timing_diag_snapshot(struct ht1_timing_diag *out){*out=(struct ht1_timing_diag){0};}

int main(void){
 struct r2_ui_model m={.sampled_ms=1,.profile_rc=true,.tz={1,0},.tz_until_us=9000};
 uint8_t c[HT1_PREFS]={[HT1_MANUAL]=1,[HT1_ZONE_ID]=2,[HT1_HOUR]=12};
 static const char *const expected[]={
#include "expected.inc"
 };
 for(unsigned i=0;i<HT1_ZONE_COUNT;i++){
  assert(!strcmp(ht1_city(i),expected[ht1_zone_order[i]-1]));
  if(i)assert(strcmp(ht1_city(i-1),ht1_city(i))<0);
 }
 int64_t utc=INT64_C(1772956800000000),shown;
 ht1_publish_settings(c);
 assert(!strcmp(r2_ui_clock_zone(&m,1,utc-1,&shown),"CST")&&shown==utc-1-INT64_C(21600000000));
 assert(!strcmp(r2_ui_clock_zone(&m,1,utc,&shown),"CDT")&&shown==utc-INT64_C(18000000000));
 for(unsigned i=1;i<=119;i++){
  c[HT1_ZONE_ID]=i;ht1_publish_settings(c);
  uint8_t flags;struct r2_tz z=r2_ui_display_zone(&m,1,utc,&flags);
  assert(z.id==i&&(flags&R2_UI_TZ_LOCAL_VALID)&&(flags&R2_UI_TZ_CALENDAR));
 }
 c[HT1_FIXED]=1;
 for(int hour=-12;hour<=12;hour++){
  c[HT1_HOUR]=hour+12;ht1_publish_settings(c);
  struct r2_ui_zone_cache cache={.until_us=UINT64_MAX};
  cache.zone=r2_ui_display_zone(&m,1,utc,&cache.flags);
  assert(!(cache.flags&R2_UI_TZ_CALENDAR));
  r2_ui_clock_zone(&m,1,utc,&shown);assert(shown==utc+hour*INT64_C(3600000000));
  tile_zone(&cache,&m,1,utc,&shown);assert(shown==utc+hour*INT64_C(3600000000));
 }
 c[HT1_MANUAL]=0;ht1_publish_settings(c);
 assert(!strcmp(r2_ui_clock_zone(&m,1,utc,&shown),"UTC")&&shown==utc);
 puts("PASS HT1 automatic, named DST transition, all calendar IDs and full/tile UTC offsets");
}
