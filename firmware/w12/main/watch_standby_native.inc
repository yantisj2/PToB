// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Second, advisory PA owner. Only the primary owner feeds physical timing.
struct WatchStandby {
  static constexpr uint64_t Budget=6000000, Cooldown=300000000, LocatorAge=40000000;
  static constexpr uint64_t ScoutLoss=750000, SwitchLoss=1500000, SampleAge=250000;
  static constexpr uint64_t InitialProbeUs=30000000, ProbeIntervalUs=60000000;
  static constexpr uint64_t ScanUs=1200000, AcquireUs=1400000, ListenUs=1250000, DrainUs=2000000;
  static constexpr uint64_t GmAcquireUs=2000000, GmListenUs=2200000;
  static constexpr unsigned Slots=4; // One direct GM and three alternative relays.
  static constexpr uint8_t AllTried=(1u<<Slots)-1;
  struct Candidate {
    Discovery locator{};
    rc7_path path{};
    uint64_t id=0,qualified_at=0,last_probe=0;
    bool relay()const{return path.depth!=0;}
  };
  struct Sample {
    uint64_t first=0,last=0;
    uint32_t publication=0,correction_high=0;
    unsigned reports=0,carriers=0;
    void observe(uint64_t at,uint32_t serial,uint32_t correction){
      if(!serial||serial<=publication||at<=last)return;
      publication=serial;last=at;
      if(!first)first=at;
      ++reports;
      if(correction>correction_high){correction_high=correction;++carriers;}
    }
    bool ready(uint64_t now)const{
      return reports>=8&&carriers>=3&&last-first>=400000&&now>=last&&now-last<SampleAge;
    }
    bool preferred(uint64_t now)const{
      return ready(now)&&reports>=12&&carriers>=6&&last-first>=650000;
    }
  };
  Candidate locators[Slots]{}, current{};
  Sample sample{};
  Ring<Periodic,4> reports;
  Anchor scope{};
  uint64_t lost_since=0,healthy_since=0,incumbent=0,incumbent_boot=0,round_until=0,next_probe=0,scan_until=0;
  uint64_t next_live_probe=0,listen_until=0,drain_until=0,phase_until=0,cancel_at=0;
  uint32_t generation=0,promoted_generation=0,promoted_epoch=0;
  uint16_t handle=None;
  uint8_t tried=0,current_index=0,probed_grade=0;
  bool pending=false,draining=false,terminate_sent=false,requested=false,admitted=false,ever_timed=false,escalated=false;
  uint32_t probes=0,gm_ready=0,relay_ready=0,requests=0,handoffs=0;
  uint32_t gm_syncs=0,relay_syncs=0,gm_reports=0,relay_reports=0,gm_auth=0,relay_auth=0;
  uint32_t scheduled=0,gm_attempts=0,relay_attempts=0,preferred_requests=0;
  bool scored=false,preference_round=false,loss_admission=false;

  bool owned()const{return pending||handle!=None;}
  bool round(uint64_t now)const{return round_until&&now<round_until;}
  bool active(uint64_t now)const{return phase_until?now<phase_until:round(now);}
  bool scan_due(uint64_t now)const{
    return round(now)&&!draining&&handle==None&&(!pending||now<listen_until);
  }
  void retire(){
    handle=None;pending=draining=terminate_sent=requested=admitted=scored=false;
    drain_until=listen_until=phase_until=cancel_at=0;loss_admission=false;sample={};current={};
    Periodic row{};while(reports.pop(row)){}
  }
} watch_standby;
bool watch_standby_owned(){return watch_standby.owned();}
bool watch_standby_pending(){return watch_standby.pending;}
bool watch_standby_same_root(const rc7_path& path){
  return path.node[0].id==anchor.root&&path.node[0].boot==anchor.boot&&
    path.source_epoch==anchor.source_epoch&&path.node[0].train==anchor.publication;
}

