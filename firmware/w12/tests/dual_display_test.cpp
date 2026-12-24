// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Actual native UI selection block, actual source freshness gates and state.
#include "sync_watchdog.hpp"
#include "rc9_time.hpp"
#include "dual_timing.hpp"
#include "bounded_log.hpp"
#include "display_second_deadline.hpp"
#include "../legacy/display.hpp"
#include <cassert>
#include <cstring>
uint64_t now=1000000,last_ui=1;
#ifdef PTOB_W12_PORTRAIT
#include "portrait_saver.hpp"
#include "portrait_hold.hpp"
w12::PortraitHold portrait_hold;
#include "lora_policy.hpp"
#include "portrait_menu.hpp"
#include "update_gate.hpp"
w12::PortraitSaver saver;
w12::PortraitMenu menu;
v12::UpdateGate update_gate;
uint8_t page=display_pages::Front;
bool shown_lora=false;
#include "actual_saver_loss.inc"
#endif
uint64_t micros(){return now;}
w12_lora_view radio;
uint64_t ticks(){return now*20;}
bool w12_fine_current(uint64_t* tick){*tick=ticks();return true;}
bool v12::ConsoleFrame::format(const char*,...){return true;}
void w12_lora_snapshot(w12_lora_view& out){out=radio;}
namespace v12 {struct R2Dashboard {static const char* name(uint64_t){return "ROOT";}};}
#ifdef PTOB_RC9
namespace v12 {Rc9Status child_demand;Rc9Status r2_rc9_status(){return child_demand;}}
#endif
void observe(const v12::R2Status& mesh){
 const auto source_now=micros();
 [[maybe_unused]] const bool ble_ready=w12::ble_locked(mesh,source_now);
#include "actual_display_observer.inc"
}
void apply(DisplayState& state,const v12::R2Status& mesh){
 [[maybe_unused]] uint64_t selected_utc=0,selected_at=0;
#include "actual_dual_display.inc"
#include "actual_saver_frame.inc"
}
void page_deadline(DisplayState& state,uint8_t page,uint64_t selected_at,uint64_t selected_utc,w12::DisplaySecondDeadline& ui_deadline){
#include "actual_page_deadline.inc"
}
int main([[maybe_unused]] int argc,[[maybe_unused]] char** argv){
 {DisplayState state;w12::DisplaySecondDeadline d;state.valid=true;state.lora_time_valid=true;state.lora_ui_phase=w12::LoRaUiPhase::Live;
  state.lora_sampled_us=now;state.lora_utc_us=1700000000250000;
  page_deadline(state,display_pages::LoraRx,now,1700000000900000,d);assert(d.deadline()==now+750000);
  page_deadline(state,display_pages::Front,now,1700000000900000,d);assert(d.deadline()==now+100000);
  state.lora_time_valid=false;state.lora_ui_phase=w12::LoRaUiPhase::Off;page_deadline(state,display_pages::LoraRx,now,1700000000900000,d);assert(d.deadline()==now+1000000);}

 radio.active=radio.requested=radio.time_valid=radio.metadata_known=radio.model_valid=true;
 radio.state=2;radio.emitter=1;radio.root=2;radio.root_boot=3;radio.source_epoch=4;
 radio.utc_us=1700000000000000;radio.sampled_us=now;radio.until_us=now+12000000;
 radio.edge_tick=radio.model_tick16=ticks()*4/5;radio.model_ns=radio.utc_us*1000;
 radio.capture_epoch=1;radio.link_samples=8;radio.link_rms_ns=123;
 v12::R2Status mesh;mesh.requested=true;
#ifdef R2_LORA_DUAL_PROFILE
 radio.mr=true;radio.gap_ms=42410;
 radio.watch_us=radio.utc_us;radio.watch_at=now;radio.predictions=1;radio.prediction_rms=10000;
 radio.state=1;radio.model_valid=false;
 DisplayState blocked;apply(blocked,mesh);assert(!blocked.lora_early);
 radio.prediction_rms=9999;
 DisplayState early;apply(early,mesh);
 assert(early.valid&&early.lora_early&&!early.precision_live&&early.lora_mr&&early.rms_ns==9999);
 assert(!early.lora_time_valid&&early.timing_source==DisplayState::Lora&&!std::strcmp(early.role,"ACQ"));
 radio.age_ms=radio.gap_ms;DisplayState expired;apply(expired,mesh);assert(!expired.lora_early);
 radio.age_ms=0;radio.mr=false;radio.sr=true;radio.fit_span_ms=29999;
 DisplayState sr;apply(sr,mesh);assert(sr.lora_sr&&!sr.lora_mr&&sr.lora_early&&sr.lora_ui_phase==w12::LoRaUiPhase::Training);
 radio.fit_span_ms=30000;
 DisplayState ready;apply(ready,mesh);assert(ready.lora_ui_phase==w12::LoRaUiPhase::FitWait);
 radio.state=2;radio.model_valid=true;
#endif
 observe(mesh);
#ifdef PTOB_RC9
 v12::child_demand.client_until_us=now+360000000;v12::child_demand.clients=1;
#endif
 DisplayState s;apply(s,mesh);
 assert(w12::dual_timing_segment(ticks()).at(ticks())==radio.model_ns+4500);
 assert(s.precision_lora&&s.precision_live&&s.rms_ns==123&&s.lora_link_samples==8&&s.timing_source==DisplayState::Lora);
 assert(s.lora_ui_phase==w12::LoRaUiPhase::Live&&s.lora_utc_us==radio.utc_us&&s.lora_sampled_us==now);
 assert(s.valid&&s.utc==1700000000&&!std::strcmp(s.role,"LORA"));
#ifdef R2_LORA_DUAL_PROFILE
 radio.age_ms=radio.gap_ms;DisplayState gap;apply(gap,mesh);
 assert(gap.valid&&!std::strcmp(gap.role,"HOLD"));
 radio.age_ms=0;
#endif
 const auto valid=radio;
#ifdef PTOB_W12_PORTRAIT
 if(argc==2&&!std::strcmp(argv[1],"saver")){
 // Advance a live, fitted LoRa source through idle entry. Its own expiry wakes
 // the Clock before the next scheduled full-second paint.
 now+=300000000;radio.sampled_us=now;radio.until_us=now+12000000;
 radio.edge_tick=radio.model_tick16=ticks()*4/5;radio.model_ns+=300000000000ULL;
 observe(mesh);s={};apply(s,mesh);assert(s.saver_position==0&&saver.active());
 w12::DisplaySecondDeadline deadline;page=display_pages::LoraRx;
 page_deadline(s,page,now,1700000000900000,deadline);assert(deadline.deadline()==now+100000);
 now+=20000;radio.until_us=now;last_ui=1;observe(mesh);
 s={};apply(s,mesh);
 assert(saver.active()&&s.saver_position==0&&s.portrait_hold&&!s.portrait_show_hold);
 now+=250000;observe(mesh);s={};apply(s,mesh);
 assert(saver.active()&&!s.portrait_show_hold&&!portrait_hold.due(now));
 ++now;assert(portrait_hold.due(now));s={};apply(s,mesh);
 assert(saver.active()&&s.portrait_show_hold&&!portrait_hold.due(now));
 mesh.fault=true;observe(mesh);s={};apply(s,mesh);
 assert(!saver.active()&&!s.portrait_hold&&page==display_pages::Front);
 return 0;
 }
#endif
 radio.link_samples=2;radio.link_rms_ns=UINT32_MAX;s={};apply(s,mesh);
 assert(s.precision_lora&&s.precision_live&&s.rms_ns==UINT32_MAX&&s.lora_link_samples==2);
 for(unsigned failure=0;failure<7;++failure){
  now+=20000;radio=valid;radio.sampled_us=now;mesh.fault=false;
  if(failure==0)radio.sampled_us=now-w12::SyncSnapshotMaxUs;
  if(failure==1)radio.until_us=now;
  if(failure==2)radio.active=false;
  if(failure==3)radio.fault=true;
  if(failure==4)radio.state=1;
  if(failure==5){mesh.fault=true;radio.requested=false;}
  if(failure==6){radio.mode=2;radio.requested=false;}
  observe(mesh);s={};apply(s,mesh);
  assert(s.valid&&!s.precision_lora&&!s.precision_live&&s.rms_ns==UINT32_MAX);
  assert(!std::strcmp(s.role,"HOLD")&&!s.lora_utc_us&&s.lora_ui_phase!=w12::LoRaUiPhase::Live);
 }
 now+=20000;mesh.fault=false;radio=valid;radio.sampled_us=now;radio.root_boot=0;
 observe(mesh);s={};apply(s,mesh);assert(s.precision_lora&&s.precision_live&&s.rms_ns==123&&s.valid);
 now+=20000;radio.sampled_us=now;mesh.requested=mesh.following=mesh.clock_valid=mesh.group_member=true;
 mesh.root_identity=mesh.g1_clock_origin=1;mesh.root_boot=2;mesh.source_epoch=3;mesh.publication=4;
 const auto feed=[&](uint64_t correction_window=5000000){
  mesh.follower_snapshot_us=now;mesh.service_until_us=mesh.g1_anchor_deadline_us=now+5000000;
  mesh.g1_corrected_until_us=now+correction_window;
  auto& q=mesh.g1_relative_quality;q.original20=q.evaluated20=ticks();q.samples=16;q.rms_ns=100;q.max_ns=300;q.rate_guard_ppb=20;
  mesh.g1_corrected_original20=ticks();mesh.g1_clock_model={ticks(),int64_t(valid.model_ns)+(int64_t(now)-1000000)*1000,0,0,0};
  assert(w12::ble_locked(mesh,now));observe(mesh);
 };
 feed();s={};apply(s,mesh);
#ifdef PTOB_W12_PORTRAIT
 assert(!s.precision_lora&&s.timing_source==DisplayState::Ble);
 for(uint64_t age:{300000,375000,500000,1500000}){
  feed(age);
  assert(!w12::ble_locked(mesh,now+age-1));
  assert(ptob_ble::display_current(mesh,now+age-1));
  assert(!ptob_ble::display_current(mesh,now+age));
  mesh.rc7_bound=true;mesh.rc7_lease_until_us=now+250000;
  assert(!ptob_ble::display_current(mesh,now+250000));
  mesh.rc7_bound=false;
 }
 feed();
 // A current authenticated correction outlives a precision-only refusal.
 mesh.g1_relative_quality.samples=0;
 for(int i=0;i<17;i++){
  now+=20000;radio.sampled_us=mesh.follower_snapshot_us=now;
  assert(!w12::ble_locked(mesh,now)&&ptob_ble::display_current(mesh,now));
  observe(mesh);s={};apply(s,mesh);
  assert(s.timing_source==DisplayState::Ble&&s.ble_model_live&&!s.r2_relative_lock&&!s.portrait_hold);
 }
 assert(!ptob_ble::display_current(mesh,mesh.g1_corrected_until_us));
#else
 assert(s.precision_lora);
#endif
 now+=100000;radio.sampled_us=now;feed();s={};s.rms_ns=49;apply(s,mesh);
 assert(!s.precision_lora&&s.precision_live&&s.rms_ns==49&&s.timing_source==DisplayState::Ble);

#ifdef PTOB_W12_PORTRAIT
 // A direct gap must coast at the prior BLE rate, even with warm LoRa.
 mesh.joined_peer=1;mesh.joined_boot=2;
 now+=20000;radio.sampled_us=now;feed(40000);
 now+=40000;radio.sampled_us=mesh.follower_snapshot_us=now;observe(mesh);
 s={};apply(s,mesh);
 assert(s.portrait_hold&&!s.r2_relative_lock&&!s.precision_lora&&!s.precision_live);
 const auto coast=w12::dual_timing_segment(ticks()).at(ticks());
 now+=230000;radio.sampled_us=mesh.follower_snapshot_us=now;observe(mesh);
 assert(w12::dual_timing_ble_hold(ticks()));
 assert(w12::dual_timing_segment(ticks()).at(ticks())==coast+230000000);
 now+=20000;radio.sampled_us=now;feed();s={};apply(s,mesh);
 assert(!s.portrait_hold&&!s.precision_lora&&s.precision_live);
#endif
 // Current RC1 coarse time remains live through its 300 ms precision edge.
 // With warm LoRa, a bounded age-only gap neither changes the RC1 face
 // nor grants precision while waiting for a newer mapped physical original.
 mesh.rc7_bound=true;mesh.rc7_depth=1;mesh.rc7_lease_until_us=now+10000000;
 now+=20000;radio.sampled_us=now;feed(80000);
 now+=80000;mesh.follower_snapshot_us=now;mesh.g1_relative_quality.evaluated20=ticks();radio.sampled_us=now;
 assert(w12::ble_lock_refusal(mesh,now)==ptob_ble::BleCorrectedExpiry);
 observe(mesh);s={};s.followed_clock="RC1 PARENT";s.r2_relative_lock=true;s.r2_lock_seconds=30;apply(s,mesh);
 assert(w12::dual_timing_ble_hold(ticks())&&w12::dual_timing_segment(ticks()).mode_at(ticks())==w12::ClockMode::Hold);
 assert(s.valid&&!s.precision_live&&!s.r2_relative_lock&&!s.r2_lock_seconds&&!std::strcmp(s.role,"FOLLOW"));
 assert(!std::strcmp(s.followed_clock,"RC1 PARENT"));
 now+=100000;radio.sampled_us=now;feed(100000);s={};apply(s,mesh);
 assert(!w12::dual_timing_ble_hold(ticks())&&s.timing_source==DisplayState::Ble);
 now+=100000;mesh.follower_snapshot_us=now;mesh.g1_relative_quality.evaluated20=ticks();radio.sampled_us=now;
 observe(mesh);assert(w12::dual_timing_ble_hold(ticks()));
 now+=250000;mesh.follower_snapshot_us=now;mesh.g1_relative_quality.evaluated20=ticks();radio.sampled_us=now;
 observe(mesh);s={};apply(s,mesh);
 assert(!w12::dual_timing_ble_hold(ticks())&&s.precision_lora);
 now+=20000;radio.sampled_us=now;feed();
#ifdef PTOB_RC9
 assert(!s.rc9_serving&&s.rc9_clients==1);
 v12::child_demand.serving=true;
 s={};s.precision_live=true;s.rms_ns=49;s.timing_source=DisplayState::Ble;apply(s,mesh);
 assert(s.rc9_serving&&s.timing_source==DisplayState::Ble);
 mesh.following=false;mesh.rc_parent.target=5;
 auto& rc9=v12::child_demand;
 rc9.server=5;rc9.server_boot=6;rc9.root=2;rc9.source_epoch=4;rc9.sequence=7;
 rc9.sampled_us=now;rc9.utc_us=1700000001000000;rc9.until_us=now+1000000;rc9.valid=rc9.following=true;
 s={};apply(s,mesh);
 assert(s.valid&&s.timing_source==DisplayState::Rc9&&!s.precision_lora&&s.utc==1700000001);
#endif
}
