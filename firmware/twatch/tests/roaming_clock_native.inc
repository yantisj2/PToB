// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Actual receiver owner and publication selection with a synthetic counter.
void watch_relay_case(const std::string& which){
 constexpr uint64_t Parent=777,Other=888;
 auto& client=v12::rc_client;
 client.receiver.path.source_epoch=2;
 client.receiver.path.depth=2;
 client.receiver.path.node[0]={501,601,3,2,0,0};
 client.receiver.path.node[1]={700,800,4,4,1,1};
 client.receiver.path.node[2]={Parent,877,5,5,2,1};
 assert(rc7_path_valid(&client.receiver.path));
 client.receiver.clock.bound=client.utc_known=true;
 v12::joined_peer=v12::sync_identity=Parent;v12::joined_boot=877;
 v12::member=v12::synced=true;v12::sync_handle=9;v12::sync_capture_epoch=9;
 v12::sync_address=v12::sync_owner_address=v12::canonical(Parent);
 v12::parent_selection.bind(Parent,877,5,fake_now,true);
 for(unsigned i=0;i<=R2_LINK_BAD_SAMPLES*4;++i)
  v12::parent_selection.tick(fake_now+i*250000,true,false);
 fake_now+=R2_LINK_BAD_SAMPLES*1000000;
 assert(v12::parent_selection.quality().poor);
 const auto permission=fake_now-(which=="watch-relay-sticky"?200000:v12::G1Anchor::RebootstrapGapUs);
 const auto lease=fake_now+60000000;
 v12::anchor={true,501,601,UINT64_C(1700000000000000)+fake_now,fake_now-2000000,permission,2,3,160000};
 client.lease_until=v12::anchor.context_until=lease;client.renew_at=lease-1000000;
 client.progress_at=fake_now-2100000;
 v12::Rc7PermissionInspect::seed(v12::corrected_clock,v12::anchor,fake_now-2000000);
 const auto other_seen=[&](uint64_t at){
  v12::parent_selection.seen(Other,true,-92,at,true);
  v12::locator_ids[0]=Other;v12::locators[0].address=v12::canonical(Other);
  v12::locators[0].sid=13;v12::locators[0].at=at;
 };
 other_seen(fake_now-50000);
 assert(v12::parent_selection.choose(fake_now)==Other);
 assert(!v12::following(fake_now)&&v12::watch_relay_reserved(fake_now));
 if(which=="watch-relay-sticky"){
  // A packet arriving with no physical timestamp still proves this train is
  // present. The old delivery/RMS loss must not let the weaker locator win.
  client.progress_at=fake_now-4000000;
  client.report.observe(fake_now-30000,v12::sync_capture_epoch,12);
  assert(v12::relay_acquisition_reserved(fake_now));
 }
 if(which=="watch-relay-renew"){
  client.renew_at=fake_now;
  v12::parent_selection.delivered(5,12,fake_now-1);
  v12::active_poll(fake_now);
  assert(connected==1&&v12::peer.identity==Parent&&v12::peer.relay);
 }else if(which=="watch-relay-resync"){
  ble_gap_event lost{};lost.type=BLE_GAP_EVENT_PERIODIC_SYNC_LOST;lost.periodic_sync_lost.sync_handle=9;
  v12::gap(&lost,reinterpret_cast<void*>(uintptr_t(9)));
  assert(!v12::synced&&!v12::sync_identity);
  client.renew_at=fake_now;
  v12::active_poll(fake_now);
  assert(!connected&&v12::sync_pending&&v12::sync_identity==Parent);
  assert(v12::same_address(v12::sync_owner_address,v12::canonical(Parent)));
 }else{
  v12::active_poll(fake_now);
  assert(!connected&&v12::synced&&v12::sync_handle==9);
 }
 assert(v12::rc_bound()&&v12::joined_peer==Parent&&client.lease_until==lease);
 assert(v12::anchor.until==permission&&!v12::following(fake_now)&&!v12::corrected_clock.covers(fake_now,fake_now));
 if(which=="watch-relay-failover"){
  fake_now=client.progress_at+v12::Rc7Client::PeriodicSilenceUs;
  v12::active_poll(fake_now);pump_cleanup();
  assert(!v12::watch_relay_reserved(fake_now)&&!v12::rc_bound()&&!v12::synced);
  other_seen(fake_now);
  fake_now+=50000;
  v12::active_poll(fake_now);
  assert(connected==1&&v12::peer.identity==Other&&v12::peer.relay&&!v12::following(fake_now));
 }
 if(which=="watch-relay-sticky"){
  const auto rejected=v12::rejected;
  for(bool rc9:{false,true}){
   v12::peer={};v12::peer.identity=rc9?Parent:Other;v12::peer.rc9=rc9;v12::peer.pending=true;
   v12::receive_rc_control({},fake_now);
   assert(v12::peer.dead&&v12::peer.selection_reported&&!v12::peer.pending&&v12::rejected==rejected);
   assert(v12::joined_peer==Parent&&v12::rc_bound());
  }
 }
 std::puts("PASS watch keeps the usable RC2 parent through bounded loss, with independent admission and timing");
}
#include "standby_native.inc"
void watch_pending_case(){
 using namespace v12;
 constexpr uint64_t Root=501,Parent=777,Other=888;
 auto& client=rc_client;
 client.receiver.path.source_epoch=2;client.receiver.path.depth=1;
 client.receiver.path.node[0]={Root,601,3,2,0,0};
 client.receiver.path.node[1]={Parent,877,5,5,1,1};
 client.receiver.clock.bound=client.utc_known=true;
 const auto lease=fake_now+60000000,original_until=fake_now+1500000;
 anchor={true,Root,601,1700000000000000ULL+fake_now,fake_now,original_until,2,3,160000,lease};
 client.lease_until=lease;client.renew_at=fake_now;
 joined_peer=Parent;joined_boot=877;member=true;
 const auto respond=[&](uint64_t sender,uint64_t boot,uint64_t challenge){
  rc7_control cap{};cap.type=RC7_CAPABILITY;cap.sender=sender;cap.sender_boot=boot;cap.next_challenge=challenge;
  assert(client.make_request(cap,provision.identity,boot_id,100+challenge,fake_now,false));
  const auto& request=client.request;
  rc7_control response{};response.type=RC7_RESPONSE;response.sender=sender;response.sender_boot=boot;
  response.target=request.sender;response.target_boot=request.sender_boot;response.challenge=challenge;
  response.nonce=request.nonce;response.sequence=request.sequence;response.lease_us=request.lease_us;
  response.next_challenge=challenge+1;
  Incoming row{};row.length=RC_DYNAMIC_CONTROL_BYTES;
  assert(!rc7_control_encode(row.bytes,&response,&provision.group));
  peer={};peer.identity=sender;peer.relay=true;peer.stage=6;
  receive_rc_control(row,fake_now);
  assert(peer.selection_reported&&client.lease_until==lease&&anchor.until==original_until);
 };
 respond(Other,988,10);
 assert(client.renew_at==fake_now&&!watch_rc7_retry.allowed(Other,fake_now+999999));
 assert(watch_rc7_retry.allowed(Parent,fake_now));
 respond(Parent,877,11);
 assert(client.renew_at==fake_now+5000000);
 Discovery d{};d.address=canonical(Parent);d.sid=13;
 connect(d,Parent,fake_now+3000000,true);
 assert(!connected&&!peer.connecting);
 fake_now=client.renew_at;
 respond(Parent,877,12);
 assert(client.renew_at==fake_now+10000000&&!watch_rc7_retry.allowed(Parent,fake_now+9999999));
 fake_now=client.renew_at;
 respond(Parent,877,13);
 assert(client.renew_at==fake_now+16000000);
 watch_rc7_retry.accepted(Parent);
 assert(watch_rc7_retry.allowed(Parent,fake_now));
 std::puts("PASS authentic PENDING backs off per relay without moving another lease");
}

