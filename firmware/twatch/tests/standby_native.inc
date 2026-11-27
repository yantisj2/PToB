// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
void watch_standby_case(const std::string& name){
 using namespace v12;
 constexpr uint64_t Gm=501,Parent=777,Other=888;
 constexpr int64_t Offset=INT64_C(1700000000000000000);
 auto& w=watch_standby;
 WatchStandby::Sample repeated{};
 for(unsigned i=0;i<9;++i)repeated.observe(fake_now+i*62500,i+2,1);
 assert(repeated.reports==9&&repeated.carriers==1&&!repeated.ready(fake_now+500000));
 auto& relay=rc_client;
 auto& path=relay.receiver.path;
 path.source_epoch=2;path.depth=1;
 path.node[0]={Gm,601,3,2,0,0};path.node[1]={Parent,877,5,5,1,1};
 assert(rc7_path_valid(&path));
 relay.receiver.clock.bound=relay.utc_known=true;
 relay.lease_until=relay.renew_at=fake_now+60000000;relay.progress_at=fake_now;
 joined_peer=sync_identity=Parent;joined_boot=877;member=synced=true;
 sync_handle=9;sync_capture_epoch=9;sync_address=sync_owner_address=canonical(Parent);
 parent_selection.bind(Parent,877,5,fake_now,true);
 anchor={true,Gm,601,uint64_t(Offset/1000)+fake_now,fake_now,fake_now+2000000,2,3,1000,relay.lease_until,301};
 Rc7PermissionInspect::seed(corrected_clock,anchor,fake_now);
 const bool stale_accept=name=="watch-standby-stale-accept";
 const bool healthy_gm=name=="watch-standby-healthy-gm"||stale_accept;
 const bool healthy_direct=name=="watch-standby-healthy-direct";
 if(name=="watch-standby-parent-release"){
  assert(!r2_watch_release_parent());
  parent_diagnostic.target=Parent;parent_diagnostic.state=3;parent_selection.target(Parent);
  publish(fake_now);
  const auto until=anchor.until,lease=rc_client.lease_until;
  assert(r2_watch_release_parent()&&!r2_watch_release_parent());
  step();
  assert(parent_diagnostic.target==0&&!parent_selection.pinned()&&joined_peer==Parent);
  assert(following(fake_now)&&synced&&sync_handle==9&&anchor.until==until&&rc_client.lease_until==lease);
  std::puts("PASS host releases a diagnostic pin while the authenticated relay and capture remain active");
  return;
 }
 const bool scheduled=healthy_gm||healthy_direct;
 const auto relay_path=path;
 if(healthy_direct){
  relay.fence();joined_peer=sync_identity=Gm;joined_boot=601;
  sync_address=sync_owner_address=canonical(Gm);
  anchor.context_until=0; // Direct JOIN refreshes the anchor rather than a relay lease.
  anchor.uncertainty=130000;
  assert(direct_session.begin(anchor,fake_now,0));
  assert(anchor.urgent(fake_now)&&!direct_session.due(anchor,fake_now));
  parent_selection.bind(Gm,601,2,fake_now);
 }
 watch_standby_clock(fake_now);
 assert(w.ever_timed&&w.incumbent==(healthy_direct?Gm:Parent));
 if(name=="watch-standby-old-drain"){
  synced=false;sync_handle=None;sync_drain_until=fake_now-1;
  watch_standby_admitted(fake_now);
  assert(w.active(fake_now)&&w.phase_until==fake_now+WatchStandby::DrainUs);
  synced=true;sync_drain_until=fake_now+31;
  watch_standby_admitted(fake_now);
  assert(w.phase_until==sync_drain_until);
  return;
 }
 if(scheduled){
  const auto due=w.next_live_probe;assert(due==fake_now+WatchStandby::InitialProbeUs);
  watch_standby_clock(due-1);assert(!w.round(due-1));
  fake_now=due;anchor.at=fake_now;anchor.utc=uint64_t(Offset/1000)+fake_now;anchor.until=fake_now+2000000;
  Rc7PermissionInspect::seed(corrected_clock,anchor,fake_now);
  if(healthy_direct)assert(anchor.urgent(fake_now)&&!direct_session.due(anchor,fake_now));
  watch_standby_clock(fake_now);
  if(healthy_direct){
   assert(!w.round(fake_now)&&!w.scheduled&&synced&&sync_handle==9);
   anchor.until=fake_now;Rc7PermissionInspect::expire(corrected_clock,fake_now);
   watch_standby_clock(fake_now);fake_now+=WatchStandby::ScoutLoss;watch_standby_clock(fake_now);
   assert(w.round(fake_now)&&!w.preference_round&&w.scan_due(fake_now));
   const auto retry=w.next_probe;
   // Same GM and boot after the first loss. Keep the original cooldown.
   for(auto at:{retry-UINT64_C(6000000),retry-1}){
    fake_now=at;anchor.at=at;anchor.utc=uint64_t(Offset/1000)+at;anchor.until=at+2000000;
    assert(direct_session.begin(anchor,at,0));
    Rc7PermissionInspect::seed(corrected_clock,anchor,at);watch_standby_clock(at);
    assert(!w.round(at)&&w.next_probe==retry);
   }
   anchor.until=fake_now;Rc7PermissionInspect::expire(corrected_clock,fake_now);
   watch_standby_clock(fake_now);fake_now+=WatchStandby::ScoutLoss;watch_standby_clock(fake_now);
   assert(w.round(fake_now)&&w.scan_due(fake_now)&&w.probes==2&&!w.scheduled);
   return;
  }
  assert(w.round(fake_now)&&w.scheduled==1&&w.preference_round&&w.scan_due(fake_now));
  assert(w.next_live_probe==fake_now+WatchStandby::ProbeIntervalUs);
  step();assert(scan&&synced&&sync_handle==9);
 }
 if(name=="watch-standby-multiple-relays"){
  w.preference_round=true;w.round_until=fake_now+WatchStandby::Budget;
  for(unsigned i=0;i<3;++i){
   rc7_control c{};c.type=RC7_CAPABILITY;c.sender=Other+i;c.sender_boot=988+i;c.next_challenge=99;c.publishing=true;
   c.path=relay_path;c.path.node[1]={c.sender,c.sender_boot,8,8,2,1};
   Discovery locator{};locator.at=fake_now;locator.rssi=int8_t(-51-i*10);
   locator.address=canonical(c.sender);locator.sid=13;locator.props=1;locator.length=RC_DYNAMIC_CAPABILITY_BYTES+2;
   locator.bytes[0]=RC_DYNAMIC_CAPABILITY_BYTES+1;locator.bytes[1]=255;
   assert(!rc7_capability_encode(locator.bytes+2,&c,&provision.group));
   watch_standby_observe(locator,fake_now);
  }
  w.tried=1; // The GM already received this survey's first slot.
  for(unsigned i=0;i<3;++i){
   assert(watch_standby_poll(fake_now)&&w.pending&&w.current.id==Other+i);
   assert(synced&&sync_handle==9&&w.relay_attempts==i+1);
   ble_gap_event refusal{};refusal.type=BLE_GAP_EVENT_PERIODIC_SYNC;refusal.periodic_sync.status=1;
   watch_standby_gap(&refusal,reinterpret_cast<void*>(uintptr_t(w.generation)));
   assert(!w.owned());
   fake_now+=10000;
  }
  assert(!watch_standby_poll(fake_now)&&!w.round(fake_now)&&following(fake_now));
  w.round_until=fake_now+WatchStandby::Budget;w.tried=1;
  w.locators[1].last_probe=fake_now;
  assert(watch_standby_poll(fake_now)&&w.current.id==Other+1);
  std::puts("PASS healthy watch samples three alternate relays with one standby owner and rotates the next survey");
  return;
 }
 const bool choose_relay=name!="watch-standby-gm"&&!healthy_gm;
 Discovery d{};d.at=fake_now;d.rssi=-51;
 if(choose_relay){
  rc7_control c{};c.type=RC7_CAPABILITY;c.sender=Other;c.sender_boot=988;c.next_challenge=99;c.publishing=true;
  c.path=relay_path;c.path.node[1]={Other,988,8,8,2,1};
  assert(rc7_path_valid(&c.path));
  d.address=canonical(Other);d.sid=13;d.props=1;d.length=RC_DYNAMIC_CAPABILITY_BYTES+2;
  d.bytes[0]=RC_DYNAMIC_CAPABILITY_BYTES+1;d.bytes[1]=255;
  assert(!rc7_capability_encode(d.bytes+2,&c,&provision.group));
 }else{
  d.address=canonical(Gm);d.sid=12;d.interval=50;d.props=0;
 }
 if(!healthy_gm)watch_standby_observe(d,fake_now);
 const auto target=choose_relay?Other:Gm;
 const unsigned slot=choose_relay?1:0;
 assert(w.locators[slot].id==(healthy_gm?0:target));
 const auto original_anchor=anchor.until;
 const bool progressing=name=="watch-standby-gm"||name=="watch-standby-relay"||healthy_direct;
 if(!scheduled&&!progressing){
  anchor.until=fake_now;Rc7PermissionInspect::expire(corrected_clock,fake_now);
  watch_standby_clock(fake_now);
  fake_now+=WatchStandby::ScoutLoss;
  watch_standby_clock(fake_now);
  assert(w.round(fake_now)&&w.next_probe==fake_now+WatchStandby::Cooldown);
 }else if(!scheduled){
  w.round_until=fake_now+WatchStandby::Budget;
 }
 fake_now=std::max(fake_now,w.scan_until);
 if(scheduled){anchor.until=fake_now+2000000;Rc7PermissionInspect::seed(corrected_clock,anchor,fake_now);}
 assert(watch_standby_poll(fake_now)&&w.pending&&synced&&sync_handle==9);
 assert(scan&&ble_gap_disc_active()&&w.scan_due(fake_now));
 if(scheduled){
  step();assert(w.pending&&scan&&ble_gap_disc_active()&&sync_handle==9);
 }
 assert(w.current.id==target&&same_address(w.current.locator.address,d.address));
 const auto cookie=reinterpret_cast<void*>(uintptr_t(w.generation));
 ble_gap_event event{};
 event.type=BLE_GAP_EVENT_PERIODIC_SYNC;
 event.periodic_sync.sync_handle=12;event.periodic_sync.sid=12;event.periodic_sync.per_adv_ival=50;
 event.periodic_sync.adv_addr=d.address;
 if(name=="watch-standby-cancel-race"){
  const auto cancellations=sync_cancel_calls;
  const auto deadline=fake_now+WatchStandby::DrainUs;
  assert(!watch_standby_drain(fake_now,deadline)&&w.pending&&w.draining);
  fake_now+=G1Window::SyncCancelGrace-1;
  assert(!watch_standby_drain(fake_now,deadline)&&sync_cancel_calls==cancellations);
  watch_standby_gap(&event,cookie);
  assert(w.handle==12&&!w.pending&&w.drain_until==deadline);
  assert(watch_standby_drain(fake_now,deadline)&&sync_cancel_calls==cancellations);
  assert(!w.owned()&&!fault&&synced&&sync_handle==9);
  return;
 }
 if(name=="watch-standby-off-race"||name=="watch-standby-off-timeout"){
  const auto deadline=fake_now+2000000;
  r2_stop();r2_host_poll();pump_cleanup();
  assert(w.pending&&w.draining&&w.drain_until==deadline&&synced);
  fake_now+=500000;
  r2_host_poll();pump_cleanup();
  assert(!fault&&!r2_watch_host_suspend()&&w.drain_until==deadline);
  if(name=="watch-standby-off-timeout"){
   fake_now=deadline;r2_observe(fake_now);r2_host_poll();
   assert(fault&&w.owned()&&!r2_watch_host_suspend());return;
  }
  // The alternate synchronizes as cancellation is in flight. Neither it
  // nor its now invalid locator may be promoted into the primary context.
  watch_standby_gap(&event,cookie);
  assert(w.handle==12&&!w.pending&&w.draining&&w.drain_until==deadline);
  pump_cleanup();r2_host_poll();pump_cleanup();r2_host_poll();
  assert(!w.owned()&&!synced&&!fault&&r2_watch_host_suspend());
  return;
 }
 assert(!watch_standby_gap(&event,cookie)&&w.handle==12&&!w.pending);
 assert(!w.scan_due(fake_now));
 assert(owners_active());
 if(name=="watch-standby-drain"){
  assert(watch_standby_stop(fake_now,0)&&!w.owned());
  assert(sync_handle==9&&synced);
  std::puts("PASS second owner retires without ending primary");
  return;
 }
 const unsigned reports=scheduled?12:9;
 auto send_report=[&](unsigned i){
  const uint64_t ns=fake_now*1000;
  uint8_t wire[190]{};
  if(choose_relay){
   rc7_packet p{};
   p.origin={Gm,601,2,ns-600000000,ns+600000000,Offset,62500000,0,0};
   p.sender=Other;p.boot=988;p.train=p.epoch=8;p.publication=i+2;p.depth=1;p.slot=2;
   p.count=1;p.correction[0]={i+1,uint16_t(i),4,1,1000,ns-62500000,1000};
   assert(!rc7_origin_sign(p.proof,&p.origin,&provision.group));
   assert(!rc7_encode(wire,&p,&w.current.path,&provision.group));
  }else{
   r2_relay_packet p{};
   p.origin={0,1,601,2,ns-600000000,ns+600000000,62500000,Offset,0,0};
   p.route={0,0,0,0,601,3,i+2,2,1,UINT32_MAX};
   p.count=1;p.correction[0]={i+1,uint16_t(i),4,ns*2/125,1};
   const uint64_t ids[4]={Gm,0,0,0};uint8_t proof[32]{};
   assert(!r2_group_origin_sign3(proof,&p.origin,&provision.group,ids));
   assert(!r2_group_relay_encode3(wire,&p,proof,&provision.group,ids));
  }
  event={};event.type=BLE_GAP_EVENT_PERIODIC_REPORT;
  event.periodic_report.sync_handle=12;event.periodic_report.data=wire;event.periodic_report.data_length=190;
  if(i==0){
   wire[50]^=1;
   watch_standby_gap(&event,cookie);watch_standby_poll(fake_now);
   assert(!w.sample.reports);wire[50]^=1;
   watch_standby_gap(&event,reinterpret_cast<void*>(uintptr_t(w.generation+1)));
   assert(!w.reports.count);
  }
  watch_standby_gap(&event,cookie);
  watch_standby_gap(&event,cookie); // Same callback/publication cannot score twice.
  if(healthy_gm&&i+1==reports)w.round_until=fake_now+1;
  watch_standby_poll(fake_now);
 };
 for(unsigned i=0;i<reports;++i){
  send_report(i);
  if(scheduled&&i+1<reports)assert(!connected&&sync_handle==9);
  // A normal GM train can lose intervening reports while the relay remains
  // primary. The qualifying sparse sample runs beyond the old listen limit.
  if(i+1<reports)fake_now+=healthy_gm?125000:62500;
 }
 assert(w.sample.ready(fake_now)&&w.sample.reports==reports&&w.sample.carriers==reports);
 assert((choose_relay?w.relay_auth:w.gm_auth)==reports&&(choose_relay?w.relay_reports:w.gm_reports)==2*reports+1);
 assert(sync_handle==9&&sync_capture_epoch==9&&w.locators[slot].qualified_at);
 if(healthy_gm){
  ++fake_now;assert(!w.round(fake_now)&&w.active(fake_now));
  assert(w.preferred_requests==1&&following(fake_now)&&joined_peer==Parent&&watch_standby_exchange(fake_now));
  ble_gap_event connect_event{};connect_event.type=BLE_GAP_EVENT_CONNECT;
  gap(&connect_event,conn_arg);
  const auto deadline=w.phase_until;
  fake_now=w.sample.last+WatchStandby::SampleAge+300000;
  assert(!w.sample.ready(fake_now)&&watch_standby_exchange(fake_now)&&!watch_standby_exchange(fake_now,true));
  watch_standby_poll(fake_now);assert(peer.standby&&!peer.dead&&w.phase_until==deadline);
  assert(!watch_standby_exchange(deadline));
  step(3);
  r2_join_record request{};assert(!r2_group_join_decode(&request,output.back().data(),R2_GROUP_JOIN_BYTES,&provision.group));
  r2_join_record reply{};reply.kind=R2_JOIN_CHALLENGE;reply.sender=Gm;reply.receiver=provision.identity;
  reply.sender_boot=601;reply.receiver_boot=boot_id;reply.client_nonce=request.client_nonce;reply.server_nonce=99;
  reply.sequence=1;reply.created_us=fake_now+10000;reply.echo_us=request.created_us;std::strcpy(reply.name,"Standby GM");
  inject(reply);assert(joined_peer==Parent&&sync_handle==9);
  r2_join_record proof{};assert(!r2_group_join_decode(&proof,output.back().data(),R2_GROUP_JOIN_BYTES,&provision.group));
  reply.kind=R2_JOIN_ACCEPT;reply.sequence=2;reply.created_us+=10000;reply.echo_us=proof.created_us;
  reply.source_flags=1;reply.source_bound_us=40000;reply.root=Gm;reply.root_boot=601;reply.source_epoch=2;
  reply.publication=3;reply.utc_us=uint64_t(Offset/1000)+fake_now;reply.remaining_us=250000;
  assert(!watch_standby_exchange(fake_now,true));
  if(stale_accept){
   inject(reply);assert(joined_peer==Parent&&!w.admitted&&!w.handoffs);return;
  }
  send_report(reports);assert(watch_standby_exchange(fake_now,true));
  inject(reply);assert(w.admitted&&joined_peer==Gm&&!rc_bound());
  step(5);assert(w.handoffs==1&&synced&&sync_handle==12&&sync_identity==Gm&&!fault);
  assert(!corrected_clock.covers(fake_now,fake_now)); // Fresh physical timing still required.
  std::puts("PASS healthy relay surveys the GM, verifies fresh JOIN and adopts the sampled train");
  return;
 }
 if(progressing){
  assert(!connected&&!w.requested&&!w.requests&&(scheduled||anchor.until==original_anchor)&&following(fake_now));
  assert(choose_relay?w.relay_ready==1:w.gm_ready==1);
  fake_now=w.listen_until;watch_standby_poll(fake_now);
  assert(!w.owned()&&sync_handle==9);

  return;
 }
 assert(!following(fake_now)&&!corrected_clock.covers(fake_now,fake_now));
 assert(fake_now>=w.lost_since+WatchStandby::SwitchLoss);
 watch_standby_poll(fake_now);
 assert(connected==1&&peer.standby&&peer.identity==target&&w.requests==1&&watch_standby_exchange(fake_now));
 if(name=="watch-standby-recovery"){
  anchor.until=fake_now+1000000;Rc7PermissionInspect::seed(corrected_clock,anchor,fake_now);
  assert(!watch_standby_exchange(fake_now));
  watch_standby_poll(fake_now);
  assert(peer.dead&&joined_peer==Parent&&sync_handle==9&&following(fake_now));
  return;
 }
 // Complete a real authenticated RC7 READY against the recorded request.
 rc7_control cap{};
 cap.type=RC7_CAPABILITY;cap.sender=Other;cap.sender_boot=988;cap.next_challenge=99;cap.path=w.current.path;
 assert(relay.make_request(cap,provision.identity,boot_id,100,fake_now,false));
 rc7_control response{};response.type=RC7_RESPONSE;response.ready=true;
 response.sender=Other;response.sender_boot=988;response.target=provision.identity;response.target_boot=boot_id;
 response.nonce=100;response.next_challenge=101;response.challenge=99;response.sequence=relay.request.sequence;
 response.lease_us=relay.request.lease_us;response.path=cap.path;response.publication_floor=10;
 response.root_lo_ns=fake_now*1000-2000000;response.root_hi_ns=fake_now*1000+2000000;
 response.source_expires_ns=fake_now*1000+500000000;
 Incoming row{};row.length=RC_DYNAMIC_CONTROL_BYTES;
 assert(!rc7_control_encode(row.bytes,&response,&provision.group));
 peer.stage=6;receive_rc_control(row,fake_now);
 assert(w.admitted&&joined_peer==Other&&!following(fake_now)&&!rc_client.utc_known);
 pump_cleanup();
 assert(!synced&&sync_handle==None);
 peer={};
 assert(watch_standby_promote(fake_now)&&sync_handle==12&&synced&&!w.owned()&&w.handoffs==1);
 assert(!following(fake_now)&&!rc_client.utc_known&&sync_capture_epoch==w.promoted_epoch);
 event={};event.type=BLE_GAP_EVENT_PERIODIC_SYNC_LOST;event.periodic_sync_lost.sync_handle=12;
 watch_standby_gap(&event,cookie);
 assert(!synced&&sync_handle==None);
 std::puts("PASS fresh standby admission, primary drain, warm adoption and primary loss routing");
}