bool watch_standby_managed(uint64_t now){
  return mode==R2Mode::Client&&full_listening()&&!closing&&!fault&&!stop_pending&&
    !parent_diagnostic.pending()&&parent_diagnostic.state!=4&&!parent_selection.pinned()&&
    !parent_selection.diagnostic()&&!exclude_direct_gm&&joined_peer&&anchor.valid(now)&&
    (!rc_bound()||now<rc_client.lease_until);
}

bool watch_standby_need(uint64_t now){
  const auto& w=watch_standby;
  return w.ever_timed&&w.incumbent==joined_peer&&w.incumbent_boot==joined_boot&&
    w.lost_since&&now>=w.lost_since&&now-w.lost_since>=WatchStandby::SwitchLoss&&
    !(following(now)&&corrected_clock.covers(now,now));
}
bool watch_standby_switch(uint64_t now,bool qualified=false){
  const auto& w=watch_standby;
  if(watch_standby_need(now))return true;
  // Preserve a healthy direct GM. On a relay, prefer its GM or a proven
  // shorter authenticated path. Equal-depth relays remain loss candidates.
  return w.preference_round&&!w.loss_admission&&rc_bound()&&(qualified||w.sample.preferred(now))&&
    w.current.path.depth<rc_client.receiver.path.depth&&
    !parent_selection.deferred(w.current.id,w.current.relay(),now);
}

bool watch_standby_offer(uint64_t id,uint64_t now,bool in_exchange){
  const auto& w=watch_standby;
  return timely()&&w.active(now)&&w.requested&&!w.draining&&w.handle!=None&&id==w.current.id&&
    w.incumbent==joined_peer&&w.incumbent_boot==joined_boot&&
    w.scope.same(anchor)&&(in_exchange||w.sample.ready(now))&&watch_standby_managed(now)&&
    watch_standby_switch(now,in_exchange);
}
bool watch_standby_exchange(uint64_t now,bool committing){
  // Only an ACL admitted from a qualified sample can survive a temporary PA gap.
  return peer.standby&&watch_standby_offer(peer.identity,now,!committing);
}
bool watch_standby_rc7(const rc7_control& c){
  const auto& candidate=watch_standby.current;
  return candidate.relay()&&c.sender==candidate.id&&watch_standby_same_root(c.path)&&
    rc7_path_same(&c.path,&candidate.path);
}
bool watch_standby_gm(const r2_join_record& r){
  return !watch_standby.current.relay()&&r.sender==watch_standby.current.id&&r.sender_boot==anchor.boot&&
    (r.kind!=R2_JOIN_ACCEPT||(r.root==r.sender&&r.root_boot==r.sender_boot&&
    r.source_epoch==anchor.source_epoch&&r.publication==anchor.publication));
}
void watch_standby_admitted(uint64_t now){
  auto& w=watch_standby;
  const bool primary_owned=sync_pending||synced||sync_cleanup_requested||sync_cleanup_queued;
  w.admitted=true;
  w.phase_until=primary_owned&&sync_drain_until?sync_drain_until:now+WatchStandby::DrainUs;
}

