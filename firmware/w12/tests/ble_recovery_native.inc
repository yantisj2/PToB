v12::Discovery locator(uint64_t id,int8_t rssi){
  v12::Discovery d{};d.props=1;d.sid=12;d.interval=50;d.rssi=rssi;d.at=fake_now;d.length=25;
  d.bytes[0]=24;d.bytes[1]=0xff;auto* b=d.bytes+2;b[0]='G';b[1]='1';b[2]=1;
  r2_group_put(b+3,v12::provision.group.id,8);r2_group_put(b+11,v12::provision.group.epoch,4);r2_group_put(b+15,id,8);d.address=v12::canonical(id);return d;
}
// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Actual shared host owner and rebind/drain, with synthetic controller APIs.
void startup_slow_case(const std::string& which){
 fake_now=100000000;v12::window_start=v12::G1Window::start(fake_now);
 v12::parent_selection.seen(501,false,-30,fake_now-v12::G1ParentSelection::StartupCollectUs);
 auto d=locator(501,-30);v12::discoveries.push(d);v12::active_poll(fake_now);
 assert(v12::peer.connecting&&v12::peer.identity==501);
 ble_gap_event e{};e.type=BLE_GAP_EVENT_CONNECT;v12::gap(&e,conn_arg);step(3);
 r2_join_record request{};assert(!r2_group_join_decode(&request,output.back().data(),R2_GROUP_JOIN_BYTES,&v12::provision.group));
 r2_join_record challenge{};challenge.kind=R2_JOIN_CHALLENGE;challenge.sender=501;challenge.receiver=v12::provision.identity;
 challenge.sender_boot=601;challenge.receiver_boot=v12::boot_id;challenge.client_nonce=request.client_nonce;challenge.server_nonce=99;
 challenge.sequence=1;challenge.created_us=fake_now+10000;challenge.echo_us=request.created_us;std::strcpy(challenge.name,"GM");inject(challenge);
 r2_join_record proof{};assert(!r2_group_join_decode(&proof,output.back().data(),R2_GROUP_JOIN_BYTES,&v12::provision.group));
 auto accept=challenge;accept.kind=R2_JOIN_ACCEPT;accept.sequence=2;accept.created_us+=10000;accept.echo_us=proof.created_us;
 accept.source_flags=1;accept.source_bound_us=40000;accept.root=501;accept.root_boot=601;
 accept.source_epoch=2;accept.publication=3;accept.utc_us=1700000000000000;accept.remaining_us=1042399;
 const auto sent=v12::peer.exchange.proof_at;
 fake_now=sent+(which=="startup-slow-expired"?250000:160761);
 if(which=="startup-slow-short")accept.remaining_us=201147;
 const auto received=fake_now;inject(accept,which=="startup-slow-mac");
 if(which!="startup-slow"){
  assert(!v12::anchor.source&&!v12::following(fake_now)&&!v12::corrected_clock.until());
  std::puts("PASS delayed startup still refuses expired/short-grant/unauthenticated admission");return;
 }
 assert(v12::anchor.source&&v12::anchor.root==501&&v12::anchor.boot==601);
 assert(v12::anchor.uncertainty==120767&&v12::anchor.at==received);
 assert(v12::anchor.until==received+1042399-201147&&v12::following(fake_now));
 assert(!v12::corrected_clock.accepted()&&!v12::corrected_clock.until()&&!v12::lock_protected(fake_now));
 assert(!v12::admission_policy.unusable&&!v12::fault);
 std::puts("PASS actual authenticated160ms startup JOIN binds coarse clock with full uncertainty/expiry and zero precision authority");
}
void startup_unusable_case(){
 fake_now=100000000;v12::window_start=v12::G1Window::start(fake_now);
 v12::parent_selection.seen(501,false,-30,fake_now-v12::G1ParentSelection::StartupCollectUs);
 auto d=locator(501,-30);v12::discoveries.push(d);v12::active_poll(fake_now);
 assert(v12::peer.connecting&&v12::peer.identity==501);
 ble_gap_event e{};e.type=BLE_GAP_EVENT_CONNECT;v12::gap(&e,conn_arg);step(3);
 r2_join_record request{};assert(!r2_group_join_decode(&request,output.back().data(),R2_GROUP_JOIN_BYTES,&v12::provision.group));
 r2_join_record challenge{};challenge.kind=R2_JOIN_CHALLENGE;challenge.sender=501;challenge.receiver=v12::provision.identity;
 challenge.sender_boot=601;challenge.receiver_boot=v12::boot_id;challenge.client_nonce=request.client_nonce;challenge.server_nonce=99;
 challenge.sequence=1;challenge.created_us=fake_now+10000;challenge.echo_us=request.created_us;std::strcpy(challenge.name,"NoTime");inject(challenge);
 r2_join_record proof{};assert(!r2_group_join_decode(&proof,output.back().data(),R2_GROUP_JOIN_BYTES,&v12::provision.group));
 auto accept=challenge;accept.kind=R2_JOIN_ACCEPT;accept.sequence=2;accept.created_us+=10000;accept.echo_us=proof.created_us;
 inject(accept);step(3);assert(!v12::anchor.source&&!v12::following(fake_now)&&v12::peer.handle==v12::None);
 assert(v12::admission_policy.no_source==1&&v12::cooled(501,fake_now));
 // Retain the ordinary failed-exchange backoff; only the spurious minute
 // reservation is removed. Both locators must be observed afresh afterward.
 fake_now+=500000;d=locator(501,-30);v12::discoveries.push(d);d=locator(777,-80);v12::discoveries.push(d);v12::active_poll(fake_now);
 assert(v12::peer.connecting&&v12::peer.identity==777&&connected==2&&!v12::following(fake_now));
 std::puts("PASS actual authenticated NO_SOURCE first JOIN leaves fresh alternate immediately selectable; no inherited clock or authority");
}
void explicit_rebind_admission_case(){
 fake_now=100000000;
 auto& policy=v12::admission_policy;
 policy.started(fake_now-10000000);policy.started(fake_now-1000000);policy.acquired();
 policy.failed(fake_now,0);
 const auto oldest=policy.starts[0],latest=policy.starts[1],backoff=policy.retry_at;
 assert(!policy.allowed(fake_now));
 assert(v12::r2_set_relay_only(true));
 assert(v12::parent_diagnostic.pending()&&policy.warm&&policy.retry_at==backoff);
 step();
 const auto first=v12::parent_diagnostic.completed_us;
 assert(!v12::fault&&v12::parent_diagnostic.state==3&&v12::exclude_direct_gm);
 assert(policy.allowed(first)&&policy.starts[0]==oldest&&policy.starts[1]==latest);
 assert(!v12::anchor.source&&!v12::rc_bound()&&!v12::following(first));

 assert(v12::r2_set_relay_only(false));step();
 assert(!v12::fault&&v12::parent_diagnostic.state==3&&!v12::exclude_direct_gm);
 assert(!policy.allowed(first+4999999)&&policy.allowed(first+5000000));
 assert(policy.starts[0]==oldest&&policy.starts[1]==latest);
 std::puts("PASS explicit upstream changes retire the old warm cooldown after drain and preserve bounded recovery");
}
void acquisition_case(const std::string& which){
 constexpr uint64_t start=100000000,T=v12::BleAcquisitionPolicy::StallUs;
 fake_now=start;
 auto nearby=[](){auto d=locator(501,-40);v12::observe_group(d);v12::locator_ids[0]=501;v12::locators[0]=d;};
 nearby();v12::ble_acquisition_poll(fake_now);assert(!v12::parent_diagnostic.pending());
 v12::parent_selection.seen(501,false,-40,fake_now);
 v12::parent_selection.failed(501,false,fake_now);
 v12::parent_diagnostic.target=501;v12::parent_diagnostic.relay=false;
 v12::admission_policy.starts[0]=123;v12::admission_policy.starts[1]=456;
 const auto starts=v12::admission_policy.starts[1];
 if(which=="ble-acquisition-pin"||which=="ble-acquisition-relay-only"){
  if(which=="ble-acquisition-pin")v12::parent_selection.target(777,false);
  else v12::exclude_direct_gm=true;
  fake_now=start+T;nearby();v12::ble_acquisition_poll(fake_now);
  assert(!v12::parent_diagnostic.pending()&&!v12::ble_acquisition_recovery.rebinds());return;
 }
 if(which=="ble-acquisition-progress"){
  for(unsigned i=0;i<1000;++i){fake_now+=62500;nearby();v12::Rc7PermissionInspect::physical_update(v12::corrected_clock);v12::ble_acquisition_poll(fake_now);}
  assert(!v12::ble_acquisition_recovery.rebinds()&&!v12::parent_diagnostic.pending());return;
 }
 fake_now=start+T-1;nearby();v12::ble_acquisition_poll(fake_now);assert(!v12::parent_diagnostic.pending());
 if(which=="ble-acquisition-off"){
  v12::r2_stop();fake_now=start+T;nearby();v12::ble_acquisition_poll(fake_now);
  assert(!v12::parent_diagnostic.pending()&&!v12::ble_acquisition_recovery.rebinds());return;
 }
 if(which=="ble-acquisition-fault"){
  v12::error(7,v12::R2Api::AdvData);fake_now=start+T;nearby();v12::ble_acquisition_poll(fake_now);
  assert(v12::fault&&!v12::parent_diagnostic.pending()&&!v12::ble_acquisition_recovery.rebinds());return;
 }
 if(which=="ble-acquisition-absence"){
  fake_now=start+T+v12::BleAcquisitionPolicy::PeerFreshUs;v12::ble_acquisition_poll(fake_now);
  assert(!v12::parent_diagnostic.pending()&&!v12::ble_acquisition_recovery.rebinds());return;
 }
 if(which=="ble-acquisition-busy"){
  v12::peer.connecting=true;fake_now=start+T;nearby();v12::ble_acquisition_poll(fake_now);
  assert(!v12::parent_diagnostic.pending());v12::peer.connecting=false;
 }
 if(which!="ble-acquisition-startup"){
  // An existing PA may still deliver packets while its clock map has stalled.
  v12::sync_identity=v12::joined_peer=501;v12::joined_boot=601;
  v12::sync_address=v12::sync_owner_address=v12::canonical(501);
  v12::synced=true;v12::sync_handle=9;
  if(which=="ble-acquisition-drain-failure")sync_terminate_error=BLE_HS_ETIMEOUT;
 }
 fake_now=start+T;nearby();v12::ble_acquisition_poll(fake_now);
 assert(v12::parent_diagnostic.pending()&&v12::ble_acquisition_recovery.rebinds()==1);
 const auto deadline=v12::parent_diagnostic.deadline_us;
 assert(deadline==fake_now+2000000&&!v12::r2_status().following);
 v12::r2_host_poll();pump_cleanup();v12::r2_host_poll();
 if(which=="ble-acquisition-drain-failure"){
  fake_now=deadline;v12::r2_host_poll();
  assert(v12::fault&&v12::parent_diagnostic.state!=3&&v12::parent_diagnostic.deadline_us==deadline);return;
 }
 assert(!v12::fault&&v12::parent_diagnostic.state==3&&v12::parent_diagnostic.completed_us<deadline);
 assert(v12::parent_diagnostic.target==501&&!v12::parent_diagnostic.relay);
 assert(!v12::synced&&v12::sync_handle==v12::None&&!v12::anchor.source&&!v12::corrected_clock.until());
 assert(!v12::parent_selection.history().entries(fake_now)&&v12::admission_policy.starts[1]==starts);
 assert(v12::r2_status().w12_ble_recoveries==1&&!v12::r2_status().following);
 // A new locator starts a new authenticated exchange, never an old map.
 fake_now+=50000;v12::parent_selection.seen(501,false,-40,fake_now-v12::G1ParentSelection::StartupCollectUs);
 auto d=locator(501,-40);v12::discoveries.push(d);v12::active_poll(fake_now);
 assert(v12::peer.connecting&&v12::peer.identity==501&&!v12::following(fake_now));
 std::puts("PASS actual BLE-only bounded rebind; old PA closed, history retired, pin/rate gates retained, fresh admission required");
}

