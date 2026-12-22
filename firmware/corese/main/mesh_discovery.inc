// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Included inside the serialized receiver owner, after its radio operations.
void forget_leader(uint64_t now,bool keep_admission,G1ParentReason cause);
bool corese_relay_mesh(r2_group_config& candidate,const Discovery& d){
 // The M1 suffix only identifies a candidate context. Verify its adjacent RQ.
 constexpr uint8_t prefix[]={2,1,6,17,7},mesh[]={13,255,255,255,'M','1'};
 if(!(d.props&1)||d.length!=185||std::memcmp(d.bytes,prefix,sizeof prefix)||
    std::memcmp(d.bytes+5,rc_service.value,16)||d.bytes[21]!=149||d.bytes[22]!=255||
    std::memcmp(d.bytes+171,mesh,sizeof mesh))return false;
 candidate=provision.group;
 candidate.id=r2_group_get(d.bytes+177,8);
 rc7_control cap{};uint8_t digest[16]{};
 return candidate.id&&!rc7_locator_decode_tz(&cap,digest,d.bytes+23,148,&candidate)&&
        cap.sender&&cap.sender!=provision.identity&&cap.path.depth&&
        cap.path.depth<=Rc7Client::MaxDepth&&cap.publishing;
}
// Give one candidate an acquisition window. Switching on alternating
// advertisements can continually push out the admission retry deadline.
constexpr uint64_t MeshTrialUs=90000000;
uint64_t mesh_selected_at=0;
void corese_select_mesh(const Discovery& d){
 const auto now=micros();
 if(corese_group.id&&(now<mesh_selected_at||now-mesh_selected_at<MeshTrialUs))return;
 if(mode!=R2Mode::Client||closing||fault||stop_pending||parent_diagnostic.pending()||
    member||anchor.source||rc_bound()||peer.connecting||peer.handle!=None||peer.pending||peer.terminating||
    sync_pending||synced||sync_selected||sync_cleanup_queued||sync_cleanup_requested||sync_terminating||sync_handle!=None||
    watch_standby_owned()||ble_gap_conn_active()||now<d.at||now-d.at>250000)return;
 r2_group_config candidate{};
 if(!(d.sid==13?corese_relay_mesh(candidate,d):corese::mesh_locator(candidate,provision.group,d.bytes,d.length,d.sid,d.props,d.address.type,d.address.val,provision.identity))||
    (candidate.id==corese_group.id&&candidate.epoch==corese_group.epoch))return;
 stop_scan();
 if(fault||scan||ble_gap_disc_active())return;
 uint8_t address[6];corese::mesh_address(address,candidate,provision.identity);
 const auto result=ble_hs_id_set_rnd(address);
 if(result){error(result,R2Api::Address);return;}
 // No ACL/PA owner survives this transition. Old timing, diagnostics, TZ,
 // shadow history and locators are revoked before any new JOIN can start.
 forget_leader(now,false,G1ParentReason::SourceChange);
 watch_rc7_retry={};
 mesh_selected_at=now;corese_group=candidate;own_address.type=BLE_ADDR_RANDOM;std::memcpy(own_address.val,address,6);
}
