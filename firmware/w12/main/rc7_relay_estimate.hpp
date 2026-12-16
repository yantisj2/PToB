#pragma once
#include <cstring>
#include "g1_clock_prediction.hpp"
#include "rc7_provisional_path.hpp"
#include "rc7_radio_phase.hpp"
#include "rc7_tx_reference.hpp"
extern "C" {
#include "r2/rc7/include/rc_slots.h"
}
#if defined(PTOB_W12_RC1_SKIP_ONE) || defined(PTOB_W12_RC2_DEFERRED_FOLLOWUPS) || defined(PTOB_N30_DEFERRED_FOLLOWUPS)
#define PTOB_RC7_CAUSAL_BANKS 1
#endif
#if defined(PTOB_W12_RC2_DEFERRED_FOLLOWUPS) || defined(PTOB_N30_DEFERRED_FOLLOWUPS)
#define PTOB_RC7_DEFERRED_FOLLOWUPS 1
#endif
#ifdef PTOB_RC7_DEFERRED_FOLLOWUPS
#include "rc7_deferred_followup.hpp"
#endif
namespace v12 {
// Distinguish a stalled RC2 transmitter from a quiet or expired RC1 source.
// All coordinates are on the local 20MHz counter.
class Rc7TxRecovery {
  static constexpr uint64_t ParentGap=15000000,TxGap=60000000,Cooldown=600000000;
  uint64_t since_=0,parent_=0,restarted_=0;
 public:
  void corrected(){since_=parent_=0;}
  void restarted(uint64_t now){corrected();restarted_=now;}
  bool stalled(uint64_t now,uint64_t parent,bool active){
    if(!active||!parent||now<parent||now-parent>=ParentGap){corrected();return false;}
    if(!since_||parent<parent_||parent-parent_>=ParentGap)since_=now;
    parent_=parent;
    return now-since_>=TxGap&&(!restarted_||now-restarted_>=Cooldown);
  }
};

// Operator-authorized functional TX estimate experiment. All corrections have
// UNKNOWN bounds. No actual RF TX or absolute precision claim is made.
class Rc7RelayEstimate {
  rc7_path upstream_{};
  uint32_t train_=0;
  uint8_t desired_slot_=0;
 public:
  static constexpr unsigned SnapshotCapacity=4;
  struct PreparedPublication {
    rc7_path path{};rc5_origin origin{};G1ClockPrediction map{};
    uint64_t original20=0,queued_at20=0;
    uint32_t inherited_age_us=0,publication=0;
    uint64_t provisional_id=0;int32_t provisional_offset_ns=0;
    uint64_t early_until20=0,map_expires_ns=0;uint32_t incarnation=0;
  };
  enum class SelectionReason:uint8_t {None,CurrentSource,Time,Decode,Publication,
    MissingSnapshot,SnapshotScope,SnapshotOrigin,SnapshotTime,SnapshotAge,SnapshotEnvelope,StandbyPublication,QueueExpired,WithdrawnPublication};
 private:
  PreparedPublication snapshots_[SnapshotCapacity]{};uint8_t snapshot_head_=0;
  uint32_t withdrawn_through_=0;
#ifdef PTOB_RC7_CAUSAL_BANKS
  bool causal_depth()const{
#ifdef PTOB_N30_DEFERRED_FOLLOWUPS
    return path.depth>=2 && path.depth<=RC_DYNAMIC_MAX_DEPTH;
#else
    return path.depth==2;
#endif
  }
  // These banks retain only packet identity after a local forwarding-age gap.
  // They cannot supply the expired map or any former correction.
  uint8_t age_only_banks_=0;
  bool age_only(const PreparedPublication* p)const{
    return p&&(age_only_banks_&(1u<<unsigned(p-snapshots_)));
  }

#endif
#ifdef PTOB_RC7_DEFERRED_FOLLOWUPS
  Rc7DeferredFollowup deferred_;
#endif
  // Forwarding age rounds residence up to the next microsecond. Compare
  // ticks at the last allowed age to share the same boundary at both gates.
  static bool forwarding_expired(uint32_t inherited,uint64_t elapsed20){
    return inherited>=500000 || elapsed20>uint64_t(499999-inherited)*20;
  }
  uint64_t active20_=0;bool selected_newer_=false;
  SelectionReason selected_reason_=SelectionReason::None;
  bool timing_suspended_=false;
  uint64_t provisional_id_=0;int32_t provisional_offset_ns_=0;
#ifdef PTOB_W12_RC1_SPACED_FOLLOWUPS
  static constexpr unsigned SavedCorrections=3;
#else
  static constexpr unsigned SavedCorrections=2;
#endif
  uint64_t correction_expires_[SavedCorrections]{};
#ifdef PTOB_N30_DEFERRED_FOLLOWUPS
  uint64_t standby_refresh20_=0;
#endif
  void clear_sent(){
#ifdef PTOB_N30_DEFERRED_FOLLOWUPS
    standby_refresh20_=0;
#endif
    for(auto& entry:sent)entry={};
  }
  rc5_origin next_origin_{};
  uint8_t next_proof_[16]{};
  uint64_t next_until20_=0;
  Rc7TxReference::Projection selected_reference_{};
  static bool same_origin(const rc5_origin& a,const rc5_origin& b){
    return a.root==b.root&&a.boot==b.boot&&a.epoch==b.epoch&&a.issued==b.issued&&
      a.expires==b.expires&&a.utc_offset==b.utc_offset&&a.frame==b.frame&&
      a.hold_us==b.hold_us&&a.hold_ns==b.hold_ns;
  }
  const PreparedPublication* snapshot(uint32_t publication)const{
    for(const auto& p:snapshots_)if(p.publication==publication)return &p;
    return nullptr;
  }
  bool correction_live(unsigned index,uint64_t root_now)const{
    const auto& correction=sent[index];
    return correction.publication&&correction.generation==path.node[path.depth].train&&
      correction.tx_ns<origin.expires&&root_now<correction_expires_[index];
  }
  bool early_live(uint64_t now20)const{return next_until20_&&now20<next_until20_;}
  void clear_early(){next_origin_={};next_until20_=0;}
 public:
  // Sample the local counter after the serialized worker installs the model.
  // Its mathematical anchor alone cannot establish when it became available.
  void confirm_activation(uint64_t tick){
    active20_=valid&&!timing_suspended_&&tick>=map.tick&&tick>=original20?tick:0;
  }
#ifdef PTOB_RC7_DEFERRED_FOLLOWUPS
#ifndef PTOB_N30_DEFERRED_FOLLOWUPS
  const rc5_correction& deferred_sample()const{return deferred_.sampled;}
#endif
  uint32_t deferred_count()const{return deferred_.formed;}
  void verified_parent(uint64_t installed,uint64_t parent_tx_ns,bool trained){
    if(!causal_depth() || !trained || !active20_ || active20_!=installed || !live(installed))return;
    deferred_.verified(original20,installed,parent_tx_ns,inherited_age_us,origin,
                       provisional_id_!=0,provisional_offset_ns_);
    deferred_.rate(installed,map.rate,map.receiver_phase_ns);
  }
  void remember_declined(const uint8_t wire[190],uint16_t event,uint8_t channel,uint64_t first,
                         uint64_t tick,uint64_t last,uint64_t now,const r2_group_config& group){
    if(!valid || !causal_depth() || (selected_reason_!=SelectionReason::StandbyPublication &&
       selected_reason_!=SelectionReason::SnapshotAge && selected_reason_!=SelectionReason::CurrentSource))return;
    rc7_packet p{};
    if(rc7_decode(&p,wire,190,&path,&group))return;
    const auto* bank=snapshot(p.publication);
    if(!bank || !bank->queued_at20 || bank->queued_at20>=first || bank->early_until20 ||
       (!bank->map.tick && bank->original20) || bank->incarnation!=phase.incarnation() ||
       !rc7_path_same(&bank->path,&path) || !same_origin(p.origin,origin) ||
       !same_origin(p.origin,bank->origin) || provisional_id_!=bank->provisional_id ||
       provisional_offset_ns_!=bank->provisional_offset_ns)return;
    deferred_.selected(first,tick,last,now,p.publication,event,channel,p.train,
                       origin,provisional_id_!=0,provisional_offset_ns_);
  }
#endif
  bool selected_newer()const{return selected_newer_;}
#ifdef PTOB_RC7_CAUSAL_BANKS
  bool selected_after_age_gap()const{return selected_newer_&&age_only(selected_snapshot());}
#endif
  SelectionReason selected_reason()const{return selected_reason_;}
  const Rc7TxReference::Projection& selected_reference()const{return selected_reference_;}
  // Serialized-worker observation only. Does not alter the selected map or
  // expose an unverified/expired publication as timing authority.
  const PreparedPublication* selected_snapshot()const{
    return sent[0].publication?snapshot(sent[0].publication):nullptr;
  }
  rc7_path path{};rc5_origin origin{};uint8_t proof[16]{};
  G1ClockPrediction map{};Rc7RadioPhase phase;
  uint64_t original20=0;uint32_t inherited_age_us=0,publication=0;
  rc5_correction sent[SavedCorrections]{};bool valid=false;
  void fence(){
#ifdef PTOB_RC7_DEFERRED_FOLLOWUPS
    deferred_.clear();
#endif
#ifdef PTOB_RC7_CAUSAL_BANKS
    age_only_banks_=0;
#endif
    withdrawn_through_=0;active20_=0;selected_newer_=false;for(auto& s:snapshots_)s={};snapshot_head_=0;selected_reason_=SelectionReason::None;selected_reference_={};timing_suspended_=false;valid=false;path={};upstream_={};origin={};map={};clear_early();provisional_id_=0;provisional_offset_ns_=0;phase.clear();original20=0;publication=0;clear_sent();}
  // A timing gap withdraws corrections and READY, not the authenticated radio
  // context. Canonical count0 PA packets preserve synchronization. Only a new
  // accepted parent original/map can resume time; source/path changes fence().
  bool withdraw_time(){
#ifdef PTOB_N30_DEFERRED_FOLLOWUPS
    standby_refresh20_=0;
#endif
#ifdef PTOB_RC7_DEFERRED_FOLLOWUPS
    deferred_.clear();
#endif
#ifdef PTOB_RC7_CAUSAL_BANKS
    if(timing_suspended_ && (age_only_banks_ || withdrawn_through_!=publication)){
      // A standby bank may have been queued since the soft suspension.
      // A subsequent hard loss withdraws those exact publications as well.
      for(auto& bank:snapshots_)bank={};
      withdrawn_through_=publication;
    }
    age_only_banks_=0;
#endif
    if(!valid||timing_suspended_)return false;
    withdrawn_through_=publication;timing_suspended_=true;active20_=0;selected_newer_=false;clear_early();for(auto& s:snapshots_)s={};snapshot_head_=0;
    clear_sent();selected_reference_={};return true;
  }
  bool withdraw_on_poll(uint64_t now20,bool parent_locked,bool retain_identity=false){
#ifdef PTOB_RC7_CAUSAL_BANKS
    // Retain immutable bank identities on a live, established scope when
    // local clock qualification or the forwarding budget briefly lapses.
    // The saved bank loses all clock data; only a newer qualified model can
    // later timestamp a real transmit event under the same signed grant.
    if(valid&&causal_depth()&&now20>=original20&&now20>=map.tick&&
       (retain_identity||(parent_locked&&forwarding_expired(inherited_age_us,now20-original20)))){
      const auto ns=map.relative_at(now20);
      if(ns>0&&uint64_t(ns)>=origin.issued&&uint64_t(ns)<origin.expires){
        if(timing_suspended_)return false;
#ifdef PTOB_RC7_DEFERRED_FOLLOWUPS
        deferred_.withdraw_output();
#endif
        withdrawn_through_=publication;timing_suspended_=true;active20_=0;
        selected_newer_=false;clear_early();clear_sent();selected_reference_={};
        for(unsigned i=0;i<SnapshotCapacity;++i){
          auto& p=snapshots_[i];
          if(p.map.tick&&!p.early_until20&&same_origin(p.origin,origin)){
            p.map={};p.original20=0;p.inherited_age_us=0;p.map_expires_ns=0;
            age_only_banks_|=uint8_t(1u<<i);
          }else if(!age_only(&p))p={};
        }
        return true;
      }
    }
#else
    (void)now20;(void)parent_locked;(void)retain_identity;
#endif
    return withdraw_time();
  }
  // Demand expiry retires the downstream train only. Keep the causal upstream
  // map/original age and phase reference; a new child gets a fresh train and
  // cannot consume any stopped publication or its delayed TX observation.
  bool retire_publication(){
#ifdef PTOB_RC7_DEFERRED_FOLLOWUPS
    deferred_.clear();
#endif
    if(!valid)return true;
    if(train_==UINT32_MAX){fence();return false;}
    ++train_;auto& own=path.node[path.depth];own.train=own.epoch=train_;
    for(auto& s:snapshots_)s={};
#ifdef PTOB_RC7_CAUSAL_BANKS
    age_only_banks_=0;
#endif
    withdrawn_through_=0;snapshot_head_=0;clear_early();
    selected_reason_=SelectionReason::None;publication=0;clear_sent();
    return true;
  }
  // Only the serialized owner may select a slot after its owned scan. A
  // legal retained choice survives scope fencing without supplying any time.
  bool select_slot(uint8_t slot){
    if(!valid||slot>rc_slots_publish_max(path.depth)||
       !rc7_phase_legal(path.depth,upstream_.node[upstream_.depth].slot,slot))return false;
    desired_slot_=slot;
    if(path.node[path.depth].slot!=slot)fence();
    return true;
  }
  bool input(const rc7_path& parent,const rc5_origin& o,const uint8_t* root_proof,
             const G1ClockPrediction& model,uint64_t original,uint32_t incarnation,
             uint64_t available,uint32_t inherited_age,uint64_t self,uint64_t boot,
             const r2_group_config& group,const Rc7ProvisionalPath& provisional={},bool reference_valid=false){
#ifdef PTOB_TWATCH
    if(parent.depth>=RC7_LEGACY_DEPTH)return false;
#endif
    if(!rc7_path_valid(&parent)||!rc7_can_extend(&parent)||
       !self||!boot||!model.tick||o.root!=parent.node[0].id||o.boot!=parent.node[0].boot||
       o.epoch!=parent.source_epoch||o.hold_us||o.hold_ns||!original||available<original||
       available-original>=Rc7RadioPhase::MaxAge20||inherited_age>=500000)return false;
    for(unsigned i=0;i<=parent.depth;i++)if(parent.node[i].id==self)return false;
    uint8_t signed_proof[16];if(rc7_origin_sign(signed_proof,&o,&group)||
       (root_proof&&std::memcmp(signed_proof,root_proof,16)))return false;
    const bool same=valid&&rc7_path_same(&upstream_,&parent);
    if(!same){
      if(train_==UINT32_MAX){fence();return false;}
      fence();++train_;upstream_=parent;path=parent;++path.depth;
      const auto parent_slot=parent.node[parent.depth].slot;
      const uint8_t slot=desired_slot_<=rc_slots_publish_max(path.depth)&&
        rc7_phase_legal(path.depth,parent_slot,desired_slot_)?
        desired_slot_:rc7_next_phase(parent_slot);
      path.node[path.depth]={self,boot,train_,train_,slot,1};desired_slot_=slot;
      if(!rc7_path_valid(&path)||!phase.scope(parent,boot)){fence();return false;}
    }
#ifdef PTOB_RC7_DEFERRED_FOLLOWUPS
    if(!same_origin(o,origin)||incarnation!=phase.incarnation()||
       model.receiver_phase_ns!=map.receiver_phase_ns)deferred_.clear();
#endif
    if(!phase.accepted(original,incarnation,available,true))return false;
#ifdef PTOB_RC7_DEFERRED_FOLLOWUPS
    if(provisional_offset_ns_!=provisional.select(self,parent.depth,o.root,o.boot,o.epoch,reference_valid)||
       (provisional_offset_ns_&&provisional_id_!=provisional.id))deferred_.clear();
#endif
    provisional_offset_ns_=provisional.select(self,parent.depth,o.root,o.boot,o.epoch,reference_valid);
    provisional_id_=provisional_offset_ns_?provisional.id:0;
    if(next_until20_&&(o.issued>=next_origin_.issued||o.expires<origin.expires||
       o.frame!=origin.frame||o.utc_offset!=origin.utc_offset))clear_early();
    active20_=0;origin=o;std::memcpy(proof,signed_proof,16);map=model;original20=original;inherited_age_us=inherited_age;valid=true;timing_suspended_=false;return true;
  }
#if defined(PTOB_N30) && !defined(PTOB_TWATCH)
  // Diagnose the latched decision at the same worker tick. Test the physical
  // and signed limits first so withdrawal cannot hide the expired budget.
  enum class SourceBlock : uint8_t {NoMap, TickOrder, LocalAge, ForwardAge,
                                    BeforeGrant, GrantExpired, Suspended, Count};
  SourceBlock source_block(uint64_t now20)const{
    if(!valid||!original20)return SourceBlock::NoMap;
    if(now20<original20||now20<map.tick)return SourceBlock::TickOrder;
    const auto elapsed=now20-original20;
    if(elapsed>=Rc7RadioPhase::MaxAge20)return SourceBlock::LocalAge;
    if(forwarding_expired(inherited_age_us,elapsed))return SourceBlock::ForwardAge;
    const auto ns=map.relative_at(now20);
    if(ns<=0||uint64_t(ns)<origin.issued)return SourceBlock::BeforeGrant;
    if(uint64_t(ns)>=origin.expires)return SourceBlock::GrantExpired;
    return SourceBlock::Suspended;
  }
#endif
  bool live(uint64_t now20)const{
    if(!valid||timing_suspended_||!original20||now20<original20||now20-original20>=Rc7RadioPhase::MaxAge20||
       forwarding_expired(inherited_age_us,now20-original20)||now20<map.tick)return false;
    const auto n=map.relative_at(now20);
    return n>0&&uint64_t(n)>=origin.issued&&uint64_t(n)<origin.expires;
  }
  // Start the downstream original/follow-up exchange while the current
  // physically corrected map can still timestamp an outgoing event. The
  // next source envelope never supplies map authority at this relay.
  bool stage_origin(const rc7_path& parent,const rc5_origin& next,const uint8_t* root_proof,
                    uint64_t now20,uint64_t current_until20,const r2_group_config& group){
    if(!live(now20)||!rc7_path_same(&upstream_,&parent)||next.root!=origin.root||
       next.boot!=origin.boot||next.epoch!=origin.epoch||next.frame!=origin.frame||
       next.utc_offset!=origin.utc_offset||next.hold_us||next.hold_ns)return false;
    if(next_until20_&&((next.issued==next_origin_.issued&&next.expires<next_origin_.expires)||
       (next.issued==origin.issued&&next.expires<origin.expires))){
      uint8_t signed_proof[16];
      if(rc7_origin_sign(signed_proof,&next,&group)||
         (root_proof&&std::memcmp(root_proof,signed_proof,16)))return false;
      return withdraw_time();
    }
    if(current_until20<=now20||next.issued<=origin.issued||next.issued<=next_origin_.issued||
       next.issued>=origin.expires||next.expires<=origin.expires||
       next.issued>uint64_t(map.relative_at(now20)))return false;
    uint8_t signed_proof[16];
    if(rc7_origin_sign(signed_proof,&next,&group)||
       (root_proof&&std::memcmp(root_proof,signed_proof,16)))return false;
    next_origin_=next;std::memcpy(next_proof_,signed_proof,16);next_until20_=current_until20;
    return true;
  }
  bool ready(uint64_t now20)const{
    if(!live(now20)||!publication)return false;
    const auto root_now=uint64_t(map.relative_at(now20));
#ifdef PTOB_RC7_DEFERRED_FOLLOWUPS
    if(causal_depth() && deferred_.ready(path.node[path.depth].train,now20))return true;
#endif
    return correction_live(0,root_now)||correction_live(1,root_now);
  }
#ifdef PTOB_N30_DEFERRED_FOLLOWUPS
  // The controller selected these locally prepared bytes. Repeated standby
  // bytes make several physical originals indistinguishable at the receiver.
  void observed_standby(const uint8_t wire[190],uint64_t event20,uint64_t now20){
    if(!valid || !causal_depth() || !event20 || event20>now20 || wire[7] ||
       !publication || r2_group_get(wire+110,4)!=publication)return;
    const auto* bank=snapshot(publication);
    if(!bank || !bank->queued_at20 || bank->queued_at20>=event20 || bank->early_until20 ||
       bank->incarnation!=phase.incarnation() || !same_origin(bank->origin,origin))return;
    constexpr auto wait20=Rc7RadioPhase::Frame20-25000*20;
    if(!standby_refresh20_ && event20<=UINT64_MAX-wait20)standby_refresh20_=event20+wait20;
  }
  bool standby_refresh_due(uint64_t now20)const{
    if(!standby_refresh20_ || now20<standby_refresh20_ || !valid || !map.tick || now20<map.tick)return false;
    const auto ns=map.relative_at(now20);
    return ns>0 && uint64_t(ns)>=origin.issued && uint64_t(ns)<origin.expires;
  }
#endif
  // A deeper relay can receive the next parent correction between two local
  // PA events. Leave 25 ms of the 62.5 ms frame for the host/controller
  // upload. Startup, expiring corrections and withdrawal bypass this wait.
  bool awaiting_parent_update(uint64_t now20)const{
    constexpr uint64_t wait20=Rc7RadioPhase::Frame20-25000*20;
#ifdef PTOB_N30_DEFERRED_FOLLOWUPS
    // Give the controller the full remaining upload window when this map
    // will expire before the next scheduled carrier can carry its follow-up.
    constexpr uint64_t horizon20=Rc7RadioPhase::Frame20;
#else
    constexpr uint64_t horizon20=wait20;
#endif
    const auto last=selected_reference_.address20;
    if(path.depth<2||!last||now20<last||now20-last>=wait20||
       map.tick>last||last>UINT64_MAX-horizon20)return false;
    return ready(now20)&&ready(last+horizon20);
  }
  // Worker builds frozen bytes and a causal publication snapshot. Only commit
  // after expected-bank reservation and successful public PA data queuing.
  bool prepare_packet(uint8_t wire[190],PreparedPublication& prepared,
                      uint64_t now20,const r2_group_config& group)const{
    prepared={};
    if(!valid||!now20||publication==UINT32_MAX)return false;
    const bool timing=live(now20);
    const bool early=timing&&early_live(now20)&&uint64_t(map.relative_at(now20))>=next_origin_.issued;
    rc7_packet p{};p.origin=early?next_origin_:origin;std::memcpy(p.proof,early?next_proof_:proof,16);
    const auto& own=path.node[path.depth];p.sender=own.id;p.boot=own.boot;p.train=own.train;
    p.epoch=own.epoch;p.depth=path.depth;p.slot=own.slot;p.publication=publication+1;
    if(timing){
      const auto root_now=uint64_t(map.relative_at(now20));
      // Keep the source grant of each original. Selection only chooses which
      // already verified tuples to carry in the two existing wire fields.
      unsigned used=0;
      auto append=[&](unsigned i){
        if(p.count<2&&!(used&(1u<<i))&&correction_live(i,root_now)){
          p.correction[p.count++]=sent[i];used|=1u<<i;
        }
      };
#ifdef PTOB_W12_RC1_SPACED_FOLLOWUPS
      if(path.depth==1){
        // The next nominal event follows the last verified one. If the
        // controller repeats these bytes the actual carrier may be later.
        for(unsigned lag=1;lag<=2;++lag)
          for(unsigned i=1;i<SavedCorrections;++i)
            if(uint16_t(sent[0].event-sent[i].event)==lag)append(i);
      }
#endif
      for(unsigned i=0;i<2;++i)append(i);
    }
#ifdef PTOB_RC7_DEFERRED_FOLLOWUPS
    // The carrier may announce a newer grant. Its corrections identify older
    // originals whose signed grant still bounds this relay's live map.
    if(timing && causal_depth())deferred_.append(p,now20);
#endif
    if(rc7_encode(wire,&p,&path,&group))return false;
    prepared={path,p.origin,timing?map:G1ClockPrediction{},timing?original20:0,now20,
      timing?inherited_age_us:0,p.publication,provisional_id_,provisional_offset_ns_,
      early?next_until20_:0,timing?origin.expires:0,phase.incarnation()};return true;
  }
  bool commit_packet(const PreparedPublication& prepared,uint64_t now20,unsigned bank){
    if(bank>=SnapshotCapacity)return false;
    if(!valid||publication==UINT32_MAX||prepared.publication!=publication+1||
       !rc7_path_same(&prepared.path,&path)||
       !same_origin(prepared.origin,prepared.early_until20?next_origin_:origin)||
       !prepared.queued_at20||prepared.queued_at20>now20)return false;
    const bool timing=prepared.map.tick!=0;
    if(timing?(!prepared.original20||prepared.map.tick>prepared.queued_at20||
       prepared.original20>prepared.queued_at20||prepared.inherited_age_us>=500000):
       (prepared.original20||prepared.inherited_age_us))return false;
    // The SDK already owns these exact bytes. Burn their publication even if
    // queuing crossed expiry, so the next count0 update cannot reuse a pending
    // bank's publication. Expired/standby bytes get no usable timing snapshot.
#ifdef PTOB_RC7_CAUSAL_BANKS
    age_only_banks_&=uint8_t(~(1u<<bank));
#endif
    auto& stored=snapshots_[bank];
    stored=timing&&live(now20)&&(!prepared.early_until20||now20<prepared.early_until20)
        ?prepared:PreparedPublication{};
    // Retain the publication number even for a diagnostic-only entry. An
    // invalid map can never authorize a correction. original20 distinguishes
    // a map expiring during upload from a packet prepared in standby.
#ifdef PTOB_RC7_CAUSAL_BANKS
    // Keep a count-zero original's authenticated identity. It has no model.
    // A withdrawal still clears this bank, including its eligibility marker.
    if(!timing&&causal_depth())stored=prepared;
#endif
    stored.publication=prepared.publication;
    stored.original20=prepared.original20;
    snapshot_head_=uint8_t((bank+1)%SnapshotCapacity);
#ifdef PTOB_N30_DEFERRED_FOLLOWUPS
    standby_refresh20_=0;
#endif
    publication=prepared.publication;return true;
  }
  bool commit_packet(const PreparedPublication& prepared,uint64_t now20){
    return commit_packet(prepared,now20,snapshot_head_);
  }
  // Initial-start convenience only. A queue/start failure must fence this owner.
  bool packet(uint8_t wire[190],uint64_t now20,const r2_group_config& group){
    PreparedPublication prepared{};
    return prepare_packet(wire,prepared,now20,group)&&commit_packet(prepared,now20);
  }
  bool selected(const uint8_t wire[190],uint16_t event,uint8_t channel,uint64_t estimate20,
                uint64_t now20,const r2_group_config& group,uint8_t phy=Rc7TxReference::Ble1MPhy,
                uint64_t earliest_projection20=0){
    selected_newer_=false;
    selected_reason_=SelectionReason::None;
    selected_reference_={};
    auto refuse=[&](SelectionReason reason){selected_reason_=reason;return false;};
    if(!live(now20))return refuse(SelectionReason::CurrentSource);
    if(!estimate20||estimate20>now20||channel>36)return refuse(SelectionReason::Time);
    rc7_packet selected{};
    if(rc7_decode(&selected,wire,190,&path,&group))return refuse(SelectionReason::Decode);
    if(!selected.publication||selected.publication>publication)return refuse(SelectionReason::Publication);
    const auto* frozen=snapshot(selected.publication);
    if(!frozen)return refuse(selected.publication<=withdrawn_through_?
        SelectionReason::WithdrawnPublication:SelectionReason::MissingSnapshot);
    const bool standby=!frozen->map.tick;
    if(standby&&frozen->original20)return refuse(SelectionReason::QueueExpired);
    bool newly_authorized=false;
#ifdef PTOB_RC7_CAUSAL_BANKS
    if(standby){
      // No clock was available when these bytes were queued. Only a later
      // installed model of the very same grant may timestamp their RF event.
      newly_authorized=causal_depth()&&(!selected.count||age_only(frozen))&&frozen->queued_at20&&
        active20_>frozen->queued_at20&&active20_<earliest_projection20&&
        earliest_projection20<=estimate20&&phase.incarnation()==frozen->incarnation&&
        same_origin(origin,frozen->origin)&&provisional_id_==frozen->provisional_id&&
        provisional_offset_ns_==frozen->provisional_offset_ns;
    }
#endif
    if(standby&&!newly_authorized)return refuse(SelectionReason::StandbyPublication);
    const auto& own=path.node[path.depth];
    if(!rc7_path_same(&frozen->path,&path)||selected.boot!=own.boot||
       selected.train!=own.train||selected.epoch!=own.epoch)return refuse(SelectionReason::SnapshotScope);
    if(!same_origin(selected.origin,frozen->origin))return refuse(SelectionReason::SnapshotOrigin);
    if(estimate20<frozen->map.tick||estimate20<frozen->original20)
      return refuse(SelectionReason::SnapshotTime);
    // A follow-up timestamps the selected event. A newer authenticated model
    // can supply that timestamp only if every programmed projection postdates
    // installation and the signed scope of these exact bytes still matches.
    const bool newer=newly_authorized||(active20_>frozen->queued_at20&&active20_<earliest_projection20&&
      earliest_projection20<=estimate20&&original20>frozen->original20&&
      phase.incarnation()==frozen->incarnation&&same_origin(origin,frozen->origin)&&
      provisional_id_==frozen->provisional_id&&provisional_offset_ns_==frozen->provisional_offset_ns&&
      uint64_t(inherited_age_us)+(estimate20-original20+19)/20<
        uint64_t(frozen->inherited_age_us)+(estimate20-frozen->original20+19)/20);
    const auto& tx_map=newer?map:frozen->map;
    const auto tx_original=newer?original20:frozen->original20;
    const auto tx_inherited=newer?inherited_age_us:frozen->inherited_age_us;
    Rc7TxReference::Projection reference;
    if(!Rc7TxReference::project(tx_map,estimate20,now20,phy,
       frozen->provisional_id!=0,frozen->provisional_offset_ns,reference))
      return refuse(SelectionReason::SnapshotTime);
    const auto n=reference.raw_ns;
    const auto age=uint64_t(tx_inherited)+(reference.address20-tx_original+19)/20;
    if(age>=500000)return refuse(SelectionReason::SnapshotAge);
    if(frozen->early_until20&&reference.address20>=frozen->early_until20)
      return refuse(SelectionReason::SnapshotEnvelope);
    const auto map_expiry=newly_authorized?origin.expires:frozen->map_expires_ns;
    const auto expires=std::min(map_expiry,selected.origin.expires);
    if(n<=0||uint64_t(n)<selected.origin.issued||uint64_t(n)>=expires)
      return refuse(SelectionReason::SnapshotEnvelope);
    // Raw, nominal ADDRESS and final output all retain the original envelope.
    // Neither endpoint conversion nor a legacy profile extends source lifetime.
    const auto delivered=reference.emitted_ns;
    if(uint64_t(reference.address_ns)<selected.origin.issued||uint64_t(reference.address_ns)>=expires||
       uint64_t(delivered)<selected.origin.issued||uint64_t(delivered)>=expires)
      return refuse(SelectionReason::SnapshotEnvelope);
    selected_newer_=newer;selected_reference_=reference;
    for(unsigned i=SavedCorrections-1;i>0;--i){
      sent[i]=sent[i-1];correction_expires_[i]=correction_expires_[i-1];
    }
    sent[0]={selected.publication,event,channel,selected.train,uint32_t(age),uint64_t(delivered),UINT32_MAX};
    correction_expires_[0]=frozen->origin.expires;
    return true;
  }
  rc7_control capability(uint64_t self,uint64_t boot,uint64_t challenge,bool publishing)const{
    rc7_control c{};c.type=RC7_CAPABILITY;c.sender=self;c.sender_boot=boot;c.next_challenge=challenge;
    if(valid)c.path=path;
    c.publishing=publishing&&valid;return c;
  }
  bool response(rc7_control& out,const rc7_control& request,uint64_t next,uint64_t now20)const{
    out={};out.type=RC7_RESPONSE;out.sender=request.target;out.sender_boot=request.target_boot;
    out.target=request.sender;out.target_boot=request.sender_boot;out.challenge=request.challenge;
    out.nonce=request.nonce;out.sequence=request.sequence;out.lease_us=request.lease_us;out.next_challenge=next;
    if(!ready(now20))return true;
    const auto n=map.relative_at(now20);const uint64_t guard=1000000+(now20-original20)*50/3000;
    if(n<=0||uint64_t(n)>UINT64_MAX-guard||origin.expires<=uint64_t(n)+guard)return true;
    for(unsigned i=0;i<=path.depth;i++)if(path.node[i].id==request.sender)return false;
    out.ready=true;out.path=path;out.publication_floor=publication;
    out.root_lo_ns=uint64_t(n)>guard?uint64_t(n)-guard:0;out.root_hi_ns=uint64_t(n)+guard;
    out.source_expires_ns=origin.expires;return true;
  }
};
}
