// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "dual_timing.hpp"
#include "native_r2.hpp"
#include "g1_ble_eligibility.hpp"
#include "bounded_log.hpp"
#include "fine_counter.hpp"
#if W12_GNSS_VERIFIED_INPUTS
#include "gnss_pps.hpp"
#endif
#include "w12_fine_clock.hpp"
#include "w12_lora_config.h"
#include <cinttypes>
#include <cstdio>

namespace w12 {
namespace {
DualClock clock;
struct LoRaModel {
 uint64_t tick=0,ns=0,origin=0,id=0,epoch=0,emitter=0,root=0,lo=0,active=0,until=0;
 int32_t rate=0,phase=0,correction=0;
 uint64_t at(uint64_t common,bool target=false)const{
  if(!id||common<fine::Counter::Base20||common>=until)return 0;
  const auto raw=(common-fine::Counter::Base20)*4;
  if(raw<origin)return 0;
  // Preserve the worker's staged floor to 20 then 16 MHz. The main tick
  // is rounded at 50 ns, so translation has up to 100 ns grid enclosure.
  const auto radio=(fine::Counter::Base20+(raw-origin)/4)*4/5;
  uint64_t projection=0;
  if(radio<id||!w12_lora_project(radio,tick,ns,rate,target?0:phase,&projection)||
     projection>uint64_t(INT64_MAX)-INT32_MAX||projection<=uint64_t(INT32_MAX))return 0;
  // The common actuator slews independently. Feed it the target at
  // adoption, leaving shadow observations on the delivered radio slew.
  const int64_t adjusted=int64_t(projection)+correction;
  if(!target)return uint64_t(adjusted);
  if(adjusted<=INT32_MAX||adjusted>INT64_MAX-INT32_MAX)return 0;
  return uint64_t(adjusted+phase);
 }
};
#if W12_GNSS_VERIFIED_INPUTS
LoRaModel previous;
#endif
LoRaModel latest;
static_assert(sizeof(DualClock)+2*sizeof(LoRaModel)<=352);

uint64_t deadline(uint64_t until,uint64_t now,uint64_t tick){
 return until>now&&until-now<(UINT64_MAX-tick)/20?tick+(until-now)*20:0;
}
}

void dual_timing_update(const v12::R2Status& b,const w12_lora_view& l,uint64_t before,uint64_t now,bool ble_ready){
 uint64_t tick=0;
 if(!before||!w12_fine_current(&tick)||tick<before)return;
 // Translate the lease conservatively using the earlier latch. The extra
 // host/main snapshot allowance never renews the original radio deadlines.
 const auto lu=deadline(std::min(l.until_us,l.sampled_us+250000),now,before);
 const bool live=l.requested&&l.active&&!l.fault&&l.state==2&&l.metadata_known&&l.time_valid&&
  l.model_valid&&l.model_ns&&l.model_tick16&&l.edge_tick&&l.capture_epoch&&l.emitter&&l.root&&
  l.source_epoch&&now>=l.sampled_us&&lu>tick;
 if(bool(latest.id)!=live||(live&&(l.edge_tick!=latest.id||l.capture_epoch!=latest.epoch||
     l.model_tick16!=latest.tick||before>=latest.until))){
#if W12_GNSS_VERIFIED_INPUTS
  previous=latest;
#endif
  latest={};latest.lo=before;latest.active=tick;
  if(live){
   latest.tick=l.model_tick16;latest.ns=l.model_ns;latest.origin=l.origin80;latest.id=l.edge_tick;
   latest.epoch=l.capture_epoch;latest.emitter=l.emitter;latest.root=l.root;latest.rate=l.rate_ppb;latest.phase=l.phase_ns;
   if(l.root==PTOB_W12_LORA_CAL_ROOT&&l.emitter==PTOB_W12_LORA_CAL_EMITTER)latest.correction=PTOB_W12_LORA_CAL_NS;
  }
 }
 latest.until=live?lu:0;
 ClockInput ble;
 uint64_t hold_scope=0,hold_until=0;
#if defined(PTOB_W12_PORTRAIT) && !defined(PTOB_HV4)
  struct Link {
   uint64_t peer,boot,root,root_boot;
   uint32_t epoch;
   bool bound;
   bool operator==(const Link&)const=default;
  };
  static Link previous_link{};
  const Link link{b.joined_peer,b.joined_boot,b.root_identity,b.root_boot,b.source_epoch,b.rc7_bound};
  // Keep the live dial through precision-only dips until the real deadline.
  ble_ready=ptob_ble::display_current(b,now);
#endif
 if(b.group_member&&b.root_identity==b.g1_clock_origin){
  const auto scope=(uint64_t(b.g1_relative_quality.scope_generation)<<32)|b.publication;
  if(ble_ready){
#if defined(PTOB_W12_PORTRAIT) && !defined(PTOB_HV4)
   const auto until=ptob_ble::display_until(b);
#else
   const auto until=std::min({b.g1_corrected_until_us,b.g1_anchor_deadline_us,b.service_until_us,b.follower_snapshot_us+250000});
#endif
   const auto utc=b.g1_clock_model.at(tick);
   if(utc>0)ble={uint64_t(utc),deadline(until,now,before),
    b.g1_corrected_original20,scope,int32_t(std::lround(b.g1_clock_model.rate))};
  }
#if defined(PTOB_W12_PORTRAIT) && !defined(PTOB_HV4)
  // Local actuator only. The original segment deadline is shortened at
  // first refusal and caps all subsequent observations of the same gap.
  const auto& prior=clock.segment(tick);
  if(!ble.live(tick)&&link==previous_link&&prior.mode==ClockMode::Ble&&prior.until&&
     b.requested&&!b.fault&&!b.rx_capture.fault&&!b.rc7_upstream_mode_pending&&
     !b.rc_parent.pending()&&b.rc_parent.state!=4&&b.g1_anchor_deadline_us>now&&
     (!b.rc7_bound||b.rc7_lease_until_us>now)){
   constexpr uint64_t gap_ticks=250000*20;
   const auto limit=std::min(b.g1_anchor_deadline_us,b.rc7_bound?b.rc7_lease_until_us:UINT64_MAX);
   hold_scope=scope;
   hold_until=std::min(deadline(limit,now,before),std::min(prior.until,tick)+gap_ticks);
  }
#else
  if(!ble_ready&&b.rc7_bound&&b.rc7_depth==1&&b.rc7_lease_until_us>now&&b.g1_corrected_until_us&&
           now>=b.g1_corrected_until_us&&now-b.g1_corrected_until_us<ptob_ble::SnapshotMaxUs&&
           ptob_ble::ble_lock_refusal(b,now)==ptob_ble::BleCorrectedExpiry){
   const auto left=std::min({ptob_ble::SnapshotMaxUs-(now-b.g1_corrected_until_us),
      ptob_ble::SnapshotMaxUs-(now-b.follower_snapshot_us),b.g1_anchor_deadline_us-now,
      b.service_until_us-now,b.rc7_lease_until_us-now});
   hold_scope=scope;
   hold_until=deadline(now+left,now,before);
  }
#endif
 }
 ClockInput radio{0,latest.until,latest.id,latest.epoch,latest.rate};
 bool target=false;
#if defined(PTOB_W12_MR_DELAY_NS) || defined(PTOB_W12_HF_DELAY_NS) || defined(PTOB_W12_SR_DELAY_NS) || \
    (defined(PTOB_HV4) && defined(PTOB_ESP_P1) && defined(R2_LORA_DUAL_PROFILE))
#ifdef PTOB_W12_MR_DELAY_NS
 target=l.mr&&!l.sr&&!l.hf;
#endif
#if defined(PTOB_W12_HF_DELAY_NS) || (defined(PTOB_HV4) && defined(PTOB_ESP_P1) && defined(R2_LORA_DUAL_PROFILE))
 if(l.hf)target=true;
#endif
#ifdef PTOB_W12_SR_DELAY_NS
 if(l.sr)target=true;
#endif
#ifdef PTOB_W12_LR_TRIM_HZ
 if(!l.mr&&!l.sr&&!l.hf)target=true;
#endif
 radio.direct_rate=target;
#endif
 radio.utc=latest.at(tick,target);
 clock.update(tick,ble,radio,hold_scope,hold_until);
#if defined(PTOB_W12_PORTRAIT) && !defined(PTOB_HV4)
 if(ble.live(tick)&&clock.segment(tick).mode_at(tick)==ClockMode::Ble)
  previous_link=link;
#endif
}

const ClockSegment& dual_timing_segment(uint64_t tick){return clock.segment(tick);}
bool dual_timing_ble_hold(uint64_t tick){return clock.ble_hold(tick);}

void dual_timing_diag(v12::ConsoleFrame& frame,uint64_t tick){
 const auto& c=clock.segment(tick);
 const auto ns=c.at(tick);
 frame.format(" common_mode=%u common_tick=%" PRIu64 " common_ns=%" PRIu64 " common_ppb=%" PRId32 " lora_origin80=%" PRIu64 " lora_bias_ns=%" PRId32,
  ns?unsigned(c.mode_at(tick)):0,tick,ns,c.rate,latest.origin,latest.correction);
}

#if W12_GNSS_VERIFIED_INPUTS
#ifdef PTOB_HV4
// A single prior-model residual, independent of the front clock and BLE stats.
static struct {
 uint64_t tick, capture, emitter, root, pair;
 uint32_t epoch;
 int32_t phase;
} hv4_last;
int32_t hv4_lora_phase(const w12_lora_view& v,uint64_t tick,uint32_t epoch){
 if(!hv4_last.tick||tick<hv4_last.tick||tick-hv4_last.tick>=30000000||
    epoch!=hv4_last.epoch||v.capture_epoch!=hv4_last.capture||v.emitter!=hv4_last.emitter||
    v.root!=hv4_last.root||v.edge_tick!=hv4_last.pair||!v.model_valid)return INT32_MIN;
 return hv4_last.phase;
}
#endif
void dual_timing_pps(const gnss_pps::Observation& edge,const v12::G1GpsShadow::Score& ble,uint32_t epoch,uint32_t second){
#ifndef PTOB_HV4
 if(!v12::log_status().capture_active)return;
#endif
 const auto tick=edge.tick;
 const auto& l=tick>latest.active?latest:previous;
 const auto guard=(uint64_t(edge.map_bracket_ns)+149)/50;
 // Refuse either side of a model's activation bracket and the original
 // deadline when the PPS mapping enclosure overlaps a boundary.
 const bool race=(tick<=latest.active||tick-latest.active<=guard)&&
  (tick>=latest.lo||latest.lo-tick<=guard)&&latest.active;
 const bool mapped=edge.mapped&&edge.map_bracket_ns!=UINT32_MAX;
 const auto ns=mapped&&!race&&tick>l.active&&tick-l.active>guard&&l.until>tick&&l.until-tick>guard?l.at(tick):0;
#ifdef PTOB_HV4
 hv4_last={};
 if(ns&&ble.row.reference&&ble.row.reason!=v12::G1GpsShadow::Duplicate){
  int64_t phase=int64_t(ns%1000000000);
  if(phase>=500000000)phase-=1000000000;
  hv4_last={tick,l.epoch,l.emitter,l.root,l.id,epoch,int32_t(phase)};
 }
 if(!v12::log_status().capture_active)return;
#endif
 const auto& c=clock.segment(tick);
 std::printf("W12_DUAL_PPS n=%" PRIu32 " tick=%" PRIu64 " raw=%" PRIu64 " map=%u ref=%u epoch=%" PRIu32 " rmc=%" PRIu32
  " ble=%" PRIu64 " why=%u br=%016" PRIx64 " bs=%" PRIu32 " lora=%" PRIu64 " pair=%" PRIu64 " cap=%" PRIu64
  " root=%016" PRIx64 " emitter=%016" PRIx64 " bias=%" PRId32 " utc=%" PRIu64 " mode=%u enc=%" PRIu32 " race=%u\n",
  edge.number,tick,edge.raw_extended,unsigned(mapped),unsigned(ble.row.reference),epoch,second,
  ble.map_valid&&ble.row.permission?uint64_t(ble.utc_ns):0,unsigned(ble.row.reason),ble.map.root,ble.row.session,
  ns,l.id,l.epoch,l.root,l.emitter,l.correction,mapped?c.at(tick):0,unsigned(c.mode_at(tick)),edge.map_bracket_ns,unsigned(race));
}
#endif
}
