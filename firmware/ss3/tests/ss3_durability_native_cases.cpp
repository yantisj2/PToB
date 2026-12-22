// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include <cstdlib>
int main(int argc,char** argv){
 assert(argc==2);const std::string which=argv[1];
 if(which=="local-mesh"||which=="local-mesh-relay")v12::provision.group.id=0;
 const auto device=v12::native_device_binding();assert(v12::r2_init(44,device->factory));
 assert(v12::r2_host_init()&&v12::r2_host_sync());step(2);
 assert(v12::client.running&&v12::td_storage&&v12::td_enabled);
  if(which=="local-mesh"||which=="local-mesh-relay"){
    assert(!v12::provision.group.id);
    v12::Periodic old{};old.length=158;old.at=fake_now;
    assert(v12::periodic.push(old));v12::periodic_poll(fake_now);
    assert(v12::p1_bad&&!v12::p1_ok&&!v12::relay_ok&&!v12::member);
    v12::Discovery relay{};relay.sid=13;relay.props=1;relay.length=185;
    relay.bytes[0]=2;relay.bytes[1]=1;relay.bytes[2]=6;relay.bytes[3]=17;relay.bytes[4]=7;
    std::memcpy(relay.bytes+5,v12::rc_service.value,16);
    relay.bytes[21]=149;relay.bytes[22]=255;
    const uint8_t m1[]={13,255,255,255,'M','1'};std::memcpy(relay.bytes+171,m1,sizeof m1);
    auto scope=v12::provision.group;scope.id=83;r2_group_put(relay.bytes+177,scope.id,8);
    rc7_control cap{};cap.type=RC7_CAPABILITY;cap.sender=21;cap.sender_boot=31;cap.next_challenge=43;
    cap.path.source_epoch=7;cap.path.depth=1;
    cap.path.node[0]={10,30,1,101,0,0};cap.path.node[1]={21,31,2,102,1,1};
    assert(!rc7_capability_encode(relay.bytes+23,&cap,&scope));
    assert(v12::local_mesh(relay)==83);
    relay.bytes[177]^=1;assert(!v12::local_mesh(relay));relay.bytes[177]^=1;
    relay.length=171;assert(!v12::local_mesh(relay));
    if(which=="local-mesh-relay"){
      relay.length=185;relay.at=fake_now;
      assert(v12::select_local_mesh(relay,fake_now)&&v12::provision.group.id==83);
      assert(!v12::member&&!v12::rc_bound()&&!v12::following(fake_now));
      const auto start=fake_now;
      v12::td_discovery(relay);
      relay.at=fake_now=start+80000000;v12::td_discovery(relay);
      assert(v12::mesh_progress_us==start); // A replay cannot extend the survey.
      ++cap.next_challenge;assert(!rc7_capability_encode(relay.bytes+23,&cap,&scope));
      relay.bytes[170]^=1;v12::td_discovery(relay);relay.bytes[170]^=1;
      assert(v12::mesh_progress_us==start);
      v12::td_discovery(relay);assert(v12::mesh_progress_us==fake_now);
      auto other=scope;other.id=84;r2_group_put(relay.bytes+177,other.id,8);
      assert(!rc7_capability_encode(relay.bytes+23,&cap,&other));
      relay.at=fake_now=start+91000000;assert(v12::select_local_mesh(relay,fake_now));
      assert(v12::provision.group.id==83);
      relay.at=fake_now=start+170000000;assert(v12::select_local_mesh(relay,fake_now));
      assert(v12::provision.group.id==84&&!v12::member&&!v12::following(fake_now));
      return 0;
    }
    v12::Discovery d{};d.props=1;d.length=25;d.sid=12;
    d.bytes[0]=24;d.bytes[1]=255;auto* p=d.bytes+2;p[0]='G';p[1]='1';p[2]=1;
    auto trial=v12::provision.group;trial.id=81;
    r2_group_put(p+3,trial.id,8);r2_group_put(p+11,trial.epoch+1,4);r2_group_put(p+15,501,8);
    d.address=v12::canonical(501,trial);
    assert(!v12::select_local_mesh(d,fake_now)&&!v12::provision.group.id);
    r2_group_put(p+11,trial.epoch,4);d.address.val[0]^=1;
    assert(!v12::select_local_mesh(d,fake_now)&&!v12::provision.group.id);
    d.address.val[0]^=1;assert(v12::select_local_mesh(d,fake_now));
    assert(v12::provision.group.id==81&&!v12::member&&!v12::following(fake_now));
    v12::joined_peer=501;v12::member=true;
    trial.id=82;r2_group_put(p+3,trial.id,8);d.address=v12::canonical(501,trial);
    assert(v12::select_local_mesh(d,fake_now)&&v12::provision.group.id==81);
    fake_now+=90000000;assert(v12::select_local_mesh(d,fake_now));
    assert(v12::provision.group.id==82&&!v12::member&&!v12::joined_peer&&!v12::following(fake_now));
    assert(v12::same_address(v12::own_address,v12::canonical(v12::provision.identity)));
    // A cached locator cannot initiate an old exchange while the relay drains.
    v12::mesh_draining=true;v12::locator_ids[0]=501;v12::locators[0]=d;
    v12::connect(d,501,fake_now);
    assert(!v12::peer.connecting&&!connected&&v12::mesh_draining);
    v12::sync_cleanup_queued=true;v12::active_poll(fake_now);
    assert(v12::mesh_draining&&v12::provision.group.id==82&&!connected);
    v12::sync_cleanup_queued=false;v12::active_poll(fake_now);
    assert(!v12::mesh_draining&&!v12::provision.group.id&&!v12::locator_ids[0]&&!connected);
    assert(v12::select_local_mesh(d,fake_now)&&!v12::member&&!v12::following(fake_now));
    v12::td_storage->model.begin(501);
    const uint64_t ids[4]={501,0,0,0};
    r2_relay_packet packet{};
    packet.origin={0,1,55,2,1000000,1001000000,1000000,INT64_C(1699999999999000000)};
    packet.route={0,0,0,0,55,3,8,9,3,UINT32_MAX};
    uint8_t proof[32]{};assert(!r2_group_origin_sign3(proof,&packet.origin,&trial,ids));
    auto report=[&](uint32_t train,uint32_t publication,bool corrupt=false){
      v12::Periodic row{};row.identity=501;row.length=190;row.at=++fake_now;
      packet.route.train=packet.route.map_generation=train;packet.route.publication=publication;
      assert(!r2_group_relay_encode3(row.bytes,&packet,proof,&trial,ids));
      if(corrupt)row.bytes[189]^=1;
      v12::td_packet(row,fake_now);
    };
    const auto initial=v12::mesh_progress_us;
    report(3,8);report(3,9,true);report(3,8);
    assert(v12::mesh_progress_us==initial);
    report(3,9);const auto progress=fake_now;
    report(4,1);report(3,8);report(3,9);
    assert(v12::mesh_progress_us==progress&&!v12::member&&!v12::following(fake_now));
    return 0;
  }
 if(which=="cleanup-create-failure"){
  fake_now=1000000;v12::scan=false;scan_active=false;v12::synced=false;v12::sync_pending=true;
  v12::sync_cancelled=false;v12::sync_terminating=false;v12::sync_handle=v12::None;
  v12::sync_capture_epoch=v12::periodic_rx::scope(v12::None,true);
  fixture_sync_arg=reinterpret_cast<void*>(uintptr_t(v12::sync_capture_epoch));
  v12::td_phase=3;v12::td_until=fake_now;v12::td_storage->model.begin(111);
  v12::cancel_sync(fake_now);assert(cleanup_scheduled&&v12::sync_cleanup_requested);
  fake_now+=1000;pump_cleanup();assert(v12::sync_cleanup_requested&&!v12::sync_cleanup_queued&&!v12::sync_cancelled);
  // A real asynchronous create failure arrives inside the original8ms grace.
  ble_gap_event event{};event.type=BLE_GAP_EVENT_PERIODIC_SYNC;event.periodic_sync.status=1;
  v12::gap(&event,fixture_sync_arg);assert(!v12::sync_pending&&!v12::synced);
  for(unsigned i=0;i<10;++i){fake_now+=2000;v12::td_poll(fake_now);pump_cleanup();}
  assert(!v12::sync_cleanup_requested&&!v12::sync_cleanup_queued&&!v12::fault);
  assert(v12::td_phase==0&&scan_active); // Previously stuck phase3,target0 forever.
  assert(!sync_cancel_calls); // No cancel against an already completed owner.
 }else if(which=="cleanup-worker-missing"){
  fake_now=1000000;v12::scan=false;scan_active=false;v12::synced=false;v12::sync_pending=true;
  v12::sync_cancelled=false;v12::sync_terminating=false;v12::sync_handle=v12::None;
  v12::td_phase=3;v12::td_until=fake_now;v12::td_poll(fake_now);
  const auto deadline=v12::sync_drain_until,closed=v12::td_storage->survey.closing_us;
  const auto switches=v12::td_storage->model.view.switches;
  for(unsigned i=0;i<10;++i){fake_now+=100000;v12::td_poll(fake_now);}
  assert(!v12::fault&&v12::sync_drain_until==deadline&&v12::td_storage->survey.closing_us==closed);
  assert(v12::td_storage->model.view.switches==switches); // Finish once, no spin/restart storm.
  fake_now=deadline;v12::td_poll(fake_now);assert(v12::fault&&v12::first_error_api==v12::R2Api::SyncCancel);
 }else if(which=="long-empty-surveys"){
  // No nearby GM is ordinary operation. Advance through14days of phase edges,
  // then beyond the32-bit millisecond boundary without resetting the service.
  for(uint64_t now=1000000;now<UINT64_C(14)*86400000000;now+=1000000){
   fake_now=now;v12::td_poll(fake_now);pump_cleanup();assert(!v12::fault);
  }
  for(uint64_t now=UINT64_C(60)*86400000000;now<UINT64_C(60)*86400000000+60000000;now+=1000000){
   fake_now=now;v12::td_poll(fake_now);pump_cleanup();assert(!v12::fault);
  }
  assert(scan_active&&v12::td_storage->model.view.switches>100000);
 }else if(which=="diagnostics-wire"){
  auto& store=*v12::td_storage;auto& model=store.model;
  auto& mesh=model.view.mesh;const auto& group=v12::provision.group;
  r2_role_record r{};r.sender=r.root=111;r.sender_boot=r.root_boot=55;r.hot=r.coordinator=222;r.hot_boot=66;
  r.source_epoch=3;r.valid_us=2000000;r.flags=3;r.members=3;r.sequence=1;r.created_us=5000000;
  r2_gnss_record q{};q.root=111;q.root_boot=55;q.mesh_epoch=3;q.sequence=1;q.sampled_us=4900000;q.valid_us=30000000;
  q.known=63;q.values=7;q.sats=12;q.source_kind=1;q.rmc_age_ms=100;q.pps_age_ms=5;q.gga_age_ms=120;
  q.priority1=q.priority2=128;q.clock_class=6;q.accuracy=254;q.variance=UINT16_MAX;q.hdop_centi=75;
  auto gs=[&](uint64_t at){v12::Discovery d{};d.sid=12;d.address=v12::canonical(r.root);d.at=at;d.length=R2_ROLE_AD_BYTES;assert(!r2_role_encode(d.bytes,&r,&group));return d;};
  auto gd=[&](uint64_t at){v12::Discovery d{};d.sid=12;d.address=v12::canonical(q.root);d.at=at;d.length=R2_GNSS_AD_BYTES;assert(!r2_gnss_encode(d.bytes,&q,&group));return d;};
  auto observe=[&](uint64_t at){model.seen(111,111,false,0,true,true,-30,1,at);model.peer(111).boot=55;model.peer(111).source_epoch=3;};
  observe(1000000);model.peer(111).boot=0;model.peer(111).source_epoch=0;auto d=gd(1000000);v12::td_discovery(d);v12::td_mesh_poll(1000000);
  assert(!mesh.reference.reported); // GD waits for observed authenticated scope.
  d=gs(1100000);v12::td_discovery(d);v12::td_mesh_poll(2000000);
  assert(mesh.roles.accepted==1&&mesh.roles.epoch_since_us==1100000&&mesh.reference.accepted==1);
  assert(mesh.reference.hdop_centi==75&&mesh.reference.sats==12&&mesh.reference.values==7&&mesh.reference.wire_version==2);
  assert(v12::td_mesh::current(mesh.reference,mesh.selected,2000000));
  const auto first=mesh.reference.received_us,until=mesh.reference.until_us;
  d=gd(3000000);v12::td_discovery(d);v12::td_mesh_poll(3000000);
  assert(mesh.reference.received_us==first&&mesh.reference.until_us==until&&mesh.reference.accepted==1);
  assert(!v12::td_mesh::live(mesh.roles,3100000)); // Exact GS TTL, no display hold.
  ++q.sequence;q.sampled_us+=1000000;d=gd(4000000);d.bytes[74]^=1;v12::td_discovery(d);v12::td_mesh_poll(4000000);
  assert(mesh.reference.rejected_auth==1&&mesh.reference.until_us==until);
  d=gd(5000000);d.address.val[0]^=1;v12::td_discovery(d);v12::td_mesh_poll(5000000);
  assert(mesh.reference.accepted==1); // Canonical advertiser mandatory.
  d=gd(6000000);v12::td_discovery(d);v12::td_mesh_poll(6000000);assert(mesh.reference.accepted==2);
  q.sequence=1;d=gd(7000000);v12::td_discovery(d);v12::td_mesh_poll(7000000);assert(mesh.reference.replayed==1);
  q.sequence=3;++q.mesh_epoch;d=gd(8000000);v12::td_discovery(d);v12::td_mesh_poll(8000000);assert(mesh.reference.rejected_scope==1);
  --q.mesh_epoch;++q.sequence;d=gd(10000000);v12::td_discovery(d);v12::td_mesh_poll(9000000);assert(mesh.reference.rejected_age==1); // Future receipt rejected.
  // Even a correctly signed retired GD1 record cannot replace or refresh GD2.
  ++q.sequence;q.known&=~R2_GNSS_K_HDOP;q.hdop_centi=UINT16_MAX;
  constexpr unsigned retired_body=72;
  d=gd(10000000);d.length=retired_body+16;d.bytes[0]=d.length-1;d.bytes[6]=1;
  assert(!r2_group_mac(d.bytes+retired_body,&group,"R2GNDG01",d.bytes,retired_body));
  r2_gnss_record decoded{};
  assert(r2_gnss_decode(&decoded,d.bytes,d.length,&group));
  const auto prior=mesh.reference;
  observe(10000000);v12::td_discovery(d);v12::td_mesh_poll(10000000);
  assert(mesh.reference.accepted==prior.accepted&&mesh.reference.received_us==prior.received_us&&
         mesh.reference.until_us==prior.until_us&&mesh.reference.hdop_centi==75);
  // The same sequence still works on GD2, including an unknown HDOP.
  d=gd(10000000);v12::td_discovery(d);v12::td_mesh_poll(11000000);
  assert(mesh.reference.accepted==3&&mesh.reference.wire_version==2&&mesh.reference.hdop_centi==UINT16_MAX&&!(mesh.reference.fields&v12::td_mesh::Hdop));
  // Same mesh label survives a new primary; changing the label resets seen age.
  v12::td_mesh::RoleMonitor roles;
  auto feed=[&](uint64_t at){auto bytes=gs(at);return roles.receive(bytes.bytes,bytes.length,group,r.root,{r.root,r.root_boot,r.source_epoch},at,at);};
  assert(feed(1000000));++r.sequence;r.created_us+=1000000;assert(feed(2000000));assert(roles.snapshot(2000000).epoch_since_us==1000000);
  r.sender=r.root=333;r.sender_boot=r.root_boot=77;r.sequence=1;assert(feed(3000000));assert(roles.snapshot(3000000).epoch_since_us==1000000);
  ++r.sequence;++r.source_epoch;assert(feed(4000000));assert(roles.snapshot(4000000).epoch_since_us==4000000);
  r.sender=r.root=111;r.sender_boot=r.root_boot=55;r.sequence=1;r.source_epoch=3;
  assert(!feed(5000000)&&roles.snapshot(5000000).replayed==1); // Fence survives root replacements.
  // Missing scans withdraw the observed selection; cached diagnostics remain history.
  v12::td_mesh_poll(40000000);assert(!mesh.selected.root&&!v12::td_mesh::current(mesh.reference,mesh.selected,40000000));
  assert(mesh.reference.until_us==40000000&&mesh.reference.received_us==10000000);
 }else if(which=="gm7-epoch-discovery"){
  auto& store=*v12::td_storage;store.mesh_next_us=0;constexpr uint64_t birth=1792986374188267;
  gm7_packet p{};p.group=v12::provision.group.id;p.key_epoch=v12::provision.group.epoch;p.kind=GM7_ANNOUNCE;p.flags=GM7_ELIGIBLE;
  auto& c=p.body.control;c.sender=c.active=111;c.boot=c.active_boot=55;c.sequence=UINT64_C(0x100000001);c.sent_utc_us=birth+86400000000;
  c.max_age_us=2750000;c.source_valid_us=1500000;c.source_gen=c.capture_gen=c.train_gen=1;c.birth_us=birth;c.founder=111;c.term=37;c.timing_epoch=2;c.sent_mono_us=5000000;
  v12::Discovery d{};d.sid=14;d.address=v12::canonical(111);d.length=gm7_wire_size(p.kind)+4;d.at=fake_now=1000000;
  assert(!gm7_ad_encode(d.bytes,sizeof d.bytes,&p,&v12::provision.group));v12::td_discovery(d);v12::td_mesh_poll(fake_now);
  assert(v12::mesh_progress_us==1000000);
  auto m=store.model.view.mesh;assert(m.roles.known&&m.roles.wire_version==4&&m.roles.birth_utc_us==birth&&m.roles.term==37);
  assert(m.selected.root==111&&m.roles.utc_sample_us==birth+86400000000&&m.roles.utc_received_us==1000000);
  // A duplicated signed publication never advances UTC receipt or expiry.
  d.at=fake_now=2000000;v12::td_discovery(d);v12::td_mesh_poll(fake_now);m=store.model.view.mesh;
  assert(m.roles.announcements==1&&m.roles.utc_received_us==1000000&&m.roles.replayed==1);
  assert(v12::mesh_progress_us==1000000);
  // A changed MAC address cannot feed the observer even with a correct tag.
  ++c.sequence;assert(!gm7_ad_encode(d.bytes,sizeof d.bytes,&p,&v12::provision.group));d.address.val[0]^=1;d.at=fake_now=3000000;
  v12::td_discovery(d);v12::td_mesh_poll(fake_now);assert(store.model.view.mesh.roles.announcements==1);d.address.val[0]^=1;
  assert(v12::mesh_progress_us==1000000);
  // Leadership replacement preserves actual birth; receipt time is unrelated.
  c.sender=c.active=222;c.boot=c.active_boot=66;c.sequence=1;c.term=38;c.timing_epoch=7;c.sent_utc_us=birth+90000000000;
  d.address=v12::canonical(222);d.at=fake_now=4000000;assert(!gm7_ad_encode(d.bytes,sizeof d.bytes,&p,&v12::provision.group));v12::td_discovery(d);v12::td_mesh_poll(fake_now);
  m=store.model.view.mesh;assert(m.roles.root==222&&m.roles.birth_utc_us==birth&&m.roles.epoch_since_us==1000000&&m.roles.utc_sample_us==birth+90000000000);
  // Current admitted timing takes precedence over an older cached GM7 report.
  fake_now=5000000;v12::anchor={true,333,444,birth+90000000000,fake_now,fake_now+500000,9,1,0};
  assert(v12::following(fake_now));v12::td_mesh_poll(fake_now);m=store.model.view.mesh;
  assert(m.roles.root==222&&m.selected.root==333&&m.selected.boot==444&&m.selected.epoch==9);
  // Retained replay context after permission expiry is not current selection.
  fake_now=6000000;assert(v12::anchor_valid(fake_now)&&!v12::following(fake_now));
  c.sender=c.active=555;c.boot=c.active_boot=777;c.sequence=1;c.term=39;c.timing_epoch=11;
  d.address=v12::canonical(555);d.at=fake_now;assert(!gm7_ad_encode(d.bytes,sizeof d.bytes,&p,&v12::provision.group));
  v12::td_discovery(d);v12::td_mesh_poll(fake_now);m=store.model.view.mesh;
  assert(m.roles.root==555&&m.selected.root==555&&m.roles.birth_utc_us==birth);

 }else if(which=="tz-current-wire"){
  auto& store=*v12::td_storage;constexpr uint64_t birth=1792986374188267;
  gm7_packet p{};p.group=v12::provision.group.id;p.key_epoch=v12::provision.group.epoch;p.kind=GM7_ANNOUNCE;p.flags=GM7_ELIGIBLE;
  auto& c=p.body.control;c.sender=c.active=111;c.boot=c.active_boot=55;c.sequence=1;
  c.sent_utc_us=birth+86400000000;c.max_age_us=2750000;c.source_valid_us=1500000;
  c.source_gen=c.capture_gen=c.train_gen=1;c.birth_us=birth;c.founder=111;c.term=37;c.timing_epoch=3;c.tz={2,-300};
  v12::Discovery d{};d.sid=14;d.address=v12::canonical(111);d.length=gm7_wire_size(p.kind)+4;d.at=fake_now=1000000;
  assert(!gm7_ad_encode(d.bytes,sizeof d.bytes,&p,&v12::provision.group));
  v12::td_discovery(d);assert(store.gm7.roles(fake_now).tz.value.offset_min==-300);
  v12::anchor={true,111,55,c.sent_utc_us,fake_now,fake_now+1500000,3,1,0};v12::joined_peer=111;v12::joined_boot=55;
  v12::coarse_metadata(d,fake_now);assert(v12::coarse_tz.value.id==2&&v12::coarse_tz.until_us==1750000);
  const auto deadline=v12::coarse_tz.until_us;
  c.tz={2,-360};assert(!gm7_ad_encode(d.bytes,sizeof d.bytes,&p,&v12::provision.group));
  v12::coarse_metadata(d,fake_now);assert(v12::coarse_tz.value.offset_min==-300&&v12::coarse_tz.until_us==deadline);
  ++c.sequence;d.at=fake_now=1100000;assert(!gm7_ad_encode(d.bytes,sizeof d.bytes,&p,&v12::provision.group));
  v12::coarse_metadata(d,fake_now);assert(v12::coarse_tz.value.offset_min==-360);
  d.bytes[d.length-1]^=1;v12::coarse_metadata(d,fake_now);assert(v12::coarse_tz.until_us==1850000);
  v12::changed_scope(fake_now);assert(!v12::coarse_tz.value.id&&!v12::coarse_tz_order.ordered);
 }else return 2;
 // Synthetic PSRAM is explicitly freed for sanitizer ownership checks.
 v12::td_storage->~TdStorage();heap_caps_free(v12::td_storage);v12::td_storage=nullptr;
 std::printf("PASS actual SS3 native %s\n",which.c_str());
}