void watch_standby_observe(const Discovery& d,uint64_t now){
  if(!watch_standby_managed(now)||d.rssi<-105||d.rssi>0||
     !d.at||now<d.at||now-d.at>=G1ParentSelection::FreshUs)return;
  WatchStandby::Candidate candidate{};
  auto& w=watch_standby;
  unsigned index=0;
  if(d.sid==12&&d.interval==PrecisionInterval&&joined_peer!=anchor.root){
    // T096's precision train is a nonconnectable set. The address directs
    // discovery only; the sampled GM payload and subsequent JOIN authenticate.
    if(!same_address(d.address,canonical(anchor.root)))return;
    candidate.id=anchor.root;
  }else if(d.sid==13&&(d.props&1)){
    for(unsigned at=0;at<d.length;){
      const unsigned n=d.bytes[at];
      if(!n||at+n>=d.length)break;
      if(n==RC_DYNAMIC_CAPABILITY_BYTES+1&&d.bytes[at+1]==0xff){
        rc7_control c{};
        if(rc7_capability_decode(&c,d.bytes+at+2,RC_DYNAMIC_CAPABILITY_BYTES,&provision.group)||
           !c.publishing||!rc_client.path_usable(c.path,provision.identity)||
           c.sender==joined_peer||c.sender==provision.identity||!same_address(d.address,canonical(c.sender))||
           !watch_standby_same_root(c.path))return;
        candidate.id=c.sender;candidate.path=c.path;break;
      }
      at+=n+1;
    }
    if(!candidate.id)return;
    for(index=1;index<WatchStandby::Slots;++index)if(w.locators[index].id==candidate.id)break;
    if(index==WatchStandby::Slots){
      for(unsigned i=1;i<WatchStandby::Slots;++i){
        // Keep tried-slot identity stable until the survey closes.
        if(w.round(now)&&(w.tried&(1u<<i)))continue;
        const auto& old=w.locators[i];
        if(!old.id||(now>=old.locator.at&&now-old.locator.at>=WatchStandby::LocatorAge)){index=i;break;}
        if(old.path.depth<candidate.path.depth||
           (old.path.depth==candidate.path.depth&&d.rssi<old.locator.rssi+4))continue;
        if(index==WatchStandby::Slots||old.locator.rssi<w.locators[index].locator.rssi)index=i;
      }
    }
    if(index==WatchStandby::Slots)return;
  }else return;
  candidate.locator=d;
  auto& previous=w.locators[index];
  if(previous.id==candidate.id&&d.at<previous.locator.at)return;
  if(previous.id==candidate.id)candidate.last_probe=previous.last_probe;
  if(previous.id==candidate.id&&(!candidate.relay()||rc7_path_same(&previous.path,&candidate.path)))
    candidate.qualified_at=previous.qualified_at;
  previous=candidate;
}

template<typename Packet> uint32_t watch_standby_correction(const Packet& p){
  uint32_t latest=0;
  for(unsigned i=0;i<p.count;++i)latest=std::max(latest,p.correction[i].publication);
  return latest;
}
bool watch_standby_authenticate(const Periodic& row,uint64_t now,uint32_t& serial,uint32_t& correction){
  const auto& c=watch_standby.current;
  if(!watch_standby_managed(now)||!watch_standby.scope.same(anchor)||row.identity!=c.id||
     !row.at||row.at>now||now-row.at>=50000)return false;
  if(c.relay()){
    rc7_packet p{};
    if(row.length!=190||!watch_standby_same_root(c.path)||rc7_decode(&p,row.bytes,row.length,&c.path,&provision.group)||
       !fresh_envelope(p.origin.issued,p.origin.expires,p.origin.utc_offset,now,true))return false;
    serial=p.publication;correction=watch_standby_correction(p);return true;
  }
  const uint64_t ids[4]={c.id,0,0,0};
  if(row.length==158){
    r2_precision_packet p{};
    if(r2_group_precision_decode(&p,row.bytes,158,&provision.group,ids)||p.boot!=anchor.boot||
       p.source_epoch!=anchor.source_epoch||p.train!=anchor.publication||
       !fresh_envelope(p.created_ns,p.expires_ns,p.utc_offset_ns,now))return false;
    serial=p.publication;correction=watch_standby_correction(p);return true;
  }
  r2_relay_packet p{};
  if(row.length!=190||r2_group_relay_decode3(&p,row.bytes,190,&provision.group,ids)||
     p.route.depth||p.route.slot||p.route.transmitter||p.route.parent||p.origin.root||
     p.origin.boot!=anchor.boot||p.route.boot!=anchor.boot||
     p.origin.source_epoch!=anchor.source_epoch||p.route.train!=anchor.publication||
     !fresh_envelope(p.origin.created_ns,p.origin.expires_ns,p.origin.utc_offset_ns,now,true))return false;
  serial=p.route.publication;correction=watch_standby_correction(p);return true;
}

void watch_standby_samples(uint64_t now){
  auto& w=watch_standby;
  if(w.draining||w.handle==None||!w.active(now))return;
  Periodic row{};
  for(unsigned i=0;i<4&&w.reports.pop(row);++i){
    uint32_t serial=0,correction=0;
    inc(w.current.relay()?w.relay_reports:w.gm_reports);
    if(!watch_standby_authenticate(row,now,serial,correction))continue;
    const auto before=w.sample.reports;
    w.sample.observe(row.at,serial,correction);
    if(w.sample.reports!=before)inc(w.current.relay()?w.relay_auth:w.gm_auth);
  }
}

