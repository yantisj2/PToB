/* Copyright (c) 2026 Jonathan Yantis. MIT. Synthetic policy, not hardware proof. */
#include "pps_plan.h"
#include "pps_loss.h"
#include "pps_offer.h"
#include "source_monitor.h"
#include <assert.h>
#include <stdio.h>
static void test_local_hold(void){
 assert(!mhat_pps_urgent(1959999999));
 assert(mhat_pps_urgent(1960000000));
 assert(mhat_pps_urgent(1999999999));
 assert(!mhat_pps_urgent(2000000000));
 const uint64_t t=UINT64_C(4294967290);
 struct r2_uc_clock o={.valid=true,.estimate=true,.capture_epoch=1,.discipline_tick=t,
  .session_until=t+3*MHAT_SLOT,.until_tick=t+200000*16,
  .origin={.root=1,.boot=2,.epoch=3,.issued=1,.expires=UINT64_C(10000000000)},
  .map={.effective=t,.anchor_tick=t,.anchor_ns=500000000,.age_us=100000,.generation=7,.continuous=true}};
 uint64_t end=mhat_output_deadline(&o),edge,second,utc;
 assert(end==t+1900000*16);
 struct r2_uc_clock stale=o;stale.valid=false;
 struct r2_uc_clock pin={0},fresh=stale;
 assert(!mhat_track_dip(&stale,&fresh,MHAT_SETTLING,8,t,&pin));
 assert(!mhat_track_dip(&o,&fresh,MHAT_SETTLING,7,t,&pin));
 assert(!mhat_track_dip(&o,&fresh,MHAT_SETTLING|MHAT_RF,8,t,&pin));
 assert(mhat_track_dip(&o,&fresh,MHAT_SETTLING,8,t,&pin)&&mhat_pps_offer_same(&o,&pin));
 fresh.map.generation++;fresh.map.effective=fresh.map.anchor_tick=fresh.discipline_tick=t+MHAT_SLOT;
 fresh.map.anchor_ns+=1000000000;fresh.until_tick+=MHAT_SLOT;
 assert(mhat_track_dip(&o,&fresh,MHAT_SETTLING,8,t+MHAT_SLOT,&pin));
 assert(!fresh.valid&&pin.valid&&pin.map.generation==8);
 assert(!mhat_track_dip(&o,&fresh,MHAT_SETTLING,8,fresh.until_tick,&pin));
 fresh.scope[0]++;assert(!mhat_track_dip(&o,&fresh,MHAT_SETTLING,8,t+MHAT_SLOT,&pin));fresh.scope[0]--;
 fresh.map.continuous=false;assert(!mhat_track_dip(&o,&fresh,MHAT_SETTLING,8,t+MHAT_SLOT,&pin));fresh.map.continuous=true;
 fresh.session_until++;assert(!mhat_track_dip(&o,&fresh,MHAT_SETTLING,8,t+MHAT_SLOT,&pin));fresh.session_until--;
 fresh.origin.boot++;assert(!mhat_track_dip(&o,&fresh,MHAT_SETTLING,8,t+MHAT_SLOT,&pin));fresh.origin.boot--;
 fresh.map.effective=fresh.map.anchor_tick=fresh.discipline_tick=end;
 fresh.until_tick=end+200000*16;fresh.map.anchor_ns+=900000000;
 assert(!mhat_track_dip(&o,&fresh,MHAT_SETTLING,8,end,&pin));
 assert(!mhat_keep_map(&stale,&stale,MHAT_EXPIRED,t+MHAT_SLOT));
 assert(!mhat_pps_plan(&stale,t+MHAT_SLOT,0,&edge,&second));
 assert(mhat_keep_map(&o,&stale,MHAT_EXPIRED,o.until_tick));
 assert(mhat_keep_map(&o,&stale,MHAT_EXPIRED,end-1));
 assert(!mhat_keep_map(&o,&stale,MHAT_EXPIRED,end));
 assert(!mhat_keep_map(&o,&stale,MHAT_SETTLING|MHAT_EXPIRED,o.until_tick));
 assert(!mhat_keep_map(&o,&stale,MHAT_RF|MHAT_EXPIRED,o.until_tick));
 assert(!mhat_keep_map(&o,&stale,MHAT_EXPIRED|MHAT_CONTEXT,o.until_tick));
 assert(!mhat_keep_map(&o,&stale,MHAT_FIT|MHAT_EXPIRED,o.until_tick));
 assert(!mhat_keep_map(&o,&stale,MHAT_CAPTURE,o.until_tick));
 stale.scope[0]++;assert(!mhat_keep_map(&o,&stale,MHAT_EXPIRED,o.until_tick));stale.scope[0]--;
 stale.origin.boot++;assert(!mhat_keep_map(&o,&stale,MHAT_EXPIRED,o.until_tick));stale.origin.boot--;
 stale.session_until++;assert(!mhat_keep_map(&o,&stale,MHAT_EXPIRED,o.until_tick));stale.session_until--;
 stale.capture_epoch++;assert(!mhat_keep_map(&o,&stale,MHAT_EXPIRED,o.until_tick));stale.capture_epoch--;
 stale.map.generation++;assert(!mhat_keep_map(&o,&stale,MHAT_EXPIRED,o.until_tick));
 /* Two valid local rises, neither is a fresh clock observation. */
 for(unsigned i=0;i<2;i++){
    uint64_t target=t+(MHAT_SLOT/2)+i*MHAT_SLOT;
    assert(!mhat_utc_at(&o,target,&utc));
    assert(mhat_pps_plan(&o,target-240000,i,&edge,&second)&&edge==target&&second==i+1);
    uint32_t age;assert(mhat_project(&o,edge,end,&utc,&age)&&age==600000+i*1000000);
 }
 assert(!mhat_pps_plan(&o,t+2*MHAT_SLOT,2,&edge,&second));
 assert(mhat_project(&o,end-16,end,&utc,NULL));
 assert(!mhat_project(&o,end-15,end,&utc,NULL));
 assert(!mhat_project(&o,end,end,&utc,NULL));
 o.session_until=t+8160000;
 assert(!mhat_pps_plan(&o,t+7800000,0,&edge,&second)); /* fall at session end */
 o.session_until=t+3*MHAT_SLOT;o.origin.expires=1010000000;
 /* A live-origin projection must fail exactly at source end. The pin
  * can finish on local UTC if the source was valid at hold entry. */
 assert(!mhat_project(&o,t+8160000,end,&utc,NULL));
 assert(mhat_pps_plan(&o,t+7800000,0,&edge,&second));
 o.origin.expires=700000000;
 assert(!mhat_pps_plan(&o,t+7800000,0,&edge,&second)); /* expired before hold */
 o.origin.expires=800000000;
 o.origin.utc_offset=1000000000000;
 assert(!mhat_project(&o,t+MHAT_SLOT,end,&utc,NULL));
 assert(mhat_pin_project(&o,t+MHAT_SLOT,end,&utc,NULL)&&utc==1001500000000ULL);
 assert(mhat_pps_plan(&o,t+23800000,1001,&edge,&second)&&second==1002);
 assert(!mhat_pin_project(&o,end,end,&utc,NULL));
 o.session_until=t+MHAT_SLOT;
 assert(!mhat_pin_project(&o,t+MHAT_SLOT,end,&utc,NULL));
 o.session_until=t+3*MHAT_SLOT;
 o.origin.utc_offset=INT64_MIN;assert(!mhat_pin_project(&o,t+MHAT_SLOT,end,&utc,NULL));
 o.origin.utc_offset=0;
 o.valid=false;assert(!mhat_pin_project(&o,t+MHAT_SLOT,end,&utc,NULL));o.valid=true;
 o.map.continuous=false;assert(!mhat_pin_project(&o,t+MHAT_SLOT,end,&utc,NULL));o.map.continuous=true;
 o.origin.expires=UINT64_C(10000000000);
 o.until_tick--;assert(mhat_output_deadline(&o)==o.until_tick);o.until_tick++;
 o.origin.hold_us=1000;assert(mhat_output_deadline(&o)==o.until_tick);o.origin.hold_us=0;
 o.map.continuous=false;assert(!mhat_pps_plan(&o,t+7800000,0,&edge,&second));o.map.continuous=true;
 o.map.anchor_ns=110000000; /* Second rise at 1.89 s and fall at 2 s total age */
 assert(!mhat_pps_plan(&o,t+1880000*16,1,&edge,&second));
 o.map.anchor_ns=110001000;
 assert(mhat_pps_plan(&o,t+1880000*16,1,&edge,&second));
}
int main(void){
 test_local_hold();
 /* No invented startup losses. Keep an incident after recovery, even
  * when no telemetry was sent during a multi-second outage. */
 struct mhat_loss loss={0};
 mhat_loss_check(&loss,100*MHAT_SLOT,1);
 assert(!loss.missed&&!loss.last_rise);
 const uint64_t base=UINT64_C(4294967290);
 mhat_loss_rise(&loss,base,2);
 mhat_loss_note(&loss,base+MHAT_SLOT/2,MHAT_RECHECK);
 assert(!loss.pending);
 mhat_loss_note(&loss,base+MHAT_SLOT-1,MHAT_CANCEL|MHAT_RF);
 mhat_loss_check(&loss,base+MHAT_SLOT+MHAT_TOLERANCE,3);
 assert(!loss.missed);
 mhat_loss_check(&loss,base+MHAT_SLOT+MHAT_TOLERANCE+1,3);
 assert(loss.missed==1&&loss.last_due==base+MHAT_SLOT&&loss.last_revision==3);
 assert(loss.last_flags==(MHAT_CANCEL|MHAT_RF));
 mhat_loss_note(&loss,base+4*MHAT_SLOT,MHAT_STALL);
 mhat_loss_rise(&loss,base+4*MHAT_SLOT,4);
 assert(loss.missed==3&&loss.run==0&&loss.longest==3&&loss.last_flags==MHAT_STALL);
 mhat_loss_rise(&loss,base+5*MHAT_SLOT,5);
 assert(loss.missed==3&&loss.last_revision==4);
 mhat_loss_check(&loss,base+7*MHAT_SLOT,6);
 assert(loss.missed==4&&loss.run==1&&loss.last_flags==MHAT_UNKNOWN);
 /* Require two steady final samples. A single bad sample while running
  * does not chatter the gate; sustained degradation requires a new pass. */
 struct rc_stream_sample window={0};
 for(unsigned i=0;i<7;i++)rc_stream_window(&window,1000);
 assert(!rc_stream_settled(&window));
 rc_stream_window(&window,500);
 assert(!rc_stream_settled(&window));
 rc_stream_window(&window,1000);assert(!rc_stream_settled(&window));
 rc_stream_window(&window,1000);assert(rc_stream_settled(&window));
 rc_stream_window(&window,0);assert(rc_stream_settled(&window));
 rc_stream_window(&window,0);assert(!rc_stream_settled(&window));
 for(unsigned i=0;i<8;i++)rc_stream_window(&window,950);
 assert(rc_stream_settled(&window));
 struct r2_link_quality q={.listening=true,.clock_seen=true,.at=1};
 rc_stream_observe(NULL,&window,&q,1,false,true,false,1001);
 assert(!rc_stream_settled(&window)&&!window.count);
 for(unsigned i=0;i<8;i++)rc_stream_window(&window,900);
 assert(rc_stream_settled(&window));
 q.listening=true;
 rc_stream_observe(NULL,&window,&q,1,false,true,true,300001);
 assert(!rc_stream_settled(&window)&&!window.count);
 /* Wrapper recovery cannot cut short native search + the longest trial. */
 assert(MHAT_CONTEXT_RECOVERY_MS*1000>RC_SEARCH_LIMIT_US+RC_STREAM_TRIAL_US);
 struct mhat_role_monitor monitor={0};
 struct r2_role_record report={.root=1,.root_boot=2,.sequence=10,.created_us=100,.valid_us=2000000,.source_epoch=1};
 assert(mhat_role_observe(&monitor,3,&report,1000,1001));
 assert(!mhat_role_observe(&monitor,3,&report,2000,2001));
 assert(monitor.row[0].received_us==1000);
 report.source_epoch++;report.sequence--;assert(!mhat_role_observe(&monitor,3,&report,2000,2001));
 report.sequence=11;assert(mhat_role_observe(&monitor,3,&report,2000,2001));
 report.root_boot++;report.sequence=1;assert(mhat_role_observe(&monitor,3,&report,3000,3001));
 report.sequence++;assert(!mhat_role_observe(&monitor,3,&report,3000,2003000));
 report.root_boot=2;report.sequence=10;assert(!mhat_role_observe(&monitor,3,&report,4000,4001));
 for(unsigned i=2;i<MHAT_ROLE_ROWS;i++){
  report.root_boot=10+i;report.sequence=1;assert(mhat_role_observe(&monitor,3,&report,5000+i,5001+i));
 }
 report.root_boot=99;assert(!mhat_role_observe(&monitor,3,&report,6000,6001));
 assert(monitor.capacity_refused==1);
 report.root_boot=2;report.sequence=10;assert(!mhat_role_observe(&monitor,3,&report,7000,7001));
 assert(monitor.row[0].received_us==2000);
 assert(mhat_pps_revision_current(1,1));
 assert(!mhat_pps_revision_current(1,2));
 /* A saturated snapshot cannot re-arm after a withdrawal at the same value. */
 assert(!mhat_pps_revision_current(UINT32_MAX,UINT32_MAX));
 assert(!mhat_pps_revision_current(UINT32_MAX-1,UINT32_MAX));
 assert(!mhat_pps_commit_ready(1,16000001));
 assert(mhat_pps_commit_ready(1,320001));
 assert(mhat_pps_commit_ready(1,48001));
 assert(!mhat_pps_commit_ready(1,48000));
 assert(!mhat_pps_commit_ready(UINT64_MAX,1));
 struct r2_uc_clock o={.valid=true,.capture_epoch=1,.until_tick=24000000,.session_until=32000000,
 .origin={.issued=1,.expires=3000000000,.utc_offset=1000000000000},
 .map={.effective=12000001,.anchor_tick=12000001,.anchor_ns=750000001,.generation=1,.continuous=true}};
 struct rc5_state state={.bound=true,.routes={.dynamic=true}};
 assert(rc5_lock_limit(&state)==300000);
 state.bound=false;assert(rc5_lock_limit(&state)==250000);
 state.bound=true;state.routes.dynamic=false;assert(rc5_lock_limit(&state)==250000);
 assert(mhat_correction_fresh(250000,49999000));
 assert(!mhat_correction_fresh(250000,49999001));
 assert(!mhat_correction_fresh(300000,0));
 assert(!mhat_correction_fresh(UINT32_MAX,UINT64_MAX));
 uint64_t edge,second,utc;
 o.map.continuous=false;assert(!mhat_pps_plan(&o,12000001,0,&edge,&second));o.map.continuous=true;
 /* A still-fresh rise at 290 ms cannot authorize a fall at 300 ms. */
 o.map.age_us=40000;assert(mhat_utc_at(&o,16000001,&utc));
 assert(!mhat_utc_at(&o,16160001,&utc));assert(!mhat_pps_plan(&o,12000001,0,&edge,&second));
 o.map.age_us=39999;assert(mhat_pps_plan(&o,12000001,0,&edge,&second));o.map.age_us=0;
 struct r2_uc_clock copy=o;
 assert(mhat_pps_offer_same(&o,&copy));
 copy.session_until--;assert(!mhat_pps_offer_same(&o,&copy));copy=o;
 copy.origin.utc_offset++;assert(!mhat_pps_offer_same(&o,&copy));copy=o;
 copy.origin.boot++;assert(!mhat_pps_offer_same(&o,&copy));copy=o;
 copy.scope[15]++;assert(!mhat_pps_offer_same(&o,&copy));copy=o;
 copy.map.phase_ns++;assert(!mhat_pps_offer_same(&o,&copy));copy=o;
 copy.map.generation++;assert(!mhat_pps_offer_same(&o,&copy));
 assert(mhat_pps_plan(&o,12000001,0,&edge,&second));assert(edge==16000001&&second==1001);
 assert(mhat_utc_at(&o,edge,&utc)&&utc>=1000999999968ULL&&utc<=1001000000032ULL);
 assert(!mhat_pps_plan(&o,12000001,second,&edge,&second));
 o.valid=false;assert(!mhat_pps_plan(&o,12000001,0,&edge,&second));o.valid=true;
 o.until_tick=15000000;assert(!mhat_pps_plan(&o,12000001,0,&edge,&second));o.until_tick=24000000;
 o.session_until=15000000;assert(!mhat_pps_plan(&o,12000001,0,&edge,&second));o.session_until=32000000;
 o.origin.expires=900000000;assert(!mhat_pps_plan(&o,12000001,0,&edge,&second));o.origin.expires=3000000000;
 /* The edge and its fall are valid even if the one-second endpoint is not.
  * A source-domain expiry must not discard the earlier valid crossing. */
 o.origin.expires=1100000000;
 assert(mhat_utc_at(&o,16000001,&utc));
 assert(mhat_utc_at(&o,16160001,&utc));
 assert(mhat_pps_plan(&o,15760001,0,&edge,&second));
 assert(edge==16000001&&second==1001);
 /* Never extend permission to fit the target or its ten-millisecond fall. */
 o.origin.expires=1005000000;
 assert(mhat_utc_at(&o,16000001,&utc));
 assert(!mhat_utc_at(&o,16160001,&utc));
 assert(!mhat_pps_plan(&o,15760001,0,&edge,&second));
 o.origin.expires=1000000000;
 assert(!mhat_pps_plan(&o,15760001,0,&edge,&second));
 o.origin.expires=3000000000;
 o.map.effective=13000000;assert(!mhat_pps_plan(&o,12000001,0,&edge,&second));o.map.effective=12000001;
 assert(!mhat_pps_plan(&o,15960001,0,&edge,&second));
 assert(!mhat_pps_plan(&o,UINT64_MAX-10,0,&edge,&second));
 o.origin.utc_offset=INT64_MIN;assert(!mhat_pps_plan(&o,12000001,0,&edge,&second));
 o.origin.utc_offset=1000000000000; o.map.ppb=150000;
 assert(mhat_pps_plan(&o,12000001,0,&edge,&second));
 assert(edge>16000001);assert(mhat_utc_at(&o,edge,&utc));assert(utc>=1000999999968ULL&&utc<=1001000000032ULL);
 o.map.ppb=-150000;assert(mhat_pps_plan(&o,12000001,0,&edge,&second));assert(edge<16000001);
 int64_t sum=0;unsigned early=0,late=0;
 o.map.ppb=0;
 for(unsigned fraction=0;fraction<125;fraction++){
  o.map.anchor_ns=750000001+fraction;
  assert(mhat_pps_plan(&o,12000001,0,&edge,&second));
  assert(mhat_utc_at(&o,edge,&utc));
  int64_t residual=(int64_t)utc-(int64_t)(second*UINT64_C(1000000000));
  assert(residual>=-32&&residual<=32);sum+=residual;
  early+=residual<0;late+=residual>0;
 }
 assert(early&&late&&sum>=-125&&sum<=125);
 puts("PPS phase, rate, deadline, stale-map and overflow checks passed (synthetic)");
}