void acquisition_pa_case(const std::string& which){
 constexpr uint64_t start=100000000;fake_now=start;
 v12::anchor={true,501,601,UINT64_C(1700000000000000)+fake_now,fake_now,fake_now+1500000,2,3,1000};
 v12::joined_peer=v12::sync_identity=501;v12::joined_boot=601;v12::member=true;
 v12::synced=true;v12::sync_handle=9;v12::sync_capture_epoch=9;
 for(unsigned i=0;i<=15;++i){
  fake_now=start+i*1000000;
  v12::Periodic row{};row.at=fake_now;row.identity=501;row.length=190;row.signal_epoch=which=="pa-old-capture"?8:9;
  r2_relay_packet p{};const uint64_t created=fake_now*1000;
  p.origin={0,1,v12::joined_boot,2,created,created+1500000000,1000000,INT64_C(1700000000000000000)};
  p.route={0,0,0,0,v12::joined_boot,3,8,9,3,UINT32_MAX};
  const uint64_t ids[4]={row.identity,0,0,0};uint8_t proof[32]{};
  assert(!r2_group_origin_sign3(proof,&p.origin,&v12::provision.group,ids));
  assert(!r2_group_relay_encode3(row.bytes,&p,proof,&v12::provision.group,ids));
  if(which=="pa-bad-mac")row.bytes[189]^=1;
  assert(v12::periodic.push(row));v12::periodic_poll(fake_now);v12::ble_acquisition_poll(fake_now);
 }
 assert(!v12::corrected_clock.accepted());
 if(which=="pa-authenticated")assert(v12::parent_diagnostic.pending()&&v12::ble_acquisition_recovery.rebinds()==1);
 else assert(!v12::parent_diagnostic.pending()&&!v12::ble_acquisition_recovery.rebinds());
 std::puts("PASS actual authenticated PA/no-physical-progress supervision; bad MAC and retired capture epochs never count as nearby parent");
}
void permission_gap_case(){
 fake_now=100000000;v12::window_start=v12::G1Window::start(fake_now);
 v12::anchor={true,501,601,UINT64_C(1700000000000000)+fake_now,fake_now,fake_now+1500000,2,3,1000};
 v12::joined_peer=v12::sync_identity=501;v12::joined_boot=601;v12::member=true;
 v12::parent_selection.bind(501,601,2,fake_now);v12::parent_selection.tick(fake_now,true,false);v12::parent_selection.delivered(3,10,fake_now);
 v12::sync_address=v12::canonical(501);v12::synced=true;v12::sync_handle=9;
 v12::Rc7PermissionInspect::seed(v12::corrected_clock,v12::anchor,fake_now);v12::Rc7PermissionInspect::allow_lock(v12::corrected_clock);
 v12::anchor.until=fake_now;v12::Rc7PermissionInspect::expire(v12::corrected_clock,fake_now);v12::parent_selection.delivered(3,11,fake_now);
 assert(!v12::following(fake_now)&&v12::selection_protected(fake_now));
 auto d=locator(777,-20);v12::discoveries.push(d);v12::active_poll(fake_now);
 assert(v12::joined_peer==501&&v12::synced&&v12::sync_handle==9&&!v12::peer.connecting);
    // Reproduce a late permission drought with continuing authenticated PA.
    // The1.5s coarse rebootstrap rule must not destroy that acquisition before
    // its independent15s physical-progress supervisor can recover it.
    const auto until=v12::anchor.until;v12::retry_at=UINT64_MAX;
    fake_now+=2000000;v12::parent_selection.delivered(3,12,fake_now);
    assert(v12::selection_protected(fake_now));v12::active_poll(fake_now);
    assert(v12::anchor.root==501&&v12::joined_peer==501&&v12::synced&&!v12::fault);
    assert(v12::anchor.until==until&&!v12::following(fake_now));
    // The scheduling reservation ends at the physical-stall bound. It
    // supplies no inherited UTC, renewed grant or infinite incumbent hold.
    fake_now=until+15000000;v12::parent_selection.delivered(3,13,fake_now);
    assert(!v12::following(fake_now)&&!v12::selection_protected(fake_now));
    v12::active_poll(fake_now);assert(!v12::anchor.source&&!v12::joined_peer);
    puts("PASS permission drought withdraws output immediately, retains fresh authenticated direct acquisition until bounded15s stall, then retires it");
}
void sync_loss_race_case(const std::string& which){
 fake_now=100000000;
 v12::sync_capture_epoch=7;v12::sync_handle=9;v12::synced=true;
 v12::sync_identity=777;
 const auto callback=reinterpret_cast<void*>(uintptr_t(v12::sync_capture_epoch));
 ble_gap_event lost{};lost.type=BLE_GAP_EVENT_PERIODIC_SYNC_LOST;
 lost.periodic_sync_lost.sync_handle=9;
 sync_terminate_error=BLE_HS_HCI_ERR(0x0c);
 v12::cancel_sync(fake_now);const auto deadline=v12::sync_drain_until;
 pump_cleanup();
 assert(!v12::fault&&v12::synced&&v12::sync_terminating&&v12::sync_handle==9);
 assert(v12::sync_drain_until==deadline&&!v12::periodic_rx::armed);
 // A delayed report or stale LOST cannot supply time or retire the owner.
 const auto reports=v12::pa_reports;
 ble_gap_event report{};report.type=BLE_GAP_EVENT_PERIODIC_REPORT;
 report.periodic_report.sync_handle=9;
 v12::gap(&report,callback);
 v12::gap(&lost,reinterpret_cast<void*>(uintptr_t(6)));
 assert(v12::pa_reports==reports&&v12::synced&&v12::sync_terminating);
 if(which=="sync-loss-missing"){
  fake_now=deadline;v12::active_poll(fake_now);
  assert(v12::fault&&v12::synced&&v12::sync_drain_until==deadline);
  assert(v12::first_error_api==v12::R2Api::SyncTerminate&&v12::first_fault_site==5);
 }else if(which=="sync-loss-late"){
  fake_now=deadline;v12::gap(&lost,callback);
  assert(v12::fault&&!v12::synced&&v12::sync_handle==v12::None&&v12::sync_drain_until==deadline);
  assert(v12::first_error_api==v12::R2Api::SyncTerminate&&v12::first_fault_site==5);
 }else{
  fake_now=deadline-1;v12::gap(&lost,callback);v12::active_poll(fake_now);
  assert(!v12::fault&&!v12::synced&&v12::sync_handle==v12::None&&v12::scan);
 }
}
void cold_relay_setup_case(){
 const uint64_t start=fake_now,relay=777;
 v12::parent_selection.target(relay,true);
 v12::connect(locator(relay,-40),relay,fake_now,true);
 const auto deadline=v12::peer.attempt_until;
 assert(v12::peer.connecting&&!v12::peer.warm_renewal&&deadline==start+v12::Rc7Client::ColdConnectUs);
 fake_now=deadline-250000;
 ble_gap_event event{};event.type=BLE_GAP_EVENT_CONNECT;event.connect.conn_handle=25;
 v12::gap(&event,conn_arg);
 assert(!v12::peer.dead&&v12::peer.exchange.until==fake_now+v12::Rc7Client::ExchangeUs);
 rc7_control cap{};cap.type=RC7_CAPABILITY;cap.sender=relay;cap.sender_boot=55;cap.next_challenge=99;
 v12::Incoming row{};row.incarnation=v12::peer.incarnation;row.length=RC_DYNAMIC_CONTROL_BYTES;
 fake_now=deadline+100000;row.at=fake_now;v12::peer.stage=2;
 assert(!rc7_control_encode(row.bytes,&cap,&v12::provision.group)&&v12::incoming.push(row));
 v12::receive_join(fake_now);
 assert(v12::peer.stage==5&&v12::rc_client.request.target==relay);
 v12::peer.stage=6;assert(v12::incoming.push(row));
 v12::receive_join(fake_now);
 assert(!v12::peer.dead&&v12::peer.read_at==fake_now+50000);
 ++cap.next_challenge;
 assert(!rc7_control_encode(row.bytes,&cap,&v12::provision.group)&&v12::incoming.push(row));
 v12::receive_join(fake_now);
 assert(v12::peer.dead&&!v12::rc_client.receiver.clock.bound);
}
void warm_relay_timing_case(const std::string& which){
 const uint64_t start=fake_now,relay=777;
 const uint64_t lease=start+(which=="warm-relay-lease-limit"?4500000:20000000);
 v12::parent_selection.target(relay,true);
 v12::joined_peer=v12::sync_identity=relay;
 v12::synced=true;
 v12::rc_client.receiver.clock.bound=true;
 v12::rc_client.lease_until=lease;
 auto discovery=locator(relay,-40);
 v12::connect(discovery,relay,fake_now,true);
 const auto until=std::min(lease,start+v12::Rc7Client::RenewConnectUs);
 assert(v12::peer.connecting&&v12::peer.warm_renewal&&v12::peer.attempt_until==until);

 fake_now=which=="warm-relay-connect-expired"?until:
   start+(which=="warm-relay-lease-limit"?4000000:8500000);
 ble_gap_event event{};event.type=BLE_GAP_EVENT_CONNECT;event.connect.conn_handle=25;
 v12::gap(&event,conn_arg);
 assert(v12::synced&&v12::rc_client.lease_until==lease);
 if(which=="warm-relay-connect-expired"){
   assert(v12::peer.dead);return;
 }
 assert(!v12::peer.dead&&v12::peer.gatt_until==std::min(lease,fake_now+v12::Rc7Client::ExchangeUs));

 rc7_control cap{};cap.type=RC7_CAPABILITY;cap.sender=relay;cap.sender_boot=55;cap.next_challenge=99;
 cap.path.source_epoch=1;cap.path.depth=1;
 cap.path.node[0]={501,601,1,1,0,0};cap.path.node[1]={relay,55,1,1,1,1};
 v12::rc_client.receiver.path=cap.path;
 v12::Incoming row{};row.at=fake_now;row.incarnation=v12::peer.incarnation;row.length=RC_DYNAMIC_CONTROL_BYTES;
 assert(!rc7_control_encode(row.bytes,&cap,&v12::provision.group));
 v12::peer.stage=2;
 assert(v12::incoming.push(row));
 fake_now=which=="warm-relay-lease-limit"?lease:fake_now+300000;
 v12::receive_join(fake_now);
 assert(v12::rc_client.lease_until==lease&&v12::synced);
 if(which=="warm-relay-lease-limit"){
   assert(v12::peer.stage==2);return;
 }
 assert(v12::peer.stage==5&&v12::rc_client.request.target==relay);

 const auto request=v12::rc_client.request;
 v12::peer.stage=6; // The controller completed the request write.
 rc7_control response{};response.type=RC7_RESPONSE;response.ready=true;
 response.sender=relay;response.sender_boot=cap.sender_boot;
 response.target=request.sender;response.target_boot=request.sender_boot;
 response.challenge=request.challenge;response.nonce=request.nonce;response.sequence=request.sequence;
 response.lease_us=request.lease_us;response.next_challenge=100;response.path=cap.path;
 response.publication_floor=3;response.root_lo_ns=1000000000;
 response.root_hi_ns=1000100000;response.source_expires_ns=2500000000;
 row.at=fake_now+1000;
 assert(!rc7_control_encode(row.bytes,&response,&v12::provision.group)&&v12::incoming.push(row));
 fake_now+=300000;
 const auto epoch=v12::sync_capture_epoch;
 v12::receive_join(fake_now);
 assert(v12::peer.selection_accepted&&v12::rc_client.lease_until==fake_now+response.lease_us);
 assert(v12::synced&&v12::sync_capture_epoch==epoch&&!v12::corrected_clock.accepted());
}