int watch_standby_gap(ble_gap_event* e,void* arg){
  auto& w=watch_standby;
  const auto generation=uintptr_t(arg);
  if(generation==w.promoted_generation&&w.promoted_epoch==sync_capture_epoch&&synced&&
     (e->type==BLE_GAP_EVENT_PERIODIC_REPORT||e->type==BLE_GAP_EVENT_PERIODIC_SYNC_LOST))
    return gap(e,reinterpret_cast<void*>(uintptr_t(sync_capture_epoch)));
  if(e->type==BLE_GAP_EVENT_PERIODIC_SYNC){
    const auto& s=e->periodic_sync;
    if(generation!=w.generation||!w.pending){
      if(!s.status){
        // Unexpected success owns a controller slot. Block false OFF proof.
        portENTER_CRITICAL(&mux);
        watch_radio_recovery.unretired_periodic=true;
        watch_radio_recovery.unretired_handle=s.sync_handle;
        watch_radio_recovery.unretired_at_us=micros();
        watch_radio_recovery.unretired_callback_epoch=uint32_t(generation);
        portEXIT_CRITICAL(&mux);
        error(BLE_HS_EBUSY,R2Api::SyncCreate);
      }
      return 0;
    }
    w.pending=false;
    if(sync_cleanup_requested&&!sync_cleanup_queued){sync_cleanup_queued=true;transport_g1_cleanup_schedule();}
    if(s.status){w.retire();return 0;}
    w.handle=s.sync_handle;
    if(s.sid!=12||s.per_adv_ival!=PrecisionInterval||!same_address(s.adv_addr,w.current.locator.address)){
      // The establishment may have won the race against create-cancel. Its
      // handle still belongs to this drain, even with a mismatched locator.
      if(!w.draining){w.draining=true;w.drain_until=micros()+WatchStandby::DrainUs;}
    }else if(!w.draining){
      w.listen_until=micros()+(w.current.relay()?WatchStandby::ListenUs:WatchStandby::GmListenUs);
      inc(w.current.relay()?w.relay_syncs:w.gm_syncs);
    }
  }else if(generation==w.generation&&w.handle!=None){
    if(e->type==BLE_GAP_EVENT_PERIODIC_SYNC_LOST&&e->periodic_sync_lost.sync_handle==w.handle)w.retire();
    else if(e->type==BLE_GAP_EVENT_PERIODIC_REPORT&&!w.draining){
      const auto& p=e->periodic_report;
      if(p.sync_handle==w.handle&&p.data&&p.data_status==BLE_HCI_PERIODIC_DATA_STATUS_COMPLETE&&
         (p.data_length==158||p.data_length==190)){
        Periodic row{};row.identity=w.current.id;row.at=micros();row.length=uint8_t(p.data_length);
        std::memcpy(row.bytes,p.data,p.data_length);w.reports.push(row);
      }
    }
  }
  return 0;
}

