// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Synthetic current-parent model, physical-delivery reports and SDK yields.
// These exercise production scheduling; no fixture grants real RF authority.
namespace v12 {
struct Rc7PermissionInspect {
 static void seed(G1CorrectedClock& c,const G1Anchor& a,uint64_t now){
  c.clear();c.scope_=a;c.until_=a.until;c.clock_={now*20,int64_t(now*1000),0,0,INT64_C(1700000000000000000)};
  c.phase_fit_tick_=now*20;c.frequency_trained_=true;c.rate_guard_=100;c.last_original_=now*20;
#ifdef PTOB_N30
  c.acceleration_at_=now*20;c.acceleration_rate_=0;c.acceleration_ready_=true;
#endif
  c.quality_second_=now/1000000;auto& b=c.quality_[c.quality_second_%16];b.second=uint16_t(c.quality_second_);
  b.count=16;b.squares=160000;b.peak=1500; // Deliberately fails the unchanged1us lock gate.
 }
 static void allow_lock(G1CorrectedClock& c){c.quality_[c.quality_second_%16].peak=100;}
 static void physical_update(G1CorrectedClock& c){++c.accepted_;}
 static void expire(G1CorrectedClock& c,uint64_t now){c.until_=now;}
#ifdef PTOB_N30
 // Synthetic physical-model producer for coupled consumer/state tests. Wire
 // authentication and association are tested separately with actual packets.
 static void stream(G1CorrectedClock& c,const G1Anchor& a,uint64_t now,uint64_t until){
  c.scope_=a;c.until_=until;c.clock_={now*20,int64_t(now*1000),0,0,INT64_C(1700000000000000000)};
  c.last_original_=now*20;c.phase_fit_tick_=now*20;c.frequency_trained_=true;c.rate_guard_=100;
  c.acceleration_at_=now*20;c.acceleration_rate_=0;c.acceleration_ready_=true;
  c.quality_second_=now/1000000;auto& b=c.quality_[c.quality_second_%16];b={};
  b.second=uint16_t(c.quality_second_);b.count=16;b.squares=160000;b.peak=100;++c.accepted_;
 }
#endif
};
}
bool priority_inject=false,priority_delay=false,priority_empty_before_write=false;
void priority_packet(){
 v12::Periodic row{};row.at=fake_now;row.identity=v12::joined_peer;row.length=190;
 r2_relay_packet p{};const uint64_t created=fake_now*1000;
 p.origin={0,1,v12::joined_boot,2,created,created+1500000000,1000000,INT64_C(1700000000000000000)};
 p.route={0,0,0,0,v12::joined_boot,3,8,9,3,UINT32_MAX};
 const uint64_t ids[4]={row.identity,0,0,0};uint8_t proof[32]{};
 assert(!r2_group_origin_sign3(proof,&p.origin,&v12::provision.group,ids));
 assert(!r2_group_relay_encode3(row.bytes,&p,proof,&v12::provision.group,ids));
 assert(v12::periodic.push(row));
}
void priority_marker_returned(){if(priority_inject){priority_inject=false;priority_packet();}}
void priority_join_written(){priority_empty_before_write=v12::periodic.count==0;if(priority_delay)fake_now+=60000;}
#if defined(PTOB_N30) || defined(PTOB_W12_BLE_RECOVERY)
void relay_permission_gap_case(const std::string& which,uint64_t until){
  auto& relay=v12::rc_client;
  relay.receiver.path.source_epoch=2;
  relay.receiver.path.node[0]={501,601,3,2,0,0};
#ifdef PTOB_N30
  if(which=="relay-pinned-rc1-diagnostics"){
    relay.receiver.path.depth=1;
    relay.receiver.path.node[1]={777,877,5,5,1,1};
  }else{
    relay.receiver.path.depth=2;
    relay.receiver.path.node[1]={700,800,4,4,1,1};
    relay.receiver.path.node[2]={777,877,5,5,2,1};
  }
#else
  relay.receiver.path.depth=1;
  relay.receiver.path.node[1]={777,877,5,5,1,1};
#endif
  assert(rc7_path_valid(&relay.receiver.path));
  relay.receiver.clock.bound=true;
  relay.utc_known=true;
  relay.lease_until=relay.renew_at=v12::anchor.context_until=fake_now+60000000;
  relay.progress_at=fake_now;
  v12::joined_peer=v12::sync_identity=777;v12::joined_boot=877;
  v12::member=v12::synced=true;v12::sync_handle=9;
  v12::sync_address=v12::canonical(777);
  v12::parent_selection.bind(777,877,5,fake_now,true);
  v12::parent_selection.tick(fake_now,true,false);
  const auto progress=relay.progress_at,lease=relay.lease_until;
#if (defined(PTOB_N30) || defined(PTOB_W12_BLE_RECOVERY)) && !defined(PTOB_TWATCH)
  if(which.starts_with("relay-pinned-")){
    v12::parent_selection.target(777,true);
    v12::sync_capture_epoch=7;
    v12::Periodic heard{};heard.identity=777;heard.signal_epoch=7;heard.length=190;
#ifdef PTOB_N30
    heard.rssi=-60;
#endif
    const auto publish=[&](uint32_t publication,uint32_t epoch,bool corrupt){
      rc7_packet p{};p.origin={501,601,2,fake_now*1000-1000000000,fake_now*1000+650000000,
                               INT64_C(1700000000000000000),62500000,0,0};
      p.sender=777;p.boot=877;p.train=p.epoch=5;p.publication=publication;
      p.depth=relay.receiver.path.depth;p.slot=relay.receiver.path.node[p.depth].slot;
      assert(!rc7_origin_sign(p.proof,&p.origin,&v12::provision.group));
      assert(!rc7_encode(heard.bytes,&p,&relay.receiver.path,&v12::provision.group));
      heard.at=fake_now;heard.signal_epoch=epoch;if(corrupt)heard.bytes[189]^=1;
      assert(v12::periodic.push(heard));v12::periodic_poll(fake_now);
    };
#if defined(PTOB_N30) && !defined(PTOB_TWATCH)
    if(which=="relay-pinned-rc1-diagnostics"){
      relay.receiver.clock.parent_train=5;
      publish(8,7,false);publish(9,7,true);
      v12::publish(fake_now);
      v12::Rc1Snapshot loss;
      const auto status=v12::r2_status_with_rc1(&loss);
      assert(status.rc7_bound&&status.rc7_depth==1&&loss.owner_us==fake_now&&loss.rx.capture_epoch==7);
      assert(loss.rx.train==5&&loss.rx.publication==8&&loss.rx.reports==2&&loss.rx.authenticated==1);
      assert(!loss.rx.last_map_us&&!loss.rx.pairs&&!loss.rx.carriers&&!loss.rx.stamped);
      assert(v12::anchor.until==until&&relay.progress_at==progress);
      ++v12::sync_capture_epoch;
      v12::publish(fake_now);v12::r2_status_with_rc1(&loss);
      assert(loss.rx.capture_epoch==8&&!loss.rx.reports&&!loss.rx.publication);
      return;
    }
#endif
#ifdef PTOB_N30_DEFERRED_FOLLOWUPS
    if(which=="relay-pinned-repeated-bank"){
      relay.receiver.clock.admission.publication_floor=7;
      publish(8,7,false);
      const auto original=heard;
      const auto repeat=[&](uint32_t epoch,bool corrupt){
        auto row=original;row.at=fake_now;row.signal_epoch=epoch;
        if(corrupt)row.bytes[189]^=1;
        assert(v12::periodic.push(row));v12::periodic_poll(fake_now);
      };
      // Bound observed on N3-2 between a recent corrected input and scope loss.
      fake_now=progress+7959107;
      repeat(6,false);repeat(7,true);
      assert(!v12::relay_acquisition_reserved(fake_now));
      repeat(7,false);
      assert(relay.report.last(7)==progress && relay.progress_at==progress);
      assert(v12::relay_acquisition_reserved(fake_now) && !v12::following(fake_now));
      v12::active_poll(fake_now);
      assert(v12::synced && v12::rc_bound() && relay.lease_until==lease && v12::anchor.until==until);
      fake_now=progress+v12::BleAcquisitionPolicy::StallUs;
      repeat(7,false);
      assert(!v12::relay_acquisition_reserved(fake_now) && !v12::pinned_stream_listening(fake_now));
      assert(!v12::following(fake_now));
      return;
    }
#endif
    relay.receiver.clock.admission.publication_floor=7;
    publish(8,7,false);assert(relay.report.last(7)==progress);
    v12::ble_acquisition_poll(fake_now);
    fake_now=progress+16000000;
    publish(7,7,false);publish(9,6,false);publish(10,7,true);
    assert(relay.report.last(7)==progress&&!v12::pinned_stream_listening(fake_now));
    publish(10,7,false);assert(relay.report.last(7)==fake_now);
    assert(v12::pinned_stream_listening(fake_now)&&!v12::following(fake_now));
    assert(!v12::admission_due(fake_now,false));
    v12::ble_acquisition_poll(fake_now);
    assert(!v12::parent_diagnostic.pending());
    v12::active_poll(fake_now);
    assert(v12::synced&&v12::rc_bound()&&!v12::peer.connecting&&relay.lease_until==lease&&v12::anchor.until==until);
    if(which.ends_with("silence")){
      fake_now+=v12::Rc7Client::PeriodicSilenceUs;
      publish(10,7,false); // Duplicate cannot restart freshness.
    }else if(which.ends_with("epoch")){++v12::sync_capture_epoch;}
    else if(which=="relay-pinned-lease"){relay.lease_until=fake_now;}
    else if(which.ends_with("replay")){v12::anchor.context_until=fake_now;}
    else if(which.ends_with("renew")){relay.renew_at=fake_now;assert(v12::admission_due(fake_now,false));return;}
    else if(which.ends_with("auto")){v12::parent_selection.target(0,false);}
    else if(which.ends_with("live-lease")){
      fake_now=progress+60000000;
      relay.lease_until=v12::anchor.context_until=fake_now+10000000;
      v12::anchor.uncertainty=1000;assert(v12::anchor.valid(fake_now));
      publish(11,7,false);
      v12::ble_acquisition_poll(fake_now);
      assert(v12::pinned_stream_listening(fake_now)&&!v12::parent_diagnostic.pending());
      assert(!v12::following(fake_now)&&v12::anchor.until==until);
      fake_now=relay.lease_until;
      relay.report.observe(fake_now,7,12);
    }
    assert(!v12::pinned_stream_listening(fake_now)&&!v12::following(fake_now));
    return;
  }
#endif
  fake_now=until+v12::G1Anchor::RebootstrapGapUs;
  if(which.find("-unmapped-")!=std::string::npos){
#ifdef PTOB_N30
   const auto& path=relay.receiver.path;
   rc7_packet packet{};
   packet.origin={501,601,2,fake_now*1000-1000000000,fake_now*1000+650000000,INT64_C(1700000000000000000),62500000,0,0};
   packet.sender=777;packet.boot=877;packet.train=packet.epoch=5;packet.publication=10;
   packet.depth=path.depth;packet.slot=path.node[path.depth].slot;
   assert(!rc7_origin_sign(packet.proof,&packet.origin,&v12::provision.group));
   v12::Periodic row{};row.identity=777;row.length=190;
   v12::sync_capture_epoch=9;row.signal_epoch=which.ends_with("-epoch")?8:9;
   assert(!rc7_encode(row.bytes,&packet,&path,&v12::provision.group));
   const auto receive=[&](){row.at=fake_now;assert(v12::periodic.push(row));v12::periodic_poll(fake_now);};
   if(which.ends_with("-duplicate")){
    fake_now-=v12::Rc7Client::PeriodicSilenceUs;receive();fake_now+=v12::Rc7Client::PeriodicSilenceUs;
   }
   if(which.ends_with("-standby")){fake_now-=1200000;receive();fake_now+=1200000;}
   else receive();
   assert(!v12::parent_selection.quality().last_rx&&relay.progress_at==progress);
#endif
  }else if(!which.ends_with("-rx-silence"))v12::parent_selection.delivered(5,10,fake_now-1);
  if(which.ends_with("-replay-expiry"))v12::anchor.context_until=fake_now;
  if(which.ends_with("-lease-expiry"))relay.lease_until=fake_now;
  v12::active_poll(fake_now);
  if(which.ends_with("-standby")){
   assert(v12::rc_bound()&&v12::synced&&v12::sync_handle==9&&!v12::sync_cleanup_requested);
   assert(relay.lease_until==lease&&relay.progress_at==progress&&v12::anchor.until==until);
   assert(!v12::following(fake_now)&&!v12::corrected_clock.covers(fake_now,fake_now));
   fake_now=progress+v12::BleAcquisitionPolicy::StallUs;
   v12::parent_selection.delivered(5,11,fake_now-1);
   v12::active_poll(fake_now);
  }
  assert(!v12::rc_bound()&&!v12::anchor.source&&!v12::following(fake_now));
  pump_cleanup();assert(!v12::synced&&!v12::fault);
}
#endif
// The baseline client fixture uses legacy relay control. The N30 and
// recovery-enabled W12 fixtures exercise managed BLE100 relay admission.
#if (defined(PTOB_N30) || defined(PTOB_W12_BLE_RECOVERY)) && !defined(PTOB_TWATCH)
[[maybe_unused]] constexpr uint64_t RelayConnectUs=4000000,RelayRetryFloorUs=8000000;
#else
[[maybe_unused]] constexpr uint64_t RelayConnectUs=2000000,RelayRetryFloorUs=20000000;
#endif