void cold_relay_timing_case(const std::string& which){
 const uint64_t start=fake_now,relay=777;
 v12::parent_selection.target(relay,true);
 auto discovery=locator(relay,-40);
 v12::connect(discovery,relay,start,true);
 const auto until=start+v12::Rc7Client::ColdConnectUs;
 assert(v12::peer.connecting&&!v12::peer.warm_renewal&&v12::peer.attempt_until==until);

 fake_now=which=="cold-relay-connect-expired"?until:until-1000;
 ble_gap_event event{};event.type=BLE_GAP_EVENT_CONNECT;event.connect.conn_handle=25;
 v12::gap(&event,conn_arg);
 if(which=="cold-relay-connect-expired"){
   assert(v12::peer.dead&&!v12::rc_client.lease_until);return;
 }
 const auto att_until=fake_now+v12::Rc7Client::ExchangeUs;
 assert(!v12::peer.dead&&v12::peer.gatt_until==att_until&&v12::peer.exchange.until==att_until);

 rc7_control cap{};cap.type=RC7_CAPABILITY;cap.sender=relay;cap.sender_boot=55;cap.next_challenge=99;
 cap.path.source_epoch=1;cap.path.depth=1;
 cap.path.node[0]={501,601,1,1,0,0};cap.path.node[1]={relay,55,1,1,1,1};
 v12::Incoming row{};row.incarnation=v12::peer.incarnation;row.length=RC_DYNAMIC_CONTROL_BYTES;
 assert(!rc7_control_encode(row.bytes,&cap,&v12::provision.group));
 fake_now=which=="cold-relay-att-expired"?att_until:fake_now+v12::Rc7Client::ColdCallbackUs-1;
 row.at=fake_now-v12::Rc7Client::ColdCallbackUs+(which!="cold-relay-queue-expired");
 v12::peer.stage=2;
 assert(v12::incoming.push(row));
 v12::receive_join(fake_now);
 assert(!v12::rc_client.lease_until&&!v12::corrected_clock.accepted());
 if(which=="cold-relay-delayed")assert(v12::peer.stage==5&&v12::rc_client.request.target==relay);
 else assert(v12::peer.stage==2);
}