bool watch_standby_drain(uint64_t now,uint64_t deadline=0){
  auto& w=watch_standby;
  if(!w.owned())return true;
  if(!w.drain_until)w.drain_until=now+WatchStandby::DrainUs;
  if(deadline&&deadline<w.drain_until)w.drain_until=deadline;
  if(now>=w.drain_until){
    if(!fault)error(BLE_HS_ETIMEOUT,w.pending?R2Api::SyncCancel:R2Api::SyncTerminate);
    return false;
  }
  if(!w.draining){
    w.draining=true;
    // Yield the host queue to an establishment already in flight. On this
    // controller that race can suppress the Cancel command acknowledgement.
    if(w.pending)w.cancel_at=now+G1Window::SyncCancelGrace;
  }
  if(w.pending&&w.cancel_at&&now>=w.cancel_at){
    w.cancel_at=0; // One cancel for this create. Wait for its real callback.
    const int rc=ble_gap_periodic_adv_sync_create_cancel();
    if(rc==BLE_HS_HCI_ERR(0x0c))note(rc,R2Api::SyncCancel);
    else if(rc&&rc!=BLE_HS_EALREADY)error(rc,R2Api::SyncCancel);
  }
  if(w.handle!=None&&!w.pending&&!w.terminate_sent){
    const auto handle=w.handle;const auto gen=w.generation;
    const auto until=w.drain_until;
    w.terminate_sent=true;
    const int rc=ble_gap_periodic_adv_sync_terminate(handle);
    if(!rc||rc==BLE_HS_ENOTCONN){
      if(w.handle==handle&&w.generation==gen)w.retire();
      if(micros()>=until&&!fault)error(BLE_HS_ETIMEOUT,R2Api::SyncTerminate);
    }
    else if(rc&&rc!=BLE_HS_ENOTCONN&&rc!=BLE_HS_HCI_ERR(0x0c))
      error(rc,R2Api::SyncTerminate);
  }
  if(w.owned()&&micros()>=w.drain_until&&!fault)error(BLE_HS_ETIMEOUT,R2Api::SyncTerminate);
  return !w.owned();
}

bool watch_standby_stop(uint64_t now,uint64_t deadline){
  auto& w=watch_standby;
  w.round_until=w.scan_until=w.lost_since=w.incumbent=w.incumbent_boot=0;w.ever_timed=false;
  w.healthy_since=w.probed_grade=0;
  w.scope={};w.preference_round=w.escalated=false;
  for(auto& candidate:w.locators)candidate={};
  return watch_standby_drain(now,deadline);
}

bool watch_standby_promote(uint64_t now){
  auto& w=watch_standby;
  if(!w.admitted||!w.active(now)||w.handle==None||w.draining||w.current.id!=joined_peer||
     !w.scope.same(anchor)||!anchor.valid(now)||!w.sample.ready(now)||!timely()||peer.handle!=None||peer.connecting||
     sync_pending||synced||sync_terminating||sync_cleanup_queued||sync_cleanup_requested)return false;
  if(w.current.relay()?(!rc_bound()||!rc7_path_same(&w.current.path,&rc_client.receiver.path)):
     (rc_bound()||anchor.root!=joined_peer||anchor.boot!=joined_boot))return false;
  const auto epoch=periodic_rx::scope(w.handle);
  if(!epoch){error(BLE_HS_EINVAL,R2Api::SyncCreate);return false;}
  sync_capture_epoch=w.promoted_epoch=epoch;w.promoted_generation=w.generation;
  sync_handle=w.handle;sync_identity=joined_peer;sync_owner_address=sync_address=w.current.locator.address;
  sync_selected_sid=12;sync_selected=false;synced=true;sync_cancelled=sync_terminating=false;
  sync_drain_until=0;sync_phy=0;sync_clock_accuracy=255;
  sync_requested_at=now;sync_owner_window_start=G1Window::start(now,window_phase);
  w.retire();w.round_until=w.scan_until=0;inc(w.handoffs);
  return true;
}

