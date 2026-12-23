// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Included by the serialized ESP BLE owners. A locator can select the MAC
// context for a new exchange. It cannot supply time, membership or a lease.
uint64_t mesh_progress_us=0;


bool mesh_enrollment_valid(){
  uint8_t bits=0;
  for(auto b:provision.group.psk)bits|=b;
#if defined(ESP_PLATFORM) && !defined(PTOB_HV4_GM)
  if(provision.group.id)return false;
#endif
  return bits&&provision.group.epoch;
}

uint64_t local_mesh(const Discovery& d){
  if(!(d.props&1))return 0;
  const uint8_t *g1=nullptr,*rq=nullptr,*m1=nullptr;
  for(unsigned i=0;i<d.length;){
    const auto n=d.bytes[i];
    if(!n||i+n>=d.length)return 0;
    const auto* p=d.bytes+i+2;
    if(d.bytes[i+1]==255){
      if(n==24&&p[0]=='G'&&p[1]=='1'){if(g1)return 0;g1=p;}
      if(n==RC_DYNAMIC_CAPABILITY_BYTES+1){if(rq)return 0;rq=p;}
      if(n==13&&p[0]==255&&p[1]==255&&p[2]=='M'&&p[3]=='1'){if(m1)return 0;m1=p;}
    }
    i+=n+1;
  }
  auto trial=provision.group;
  if(g1&&!rq&&!m1&&d.sid!=13&&!exclude_direct_gm){
    if((g1[2]&127)!=1||r2_group_get(g1+11,4)!=trial.epoch)return 0;
    trial.id=r2_group_get(g1+3,8);
    const auto sender=r2_group_get(g1+15,8);
    if(!trial.id||!sender||sender==provision.identity||!same_address(d.address,canonical(sender,trial)))return 0;
  }else if(!g1&&rq&&m1&&d.sid==13){
    trial.id=r2_group_get(m1+4,8);
    rc7_control cap{};
#ifdef RC7_LEGACY_DEPTH
    uint8_t digest[16]{};
    constexpr auto max_depth=Rc7Client::MaxDepth;
    if(rc7_locator_decode_tz(&cap,digest,rq,RC_DYNAMIC_CAPABILITY_BYTES,&trial))return 0;
#else
    constexpr auto max_depth=RC_DYNAMIC_MAX_DEPTH;
    if(rc7_capability_decode(&cap,rq,RC_DYNAMIC_CAPABILITY_BYTES,&trial))return 0;
#endif
    if(!cap.sender||cap.sender==provision.identity||!cap.path.depth||cap.path.depth>max_depth)return 0;
#ifdef RC7_LEGACY_DEPTH
    if(cap.path.depth>RC7_LEGACY_DEPTH){
      if(cap.path.node[0].id==provision.identity)return 0;
    }else
#endif
    if(!rc_client.path_usable(cap.path,provision.identity))return 0;
  }else return 0;
  return trial.id;
}

void clear_mesh_context(uint64_t now){
  changed_scope(now);rc_client.request={};
  corrected_clock.clear();coarse_hold.clear();phase_learning={};
  joined_peer=joined_boot=sync_identity=0;sync_selected=false;
  parent_selection.reset();parent_selection.diagnostic(exclude_direct_gm);
  parent_selection.target(parent_diagnostic.target,parent_diagnostic.relay);
  for(unsigned i=0;i<8;++i){locators[i]={};locator_ids[i]=0;recent[i]={};display[i]={};}
  Periodic old{};while(periodic.pop(old)){}
  Incoming reply{};while(incoming.pop(reply)){}
  clear_mesh_metadata();
  provision.group.id=0;
}

// A switch starts only when the upstream owner is idle. Keep it idle while
// retiring the relay, including when the SS3 switches to passive survey mode.
bool drain_mesh(uint64_t now){
  if(!mesh_draining)return false;
  relay_close(now);
  if(!relay_owned()&&!fault&&!peer.connecting&&peer.handle==None&&!sync_pending&&
     !synced&&!sync_terminating&&!sync_cleanup_requested&&!sync_cleanup_queued){
    clear_mesh_context(now);
    mesh_draining=false;
  }
  return true;
}

bool select_local_mesh(const Discovery& d,uint64_t now){
#if defined(PTOB_HV4_GM) && defined(PTOB_ESP_P1)
  if(gm_profile&&provision.group.id)return true;
#elif defined(PTOB_HV4_GM)
  if(gm_profile)return true;
#endif
  if(mesh_draining)return false;
  // Avoid switching on a transient gap. Require 90 seconds without usable
  // context and an independently verified alternative in the current report.
  if(provision.group.id){
    if(anchor_valid(now)||(rc_bound()&&now<rc_client.lease_until)){mesh_progress_us=now;return true;}
    if(!mesh_progress_us)mesh_progress_us=now;
    if(now<mesh_progress_us||now-mesh_progress_us<90000000)return true;
  }
  const auto candidate=local_mesh(d);
  if(!candidate||candidate==provision.group.id)return provision.group.id!=0;
  if(closing||fault||peer.connecting||peer.handle!=None||sync_pending||synced||
     sync_terminating||sync_cleanup_requested||sync_cleanup_queued)return false;
#ifdef PTOB_TWATCH
  if(watch_standby_owned()||watch_standby_pending())return false;
#endif
  if(relay_owned()){
    mesh_draining=true;
    relay_close(now);
    return false;
  }
  stop_scan();
  if(scan||fault||ble_gap_disc_active()||ble_gap_conn_active())return false;
  auto trial=provision.group;trial.id=candidate;
  const auto address=canonical(provision.identity,trial);
  if(ble_hs_id_set_rnd(address.val)){fault=true;return false;}
  if(provision.group.id)clear_mesh_context(now);
  own_address=address;provision.group.id=candidate;mesh_progress_us=now;
  return true;
}