int main(int argc,char** argv){
 assert(argc==2);const std::string which=argv[1];const uint8_t mac[]={2,3,4,5,6,7};
 assert(v12::r2_init(44,mac)&&v12::r2_host_init()&&v12::r2_host_sync());step(8);v12::stop_scan();
 fake_now=100000000;constexpr int64_t Utc=INT64_C(1700000000000000000);
 if(which=="watch-rc7-pending"){watch_pending_case();return 0;}
 if(which.starts_with("watch-standby-")){watch_standby_case(which);return 0;}
 if(which.starts_with("watch-relay-")){watch_relay_case(which);return 0;}
 if(which.starts_with("relay-")){
  v12::anchor={true,501,601,UINT64_C(1700000000000000)+fake_now,fake_now,fake_now+1500000,2,3,160000};
  v12::Rc7PermissionInspect::seed(v12::corrected_clock,v12::anchor,fake_now);
  relay_permission_gap_case(which,v12::anchor.until);
  return 0;
 }
 const v12::G1ClockPrediction trained{fake_now*20,int64_t(fake_now*1000),0,4321,Utc};
 assert(v12::retained_estimate.retain(trained,111,55,2,trained.tick,fake_now,true));
 if(which=="off"){
  v12::r2_stop();step(6);assert(v12::client.off()&&v12::mode==v12::R2Mode::Off);
  assert(v12::retained_estimate.trained&&v12::retained_estimate.clock.rate==4321);
  assert(v12::r2_client_start(999));step(4);
  assert(v12::client.running&&!v12::fault&&!v12::following(fake_now));
 }
 else if(which=="rebind"){
  v12::synced=true;v12::sync_handle=9;v12::sync_identity=v12::joined_peer=501;v12::joined_boot=601;
  v12::sync_address=v12::sync_owner_address=v12::canonical(501);
  assert(v12::r2_rc_parent(777));v12::parent_diagnostic_poll(fake_now);pump_cleanup();v12::parent_diagnostic_poll(fake_now);
  assert(v12::parent_diagnostic.state==3&&!v12::fault&&!v12::following(fake_now));
  assert(v12::retained_estimate.trained&&v12::retained_estimate.clock.rate==4321);
 }
 fake_now+=61000000;
 // Fresh admission alone must leave the trained oscillator in explicit HOLD,
 // rather than displaying a new coarse anchor with its unrelated phase.
 v12::anchor={true,222,66,UINT64_C(1700000000000000)+fake_now+2000000,fake_now,fake_now+1500000,3,4,1000};
 v12::publish(fake_now);auto status=v12::r2_status();
 assert(status.clock_valid&&status.g1_retained_estimate&&!status.following&&!status.root_identity&&!status.service_until_us);
 assert(status.g1_clock_model.rate==4321&&status.follower_utc_us==uint64_t(trained.at(fake_now*20))/1000);
 if(which=="chain"){
  for(unsigned incarnation=0;incarnation<5;++incarnation){
   const auto old=v12::retained_estimate;v12::corrected_clock.clear();
   ++v12::anchor.boot;++v12::anchor.publication;v12::anchor.at=fake_now;v12::anchor.until=fake_now+1500000;
   uint64_t remote=0;uint16_t prior_event=0;uint8_t prior_channel=0;
   for(unsigned i=0;i<2;++i){
    r2_relay_packet packet{};const auto raw=fake_now*1000+9000000000;
    packet.origin={0,1,v12::anchor.boot,3,raw-1000000000,raw+650000000,0,Utc-9000000000,0,0};
    packet.route={0,0,0,0,v12::anchor.boot,v12::anchor.publication,i+1,10,v12::anchor.publication,UINT32_MAX};
    if(i){packet.count=1;packet.correction[0]={i,prior_event,prior_channel,remote*2/125,v12::anchor.publication};}
    v12::periodic_rx::Stamp stamp{};stamp.actual=stamp.association_observed=true;stamp.tick20=fake_now*20;stamp.available20=stamp.tick20+200;
    stamp.epoch=incarnation+1;stamp.sequence=i+1;stamp.event=uint16_t(i+1);stamp.channel=4;stamp.map_enclosure_ns=1000;
    assert(v12::corrected_clock.receive(packet,stamp,stamp.available20,fake_now,v12::anchor,nullptr,&v12::retained_estimate)==bool(i));
    remote=raw;prior_event=stamp.event;prior_channel=stamp.channel;fake_now+=62500;
   }
   assert(!v12::corrected_clock.frequency_trained()&&v12::corrected_clock.prediction().rate==4321);
   assert(v12::corrected_clock.finalize(fake_now*20));v12::publish(fake_now);
   assert(v12::retained_estimate.trained&&v12::retained_estimate.original20==old.original20&&v12::retained_estimate.clock.rate==4321);
   assert(v12::retained_estimate.clock.tick==old.clock.tick&&v12::retained_estimate.observed_us==old.observed_us);
   v12::changed_scope(fake_now,v12::G1Reason::PeriodicScope,false,v12::G1ParentReason::Manual);
   assert(!v12::corrected_clock.prediction().tick&&!v12::corrected_clock.frequency_trained());
   assert(v12::retained_estimate.trained&&v12::retained_estimate.clock.rate==4321);
   v12::anchor={true,222,66,UINT64_C(1700000000000000)+fake_now,fake_now,fake_now+1500000,3,4,1000};
  }
 }
 v12::changed_scope(fake_now,v12::G1Reason::PeriodicScope,false,v12::G1ParentReason::Manual);
 fixture_clock_fail=fixture_clock_reads+1;v12::publish(fake_now);assert(!v12::snap.clock_valid); // Counter failure cannot deliver a retained model.
 std::puts("PASS actual watch owner: retained rate/clock through61s admission, BLE stop/rearm or parent rebind, untrained successor chains and unavailable counter; no inherited authority");
}