void watch_standby_clock(uint64_t now){
  auto& w=watch_standby;
  if(w.admitted)return; // Keep the verified handle until primary drain completes.
  if(w.incumbent!=joined_peer||w.incumbent_boot!=joined_boot||!w.scope.same(anchor)){
    w.scope=anchor;
    w.incumbent=joined_peer;w.incumbent_boot=joined_boot;w.ever_timed=false;w.lost_since=0;
    w.healthy_since=w.probed_grade=0;
    w.round_until=w.scan_until=0;w.preference_round=w.escalated=false;
    for(auto& candidate:w.locators)candidate={};
  }
  const bool live=current_parent_time(now);
  if(live){
    if(!w.ever_timed)w.next_live_probe=std::max(w.next_live_probe,now+WatchStandby::InitialProbeUs);
    w.ever_timed=true;w.lost_since=0;
  }
  else if(w.ever_timed&&!w.lost_since)w.lost_since=now;
  // Renewals and ordinary startup have priority. A hard loss can use the
  // existing acquisition path even while the elective retry budget is spent.
  if(w.round(now)||w.owned()||!watch_standby_managed(now)||!w.ever_timed||!synced||
     peer.handle!=None||peer.connecting||sync_pending)return;
  const bool renewal_due=rc_bound()?now>=rc_client.renew_at:
    direct_session.matches(anchor)?direct_session.due(anchor,now):anchor.urgent(now,true);
  if(renewal_due)return;
  const auto lost=w.lost_since&&now>=w.lost_since?now-w.lost_since:0;
  const uint8_t grade=lost>=WatchStandby::SwitchLoss?3:
    lost>=WatchStandby::ScoutLoss?2:parent_selection.quality().poor?1:0;
  const bool direct=!rc_bound();
  const bool healthy=direct?live:grade==0;
  if(!healthy)w.healthy_since=0;
  else {
    if(!w.healthy_since)w.healthy_since=now;
    if(now-w.healthy_since>=5000000)w.probed_grade=0;
  }
  // Update the healthy interval even when a direct GM needs no survey, so
  // a later loss may scout again once its original cooldown expires.
  if(direct&&lost<WatchStandby::ScoutLoss)return;
  bool changed_relay=false;
  for(unsigned i=1;i<WatchStandby::Slots;++i){
    const auto& candidate=w.locators[i];
    changed_relay|=candidate.id&&!candidate.last_probe&&now>=candidate.locator.at&&
                    now-candidate.locator.at<WatchStandby::LocatorAge;
  }
  const bool elective=now>=w.next_probe&&grade&&(grade>w.probed_grade||changed_relay);
  const bool background=live&&now>=w.next_live_probe;
  uint8_t fresh=0;
  if(!elective&&!background&&!w.escalated&&watch_standby_need(now)){
    for(unsigned i=0;i<WatchStandby::Slots;++i){
      const auto at=w.locators[i].qualified_at;
      if(at&&now>=at&&now-at<12000000)fresh|=1u<<i;
    }
  }
  if(!elective&&!background&&!fresh)return;
  const bool survey=elective||background;
  w.round_until=now+WatchStandby::Budget;
  w.scan_until=survey?now+WatchStandby::ScanUs:now;
  w.tried=survey?0:uint8_t(WatchStandby::AllTried^fresh);
  w.escalated=!survey;
  w.preference_round=background;
  if(background)inc(w.scheduled);
  if(survey)w.next_live_probe=now+WatchStandby::ProbeIntervalUs;
  if(elective){
    w.next_probe=now+WatchStandby::Cooldown;w.probed_grade=grade;
  }
  inc(w.probes);
}

bool watch_standby_scan(){
  if(scan&&!ble_gap_disc_active())scan=false;
  if(!scan)start_scan(true,true);
  return scan;
}

unsigned watch_standby_next(uint64_t now){
  auto& w=watch_standby;
  auto& gm=w.locators[0];
  if(!(w.tried&1)&&w.preference_round&&anchor.root!=joined_peer){
    // The relay's admitted lineage supplies the GM locator. Actual PA
    // samples and a fresh challenge still establish its eligibility.
    gm.id=anchor.root;gm.locator.address=canonical(gm.id);gm.locator.at=now;
  }
  unsigned best=WatchStandby::Slots;
  for(unsigned i=0;i<WatchStandby::Slots;++i){
    const auto& c=w.locators[i];
    if((w.tried&(1u<<i))||!c.id||c.id==joined_peer||now<c.locator.at||now-c.locator.at>=WatchStandby::LocatorAge||
       (c.relay()?!watch_standby_same_root(c.path):c.id!=anchor.root))continue;
    if(i==0)return i;
    if(best==WatchStandby::Slots){best=i;continue;}
    const auto& old=w.locators[best];
    // Across successive healthy surveys, give each visible relay a turn.
    // During loss, prioritize a recently qualified route, then hop count.
    const bool qualified=c.qualified_at&&now>=c.qualified_at&&now-c.qualified_at<12000000;
    const bool old_qualified=old.qualified_at&&now>=old.qualified_at&&now-old.qualified_at<12000000;
    if(w.preference_round&&c.last_probe!=old.last_probe){if(c.last_probe<old.last_probe)best=i;continue;}
    if(!w.preference_round&&qualified!=old_qualified){if(qualified)best=i;continue;}
    if(c.path.depth<old.path.depth||(c.path.depth==old.path.depth&&c.locator.rssi>old.locator.rssi))best=i;
  }
  return best;
}