int main(int argc,char** argv){
 assert(argc==2);const std::string which=argv[1];const uint8_t mac[]={2,3,4,5,6,7};
 assert(v12::r2_init(44,mac)&&v12::r2_host_init()&&v12::r2_host_sync());step(8);v12::stop_scan();
 if(which=="n30-startup-gm"){
  v12::start_scan();assert(scan_active&&v12::scan);const auto at=fake_now;
  v12::Discovery d{};d.props=1;d.sid=12;d.interval=50;d.rssi=-60;d.at=fake_now;d.length=25;
  d.bytes[0]=24;d.bytes[1]=0xff;auto* b=d.bytes+2;b[0]='G';b[1]='1';b[2]=1;
  r2_group_put(b+3,v12::provision.group.id,8);r2_group_put(b+11,v12::provision.group.epoch,4);r2_group_put(b+15,501,8);d.address=v12::canonical(501);
  assert(v12::discoveries.push(d));v12::active_poll(fake_now);
  assert(fake_now==at&&connected==1&&v12::peer.connecting&&v12::peer.identity==501&&!v12::peer.relay);
  assert(!scan_active&&!v12::scan&&!v12::scan_retry_at&&!v12::scan_retry_until&&!v12::fault);
  assert(!v12::anchor.source&&!v12::following(fake_now)); // Locator never supplies time/authentication.
  std::puts("PASS first GM report cancels actual scanner and initiates fresh JOIN without collection delay");return 0;
 }
 fake_now=100000000;v12::window_start=v12::G1Window::start(fake_now);
 v12::anchor={true,501,601,UINT64_C(1700000000000000)+fake_now,fake_now,fake_now+1500000,2,3,160000};
 v12::joined_peer=501;v12::joined_boot=601;v12::member=true;
 v12::parent_selection.bind(501,601,2,fake_now);v12::parent_selection.tick(fake_now,true,false);v12::parent_selection.delivered(3,10,fake_now);
 v12::sync_identity=501;v12::sync_address=v12::canonical(501);v12::synced=true;v12::sync_handle=9;
 v12::Rc7PermissionInspect::seed(v12::corrected_clock,v12::anchor,fake_now);v12::admission_policy.acquired();
 assert(!v12::lock_protected(fake_now)&&v12::following(fake_now));
 const auto until=v12::anchor.until,deadline=v12::anchor.deadline();
 if(which=="n30-failed-lock-discovery"||which=="n30-flickering-gm-roam"){
  const auto start=fake_now;
  if(which=="n30-failed-lock-discovery"){
   // A failed trial plus a transient raw lock must not discard discovery.
   fake_now+=60000000;v12::parent_selection.locked(false,fake_now);
   assert(v12::parent_selection.needs_alternative());
   v12::anchor.at=fake_now;v12::anchor.until=fake_now+1500000;
   v12::Rc7PermissionInspect::seed(v12::corrected_clock,v12::anchor,fake_now);
   v12::Rc7PermissionInspect::allow_lock(v12::corrected_clock);
   assert(v12::lock_protected(fake_now));
  }else{
   for(uint64_t dt=0;dt<=90000000;dt+=62500){
    fake_now=start+dt;v12::parent_selection.locked(dt%20000000<4000000,fake_now);
    if(v12::parent_selection.needs_alternative())break;
   }
   assert(v12::parent_selection.needs_alternative());
   v12::anchor.at=fake_now;v12::anchor.until=fake_now+1500000;
   v12::Rc7PermissionInspect::seed(v12::corrected_clock,v12::anchor,fake_now);
  }
  v12::window_start=v12::G1Window::start(fake_now);
  v12::parent_selection.seen(501,false,-95,fake_now-50000);
  v12::parent_selection.seen(777,true,-40,fake_now-50000,true);
  v12::locator_ids[0]=501;v12::locators[0].address=v12::sync_address;v12::locators[0].sid=12;v12::locators[0].at=fake_now;
  v12::locator_ids[1]=777;v12::locators[1].address=v12::canonical(777);v12::locators[1].sid=13;v12::locators[1].at=fake_now;
  const auto until=v12::anchor.until,deadline=v12::anchor.deadline();
  v12::active_poll(fake_now);
  assert(connected==1&&v12::peer.identity==777&&v12::peer.relay&&!v12::fault);
  assert(v12::anchor.until==until&&v12::anchor.deadline()==deadline);
 }else if(which=="n30-source-return"||which=="n30-source-return-same-epoch"){
  const auto lost=fake_now+60000000;fake_now=lost;
  v12::parent_selection.locked(false,fake_now);assert(v12::parent_selection.needs_alternative());
  // The GM remains powered but its signed time/replay scope expires. The
  // actual owner must drain its old PA and retire authority before discovery.
  v12::anchor.context_until=fake_now;v12::active_poll(fake_now);pump_cleanup();step(8);
  assert(!v12::parent_selection.parent()&&!v12::anchor.source&&!v12::following(fake_now));
  assert(!v12::synced&&!v12::sync_pending&&!v12::fault);
  fake_now=lost+60000000;v12::window_start=v12::G1Window::start(fake_now);
  v12::parent_selection.seen(501,false,-30,fake_now-50000);
  assert(!v12::parent_selection.deferred(501,false,fake_now)); // Leader-loss fence cleared obsolete learning.
  const auto epoch=which=="n30-source-return"?3u:2u;
  const auto train=which=="n30-source-return"?4u:3u;
  // A fresh same-boot challenge exchange, not a cached clock/locator, must
  // restore FOLLOW even though this parent's advisory failure is remembered.
  fresh_direct(501,601,epoch,train);
  assert(connected==1&&v12::parent_selection.parent()==501&&!v12::fault);
  assert(v12::anchor.boot==601&&v12::anchor.source_epoch==epoch&&v12::anchor.publication==train);
  assert(!v12::parent_selection.needs_alternative()); // New trial; JOIN is still not precision lock.
  assert(!v12::corrected_clock.covers(fake_now,fake_now));
#ifdef PTOB_N30
 }else if(which.starts_with("n30-rc7-")){
  relay_permission_gap_case(which,until);
#endif
 }else if(which=="n30-relay-retry-budget"){
  // A previously good, now unlocked GM keeps getting control opportunities.
  // Its 10s retries can permanently starve the shared 20s/60s relay budget.
  const auto begin=fake_now;
  for(unsigned i=0;i<6;i++)v12::admission_policy.started(begin+i*10000000);
  fake_now=begin+60000000;v12::parent_selection.locked(false,fake_now);
  assert(v12::parent_selection.needs_alternative());
  unsigned gm_attempts=0;bool relay_attempted=false;
  for(unsigned seconds=0;seconds<=60;seconds+=10){
   fake_now=begin+60000000+seconds*1000000;
   v12::anchor.at=fake_now;v12::anchor.until=fake_now+1500000;
   v12::Rc7PermissionInspect::seed(v12::corrected_clock,v12::anchor,fake_now);
   v12::Discovery relay{};relay.address=v12::canonical(777);relay.sid=13;relay.at=fake_now;
   const auto attempts=connected;v12::connect(relay,777,fake_now,true);
   if(connected!=attempts){assert(v12::peer.relay&&v12::peer.identity==777);relay_attempted=true;break;}
   v12::Discovery gm{};gm.address=v12::sync_address;gm.sid=12;gm.at=fake_now;
   v12::connect(gm,501,fake_now);
   if(connected!=attempts){
    ++gm_attempts;ble_gap_event e{};e.type=BLE_GAP_EVENT_CONNECT;e.connect.status=1;
    v12::gap(&e,conn_arg);assert(!v12::peer.connecting&&v12::peer.handle==v12::None);
   }
  }
  std::printf("retry budget: GM attempts=%u relay attempted=%u\n",gm_attempts,unsigned(relay_attempted));
  assert(relay_attempted&&gm_attempts<=1&&!v12::fault);
 }else if(which=="gm-dwell"||which=="gm-lock-fallback"||which=="gm-lock-search"||which=="gm-locked-retain"){
  if(which=="gm-locked-retain")for(auto t=fake_now+57000000;t<=fake_now+59000000;t+=62500)v12::parent_selection.locked(true,t);
  fake_now+=which=="gm-dwell"?59999999:60000000;
  v12::window_start=v12::G1Window::start(fake_now);
  v12::anchor.at=fake_now;v12::anchor.until=fake_now+1500000;
  v12::Rc7PermissionInspect::seed(v12::corrected_clock,v12::anchor,fake_now);
  if(which=="gm-locked-retain")v12::Rc7PermissionInspect::allow_lock(v12::corrected_clock);
  v12::parent_selection.tick(fake_now,true,false);v12::parent_selection.delivered(3,11,fake_now);
  v12::parent_selection.seen(501,false,-20,fake_now-50000);
  v12::parent_selection.seen(777,true,-85,fake_now-50000,true);
  v12::locator_ids[0]=501;v12::locators[0].address=v12::sync_address;v12::locators[0].sid=12;v12::locators[0].at=fake_now;
  v12::locator_ids[1]=777;v12::locators[1].address=v12::canonical(777);v12::locators[1].sid=13;v12::locators[1].at=fake_now;
  if(which=="gm-lock-search")for(auto& id:v12::locator_ids)id=0;
  const auto signed_until=v12::anchor.until,replay=v12::anchor.deadline();
  assert(v12::precision_reserved(fake_now));
  v12::active_poll(fake_now);
  if(which=="gm-lock-search"){
   assert(v12::parent_selection.needs_alternative()&&scan_active&&connected==0);
   assert(v12::precision_reserved(fake_now));
  }else if(which=="gm-lock-fallback"){
   assert(v12::parent_selection.needs_alternative());
   assert(connected==1&&v12::peer.identity==777&&v12::peer.relay);
   assert(v12::peer.parent_reason==v12::G1ParentReason::LockTrial);
   assert(v12::precision_reserved(fake_now)); // Keep the physical stream until fresh admission.
  }else{
   assert(!v12::parent_selection.needs_alternative());
   assert(connected==1&&v12::peer.identity==501&&!v12::peer.relay&&!scan_active);
  }
  assert(v12::anchor.until==signed_until&&v12::anchor.deadline()==replay&&!v12::fault);
 }else if(which=="relay-failed-gm"){
  fake_now+=60000000;v12::parent_selection.locked(false,fake_now);
  assert(v12::parent_selection.deferred(501,false,fake_now));
  v12::parent_selection.seen(777,true,-85,fake_now,true);v12::parent_selection.bind(777,877,2,fake_now);
  fake_now+=30000000;v12::window_start=v12::G1Window::start(fake_now);
  v12::joined_peer=v12::sync_identity=777;v12::joined_boot=877;v12::sync_address=v12::canonical(777);
  auto& path=v12::rc_client.receiver.path;path.depth=1;path.source_epoch=2;
  path.node[0].id=501;path.node[0].boot=601;path.node[1].id=777;path.node[1].boot=877;
  v12::rc_client.receiver.clock.bound=true;v12::rc_client.utc_known=true;
  v12::rc_client.lease_until=v12::rc_client.renew_at=fake_now+300000000;v12::rc_client.progress_at=fake_now;
  v12::anchor.at=fake_now;v12::anchor.until=fake_now+1500000;
  v12::Rc7PermissionInspect::seed(v12::corrected_clock,v12::anchor,fake_now);
  v12::Rc7PermissionInspect::allow_lock(v12::corrected_clock);
  for(auto t=fake_now-2000000;t<=fake_now;t+=62500)v12::parent_selection.locked(true,t);
  v12::parent_selection.tick(fake_now,true,false);v12::parent_selection.delivered(3,11,fake_now);
  assert(v12::lock_protected(fake_now));v12::gm_discovery.next=fake_now;
  // Real timer reads advance between precision processing and lock reporting.
  // The later GM-deferral check must use that same fresh time.
  priority_timer_step=1;v12::active_poll(fake_now);priority_timer_step=0;
  assert(v12::parent_selection.deferred(501,false,fake_now));
  assert(!v12::gm_discovery.active(fake_now)&&!scan_active&&connected==0);
 }else if(which=="quality-dip"){
  v12::start_scan();assert(!scan_active);
  scan_active=v12::scan=true;v12::active_poll(fake_now);
  assert(!scan_active&&connected==1&&v12::peer.identity==501);
  assert(v12::anchor.until==until&&v12::anchor.deadline()==deadline&&!v12::lock_protected(fake_now));
 }else if(which=="warm-window"||which=="cold-window"){
  if(which=="cold-window")v12::synced=false;
  v12::Discovery d{};d.address=v12::sync_address;v12::connect(d,501,fake_now);
  assert(connected==1&&last_init_interval==32&&last_init_window==(which=="warm-window"?8:32));
  assert(v12::peer.attempt_until==fake_now+4000000&&v12::peer.exchange.until==fake_now+R2_GROUP_JOIN_LIFETIME_US);
 }else if(which=="legacy-control"||which=="relay-control"||which=="control-gatt"){
  const bool relay=which=="relay-control";
  if(which=="legacy-control")v12::listening_percent=50;
  v12::Discovery d{};d.address=v12::sync_address;v12::connect(d,501,fake_now,relay);
  assert(connected==1&&last_supervision==(which=="control-gatt"?50u:10u));
  const auto budget=relay?RelayConnectUs:(which=="control-gatt"?4000000:2000000);
  assert(v12::peer.attempt_until==fake_now+budget);
  const auto original=v12::peer.exchange.until;
  if(which=="control-gatt"){
    fake_now+=2500000;ble_gap_event e{};e.type=BLE_GAP_EVENT_CONNECT;v12::gap(&e,conn_arg);
    assert(!v12::peer.dead&&v12::peer.gatt_until==original&&v12::peer.exchange.until==original);
  }
 }else if(which=="control-stop-bound"){
  v12::Discovery d{};d.address=v12::sync_address;v12::connect(d,501,fake_now);
  cancel_missing=true;v12::r2_stop();step();const auto original=v12::client.stop_deadline_us;
  assert(original&&original< v12::peer.attempt_until);
  fake_now=original;step();assert(v12::fault&&!v12::r2_status().off_ack&&v12::client.stop_deadline_us==original);
 }else if(which=="control-delayed"||which=="control-old"||which=="control-expired"){
  v12::peer={};v12::peer.identity=501;v12::peer.handle=22;v12::peer.incarnation=++v12::incarnation;
  const auto age=which=="control-old"?1000000:200000;
  assert(!r2_group_join_begin(&v12::peer.exchange,false,v12::provision.identity,501,44,77,fake_now-age-1000));
  auto& x=v12::peer.exchange;x.peer_boot=601;x.remote_nonce=88;x.proof_at=fake_now-age-1000;x.challenged=true;
  if(which=="control-expired")x.until=fake_now-100000;
  r2_join_record reply{};reply.kind=R2_JOIN_ACCEPT;reply.sender=501;reply.receiver=v12::provision.identity;
  reply.sender_boot=601;reply.receiver_boot=44;reply.client_nonce=77;reply.server_nonce=88;reply.sequence=2;
  reply.created_us=fake_now-age;reply.echo_us=x.proof_at;std::strcpy(reply.name,"Fixture");
  v12::Incoming row{};row.length=R2_GROUP_JOIN_BYTES;row.at=fake_now-age;row.incarnation=v12::peer.incarnation;
  assert(!r2_group_join_encode(row.bytes,&reply,&v12::provision.group));assert(v12::incoming.push(row));
  // Simulate delivery while an earlier control-plane call is yielding.
  v12::receive_join(which=="control-delayed"?row.at-1:row.at);
  assert(v12::join_accepts==(which=="control-delayed"?1u:0u));
  assert(v12::anchor.until==until&&v12::anchor.deadline()==deadline&&!v12::fault);
 }else if(which=="precision-delayed"){
  priority_packet();fake_now+=60000;const auto before=v12::relay_ok,bad=v12::p1_bad;v12::periodic_poll(fake_now);
  assert(v12::relay_ok==before&&v12::p1_bad==bad+1&&!v12::fault);
 }else if(which=="retry-bound"||which=="retry-unreserved"||which=="retry-relay"){
  v12::anchor.uncertainty=225000;v12::peer={};v12::peer.identity=v12::joined_peer;
  v12::admission_policy.acquired();
  if(which=="retry-unreserved")v12::sync_identity=999;
  if(which=="retry-relay")v12::peer.relay=true;
  const auto original=v12::anchor.deadline();
  const auto random=UINT64_C(0x91919191);
  const auto floor=which=="retry-relay"?RelayRetryFloorUs:5000000;
  const auto jitter=which=="retry-bound"?original-fake_now-10000000:floor;
  v12::failed_admission(fake_now);
  assert(v12::admission_policy.retry_at==fake_now+floor+random%(jitter+1));
  assert(v12::anchor.deadline()==original&&v12::anchor.until==until&&!v12::fault);
 }else if(which=="control-drain"||which=="batch-budget"){
  v12::peer={};v12::peer.identity=501;v12::peer.handle=22;v12::peer.incarnation=++v12::incarnation;
  v12::peer.stage=2;v12::peer.gatt_until=fake_now+2000000;
  assert(!r2_group_join_begin(&v12::peer.exchange,false,v12::provision.identity,501,44,77,fake_now));
  const auto received=v12::relay_ok;
  if(which=="batch-budget")for(unsigned i=0;i<8;i++)priority_packet();
  priority_inject=true;priority_delay=which=="control-drain";v12::active_poll(fake_now);
  if(which=="control-drain")assert(priority_empty_before_write&&v12::relay_ok==received+1);
  else{
   assert(!priority_empty_before_write&&v12::relay_ok==received+8&&v12::periodic.count==1);
   v12::active_poll(fake_now);assert(v12::relay_ok==received+9&&v12::periodic.count==0);
  }
  assert(!v12::fault);
 }else{
  if(which=="source-expiry")v12::anchor.until=fake_now;
  else if(which=="model-expiry")v12::Rc7PermissionInspect::expire(v12::corrected_clock,fake_now);
  else if(which=="capture-gap")fake_now+=250000;
  else if(which=="wrong-parent")v12::sync_identity=999;
  else if(which=="clock-failure")priority_clock_ok=false;
  else assert(false);
  v12::start_scan();
#ifdef PTOB_N30
  if(which=="source-expiry"){
   assert(!scan_active&&!v12::following(fake_now)&&v12::direct_acquisition_reserved(fake_now)&&!v12::fault);
  }else
#endif
  assert(scan_active&&!v12::fault);
 }
 std::puts("PASS production precision scheduling, unchanged quality/expiry and bounded ownership");
}
