#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include "../src/ui_service.c"
int main(int argc,char **argv){
 assert(argc==2);mode=atoi(argv[1]);
 if(mode==56){
  status.ready=true;assert(!r2_ui_page(1));assert(r2_ui_rf_requested());
  status.help=true;assert(!r2_ui_rf_requested());status.help=false;
  status.menu.open=true;assert(!r2_ui_rf_requested());status.menu.open=false;
  status.screensaver=true;assert(!r2_ui_rf_requested());status.screensaver=false;
  status.stopped=true;assert(!r2_ui_rf_requested());status.stopped=false;
  status.ready=false;assert(!r2_ui_rf_requested());status.ready=true;
  assert(!r2_ui_page(0));assert(!r2_ui_rf_requested());
 }
 else if(mode==52){
  for(unsigned profile=0;profile<2;profile++)for(unsigned page=2;page<=R2_UI_SHADOW_PAGE;page+=R2_UI_SHADOW_PAGE-R2_UI_PRECISION_PAGE){
   shadow_session=(struct r2_shadow_session){0};witness_enabled=false;fake_now=1000;
   struct r2_ui_model m={.sampled_ms=1000,.gm_capable=true,.gm_cold=!profile,.profile_rc=profile,
    .scope_active=true,.profile_supported=true,.role=R2_UI_FOLLOWER,
    .clock={.pps_present=true,.fix_active=true},.precision={.authorized=true,.map_valid=true}};
   r2_ui_publish(&m);status.ready=true;assert(!r2_ui_page(page));status.drawn_page=0;
   bool wanted=page==R2_UI_SHADOW_PAGE||profile;
   assert(r2_ui_shadow_requested()==wanted);shadow_tick(&model,&status,fake_now,true,(uint32_t)atomic_get(&context_flags),(uint32_t)atomic_get(&source_hint),control_serial);assert(!shadow_session.entered);
   status.drawn_page=page;shadow_tick(&model,&status,fake_now,true,(uint32_t)atomic_get(&context_flags),(uint32_t)atomic_get(&source_hint),control_serial);assert(shadow_session.entered==wanted);
   fake_now=2000;shadow_tick(&model,&status,fake_now,true,(uint32_t)atomic_get(&context_flags),(uint32_t)atomic_get(&source_hint),control_serial);assert(witness_enabled==wanted);
   if(wanted){assert(r2_shadow_session_begin(&shadow_session,fake_now,32000000,1,2));assert(shadow_session.active);}
   assert(!r2_ui_page(0));assert(!r2_ui_shadow_requested());shadow_tick(&model,&status,fake_now,true,(uint32_t)atomic_get(&context_flags),(uint32_t)atomic_get(&source_hint),control_serial);
   assert(!shadow_session.entered&&!shadow_session.active&&!witness_enabled);
  }
  /* Existing serving-GM guard is preserved: no independent upstream map. */
  struct r2_ui_model m={.sampled_ms=2000,.scope_active=true,.profile_supported=true,.role=R2_UI_GM};
  r2_ui_publish(&m);assert(!r2_ui_page(R2_UI_SHADOW_PAGE));status.drawn_page=R2_UI_SHADOW_PAGE;assert(!r2_ui_shadow_requested());
  shadow_tick(&model,&status,fake_now,true,(uint32_t)atomic_get(&context_flags),(uint32_t)atomic_get(&source_hint),control_serial);assert(!witness_enabled&&shadow_session.state==R2_SHADOW_GM);
 }
 else if(mode==0){r2_ui_stop();r2_ui_start();assert(!entry&&!init_calls&&!r2_ui_close_result());}
 else{
  struct r2_ui_model m={.unit="TC-01",.profile_supported=mode>=14};r2_ui_publish(&m);if((mode>=8&&mode<14)||mode==24||mode>=26)assert(!r2_ui_page(R2_UI_SHADOW_PAGE));if(mode==16)assert(!r2_ui_page(3));if(mode>=35)assert(!r2_ui_page(mode==40?R2_UI_SYSTEM_PAGE:mode==41?0:mode==53?R2_UI_SHADOW_PAGE:2));if(mode==17||mode==54||mode==55)assert(!r2_ui_page(1));r2_ui_start();assert(entry&&priority==9);entry(NULL,NULL,NULL);
  if(mode==54)assert(input_help_at>=2000&&input_help_at<2050&&first_help>=input_help_at&&first_help<input_help_at+R2_UI_RF_INTERVAL_MS&&help_release_seen&&status.page==1&&!status.help&&!status.menu.open);
  if(mode==55){assert(input_help_at>=2000&&input_help_at<2050&&input_menu_at>=3000&&input_menu_at<3050);assert(first_help>=input_help_at&&first_menu>=input_menu_at&&first_help<first_menu&&first_help<input_menu_at&&first_menu<input_menu_at+250&&status.page==1&&!status.help&&status.menu.open);}
  if(mode==1)assert(!init_calls&&!frame_calls&&off_calls==1&&!r2_ui_close_result());
  if(mode==2){assert(init_calls==1&&frame_calls>=10&&off_calls==1&&!r2_ui_close_result());assert(starts[1]-starts[0]>=230&&starts[2]-starts[1]>=230&&starts[2]-starts[0]>=500);assert(status.buttons==2&&status.page==2&&!status.help&&!status.poweroff);}
  if(mode==14||mode==15){assert(status.menu.open&&!status.profile_toggles&&!status.help&&!status.poweroff&&status.page==0);assert(!r2_ui_take_profile_toggle());}
  if(mode==16){assert(first_saver>=300350&&first_saver<=300400&&saver_positions==7&&dim_seen&&awake_after_dim);assert(random_calls==2&&random_at[0]-first_saver>=30000&&random_at[0]-first_saver<=30020&&random_at[1]-random_at[0]>=29980&&random_at[1]-random_at[0]<=30020);assert(!status.screensaver&&status.brightness_percent==100&&status.page==3&&status.buttons==2&&!status.profile_toggles&&!status.poweroff&&status.menu.open&&status.menu.item==R2_MENU_POWER);}
  if(mode==17){assert(!first_saver&&frame_calls>=24);for(unsigned i=1;i<24;i++)assert(starts[i]-starts[i-1]>=R2_UI_RF_INTERVAL_MS-20&&starts[i]-starts[i-1]<=R2_UI_RF_INTERVAL_MS+20);}
  if(mode>=18&&mode<24){assert(first_saver>=300350&&dim_seen&&awake_after_dim&&!status.screensaver&&status.brightness_percent==100&&status.page==0);if(mode==19||mode==20||mode==22||mode==23)assert(r2_ui_face_locked(&model,fake_now));}
  if(mode==24)assert(!first_saver&&!dim_seen&&!status.screensaver&&status.brightness_percent==100&&status.page==R2_UI_SHADOW_PAGE&&status.shadow.samples>=600&&status.shadow.elapsed_ms>=600000&&!status.shadow.missing);
  if(mode==25)assert(first_saver&&dim_seen&&awake_after_dim&&!status.screensaver&&status.page==R2_UI_SHADOW_PAGE&&status.shadow.samples>=3);
  if(mode>=26&&mode<34){
   assert(status.shadow.samples>=3&&status.shadow.warmup>=11&&shadow_session.start_tick>=UINT64_C(12000000)*16);
   if(mode==26)assert(status.shadow.max_ns==37&&status.shadow.mean_tenth_ns==-370&&status.shadow.p95_ns==37&&status.shadow.p99_ns==37);
   if(mode==27)assert(status.shadow.max_ns==500); /* Large post-start errors stay. */
   if(mode==28)assert(status.shadow.warmup_resets&&status.shadow.warmup_skipped&&shadow_session.start_tick>=UINT64_C(19000000)*16);
   if(mode==29)assert(status.shadow.warmup_resets&&shadow_session.start_tick>=UINT64_C(18000000)*16);
   if(mode==30)assert(status.shadow.warmup_missing==1&&status.shadow.warmup_resets&&shadow_session.start_tick>=UINT64_C(19000000)*16);
   if(mode==31)assert(shadow_session.epoch==2&&shadow_session.start_tick>=UINT64_C(20000000)*16);
   if(mode==32||mode==33)assert(status.shadow.warmup_resets&&shadow_session.start_tick>=UINT64_C(18000000)*16);
  }
  if(mode==53)assert(status.shadow.session==1&&status.shadow.samples>=3&&status.shadow.warmup>=11&&status.shadow.rms_ns==37);
  if(mode==35)assert(!status.shadow.session&&!status.shadow.samples&&dim_seen&&first_saver);
  if(mode==39)assert(status.shadow.session==1&&status.shadow.samples>=3&&status.shadow.rms_ns==37&&!first_saver);
  if(mode==40)assert(first_saver&&dim_seen&&!status.shadow.samples);
  if(mode==41)assert(first_saver&&dim_seen&&awake_after_dim&&!status.screensaver&&status.page==R2_UI_SYSTEM_PAGE);
  if(mode==37)assert(status.shadow.session==1&&status.shadow.samples>=3);
  if(mode==36||mode==38)assert(!status.shadow.session&&!status.shadow.samples);
  if(mode==36)assert(status.holds.active_since&&fake_now/1000-status.holds.active_since>=300&&first_saver);
  if(mode==7)assert(frame_calls>=3&&!buffer_changed&&status.frames>=2&&!r2_ui_close_result());
  if(mode==4||mode==5)assert(status.menu.open&&!status.help&&!status.poweroff&&status.buttons==1);
  if(mode==3)assert(frame_calls==1&&off_calls==1&&r2_ui_close_result()==-EAGAIN&&status.error==-ETIMEDOUT&&status.buttons==2&&!buffer_changed);
  if(mode==6)assert(frame_calls==1&&status.menu.open&&!status.help&&!status.poweroff&&!buffer_changed&&r2_ui_close_result()==-EAGAIN&&status.error==-ETIMEDOUT);
  if(mode>=8&&mode<14){assert(!status.shadow.active&&!r2_ui_close_result());
   if(mode==8)assert(status.shadow.session==1&&status.shadow.samples>=3&&status.shadow.mean_tenth_ns==-370&&status.shadow.max_ns==37);
   if(mode==9||mode==10||mode==12)assert(!status.shadow.session&&!status.shadow.samples);
   if(mode==11){assert(shadow_page_events==3);assert(status.shadow.session==1&&status.shadow.samples>=3&&status.shadow.elapsed_ms<12000);}
   if(mode==13)assert(!status.shadow.session&&!status.shadow.samples);
  }
 }
 puts("UI worker: 250ms/60ms cadence,5min idle/30s movement/50% brightness,wake consumes hold,truthful time loss,original input/close/DMA fences PASS");
}