bool watch_standby_poll(uint64_t now){
  auto& w=watch_standby;
  watch_standby_samples(now);
  if(w.admitted&&w.active(now)&&!w.draining&&w.scope.same(anchor))return true;
  if(peer.standby&&!peer.selection_accepted&&!watch_standby_exchange(now)){
    peer.selection_reported=true;peer.dead=true;
    cancel_connect(now);terminate_peer(now);
  }
  if(!watch_standby_managed(now)||!w.scope.same(anchor))return !watch_standby_stop(now);
  if(w.draining||!w.active(now))return !watch_standby_drain(now);
  if(w.owned()){
    if(w.pending){
      if(now>=w.listen_until)watch_standby_drain(now);
      else watch_standby_scan();
      return true;
    }
    if(w.sample.ready(now)){
      if(!w.scored){
        w.scored=true;inc(w.current.relay()?w.relay_ready:w.gm_ready);
        auto& locator=w.locators[w.current_index];
        if(locator.id==w.current.id&&(!locator.relay()||rc7_path_same(&locator.path,&w.current.path)))locator.qualified_at=now;
      }
      if(!w.requested&&watch_standby_switch(now)&&peer.handle==None&&!peer.connecting&&
         now>=retry_at&&!cooled(w.current.id,now)){
        w.loss_admission=watch_standby_need(now);
        w.phase_until=now+(w.current.relay()?WatchStandby::DrainUs:R2_GROUP_JOIN_LIFETIME_US);
        w.requested=true;
        connect(w.current.locator,w.current.id,now,w.current.relay(),false,true);
        if(peer.identity==w.current.id&&(peer.connecting||peer.handle!=None)){
          inc(w.requests);
          if(!w.loss_admission)inc(w.preferred_requests);
        }else {w.requested=w.loss_admission=false;w.phase_until=0;}
      }
    }
    if(w.requested){
      if(peer.identity!=w.current.id||(!peer.connecting&&peer.handle==None)||!watch_standby_exchange(now))watch_standby_drain(now);
    }else if(now>=w.listen_until)watch_standby_drain(now);
    return true;
  }
  if(now<w.scan_until||peer.connecting||peer.handle!=None||sync_pending||sync_terminating||
     sync_cleanup_queued||sync_cleanup_requested||!timely())return false;
  w.scan_until=0;
  const unsigned i=watch_standby_next(now);
  if(i<WatchStandby::Slots&&w.generation!=UINT32_MAX){
    auto& c=w.locators[i];
    // The controller accepts Create Sync with scanning disabled, but can
    // only acquire SyncInfo while an extended scan is actually enabled.
    if(!watch_standby_scan())return false;
    now=micros();
    if(!w.round(now)||!watch_standby_managed(now)||!timely())return false;
    w.tried|=1u<<i;
    c.last_probe=now;w.current=c;w.current_index=uint8_t(i);w.pending=true;
    w.listen_until=now+(c.relay()?WatchStandby::AcquireUs:WatchStandby::GmAcquireUs);++w.generation;
    inc(c.relay()?w.relay_attempts:w.gm_attempts);
    ble_gap_periodic_sync_params p{};p.skip=0;p.sync_timeout=100;
    const int rc=ble_gap_periodic_adv_sync_create(&c.locator.address,12,&p,watch_standby_gap,
      reinterpret_cast<void*>(uintptr_t(w.generation)));
    if(rc&&w.pending){w.retire();if(!transient(rc,R2Api::SyncCreate)&&rc!=BLE_HS_EALREADY)note(rc,R2Api::SyncCreate);}
    return w.owned();
  }
  w.round_until=w.scan_until=0;
  return false;
}