int main(int argc,char** argv){
 assert(argc==2);const std::string which=argv[1];const uint8_t mac[]={2,3,4,5,6,7};
 assert(v12::r2_init(44,mac)&&v12::r2_host_init()&&v12::r2_host_sync());step(8);v12::stop_scan();
 if(which=="warm-relay-control"){
  v12::joined_peer=v12::sync_identity=777;v12::synced=true;
  v12::rc_client.receiver.clock.bound=true;v12::rc_client.lease_until=fake_now+1000000;
  ble_gap_conn_params p{};p.itvl_min=p.itvl_max=6;p.supervision_timeout=10;p.scan_itvl=32;p.scan_window=8;
  v12::warm_relay_parameters(p,778,fake_now);assert(p.itvl_min==6&&p.scan_itvl==32);
  v12::warm_relay_parameters(p,777,v12::rc_client.lease_until);assert(p.itvl_min==6&&p.scan_itvl==32);
  v12::warm_relay_parameters(p,777,fake_now);
  assert(p.itvl_min==20&&p.itvl_max==20&&p.scan_itvl==67&&p.scan_window==8);
  assert(v12::connect_parameter_refusal(BLE_HS_HCI_ERR(0x3b),p));
  ++p.scan_window;assert(!v12::connect_parameter_refusal(BLE_HS_HCI_ERR(0x3b),p));
 }else if(which=="cold-relay-setup")cold_relay_setup_case();
 else if(which.starts_with("cold-relay-"))cold_relay_timing_case(which);
 else if(which.starts_with("warm-relay-"))warm_relay_timing_case(which);
 else if(which=="permission-gap-parent")permission_gap_case();
 else if(which=="explicit-rebind-admission")explicit_rebind_admission_case();
 else if(which.starts_with("sync-loss-"))sync_loss_race_case(which);
 else if(which=="startup-unusable")startup_unusable_case();
 else if(which.starts_with("startup-slow"))startup_slow_case(which);
 else if(which.starts_with("pa-"))acquisition_pa_case(which);
 else if(which.starts_with("relay-")){
  fake_now=100000000;v12::window_start=v12::G1Window::start(fake_now);
  v12::anchor={true,501,601,UINT64_C(1700000000000000)+fake_now,fake_now,fake_now+1500000,2,3,160000};
  v12::Rc7PermissionInspect::seed(v12::corrected_clock,v12::anchor,fake_now);
  relay_permission_gap_case(which,v12::anchor.until);
 }
 else acquisition_case(which);
}
