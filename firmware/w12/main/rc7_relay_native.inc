// Included in the sole G1 NimBLE worker namespace. Fixed callbacks copy only;
// HMAC, replay, source mapping and public controller calls run in relay_poll.
#ifdef V12_R2_RC7_TX_ESTIMATE_LAB
static_assert(V12_R2_G1_LISTENING_PERCENT==100,"RC7 server requires BLE100");
// HV4 commits a profile change only after parent_diagnostic_poll has
// drained the old radio owners. GM7 owns the shared TX hardware in GM,
// including when a standby has a valid upstream clock.
inline bool relay_server_enabled(){
#ifdef PTOB_HV4_GM
  return !gm_profile;
#else
  return true;
#endif
}
Rc7RelayEstimate relay_map;
Rc7RelayHold relay_hold;
#if defined(PTOB_N30) && !defined(PTOB_TWATCH)
Rc7TxRecovery relay_tx_recovery;
#endif
struct RelayChild {uint64_t id=0;rc5_demand demand{};
#ifdef PTOB_W12_PORTRAIT
 uint64_t shown_grant_until=0;
#endif
};
struct RelaySession {
  uint64_t until=0,challenge=0,drain=0;uint32_t generation=0;
  #ifdef PTOB_W12_PORTRAIT
  uint8_t ready_child=255;
#endif
  uint16_t handle=None;bool replied=false,terminating=false;
#ifdef PTOB_N30
  bool timed_reply=false;
#endif
#if defined(PTOB_W12_BLE_RECOVERY) && defined(PTOB_W12_LORA_RX)
  bool ready=false;
  uint8_t request_child=255;
  uint64_t request_until=0;
  rc7_control request{};
#endif
  ble_addr_t address{};rc7_path issued_path{};uint8_t reply[RC_DYNAMIC_CONTROL_BYTES]{};
};
struct RelayWrite {uint64_t at=0;uint32_t generation=0;uint16_t handle=None;uint8_t wire[RC_DYNAMIC_CONTROL_BYTES]{};};
RelayChild relay_children[8]{};RelaySession relay_session;
Ring<RelayWrite,4> relay_writes;
uint64_t relay_challenge=0,relay_cap_at=0,relay_start20=0;
#if defined(PTOB_G1_CAP_RECOVERY) && defined(PTOB_N30)
static n30::AdvDataRetry relay_cap_retry;
#elif defined(PTOB_G1_CAP_RECOVERY)
static w12::AdvDataRetry relay_cap_retry;
#endif
uint64_t relay_trace_at=0;uint8_t relay_trace_remaining=60,relay_last_channel=255;
uint32_t relay_generation=0,relay_admissions=0,relay_refused=0,relay_selected=0,relay_estimate_refused=0;
uint8_t relay_selection_reason=0;
#if defined(PTOB_N30) && !defined(PTOB_TWATCH)
uint32_t tx_refusals[R2Status::TxRefusalCount]{};
uint32_t tx_projection_missing=0,tx_projection_spread=0,tx_projection_masks=0,tx_projection_range20=0;
uint64_t relay_publication_retry_at=0;
#endif
#ifdef PTOB_W12_RC1_SKIP_ONE
uint32_t reacquired_standby=0,selected_after_age_gap=0;
uint32_t missing_snapshot=0,standby_selected=0,expired_upload=0,withdrawn_selected=0;
#endif
struct RelayEstimateDiagnostic {
  uint64_t tick=0,before=0,anchor_before=0,anchor_after=0,map_tick=0,original=0;
  uint32_t cookie=0,half_slots=0,half_us=0;
  uint8_t stage=0,selected_reason=0;
};
RelayEstimateDiagnostic relay_estimate_diagnostic;
struct RelayQueueDiagnostic {
  uint32_t inputs=0,input_refused=0,attempts=0,busy=0,queued=0;
  uint32_t last_us=0,max_us=0,max_busy_us=0,prepared=0,current=0;
  uint32_t packet_refused=0;
  uint64_t busy_since=0;
};
RelayQueueDiagnostic relay_queue_diagnostic;
uint64_t relay_trace_capture=0;
// Capture-only successful estimate evidence sampled by event, independent of
// phase/error/channel. Original selected payload, source and timing gates stay
// unchanged. Only local clock/logger reads; no radio API, formatting or allocation.
uint64_t relay_tx_capture_id=0;uint8_t relay_tx_capture_left=0;
// Companion observation keeps the existing191-byte report payload fixed.
// Same actual selected tuple as kind23; raw map and estimate remain unchanged.
__attribute__((noinline)) void relay_tx_path_observation(const periodic_tx::EstimateRecord& c,
    const Rc7RelayEstimate::PreparedPublication& frozen,uint64_t capture_id){
  const auto& tx_map=relay_map.selected_newer()?relay_map.map:frozen.map;
  const auto& sent=relay_map.sent[0];const auto& own=frozen.path.node[frozen.path.depth];
  Report r{};r.kind=24;r.callback_us=micros();r.actual_length=r.length=160;
  r.bytes[0]=4;r.bytes[1]=c.channel;r.bytes[2]=uint8_t(c.observed.selected.event);r.bytes[3]=uint8_t(c.observed.selected.event>>8);
  const uint32_t words[]={sent.publication,sent.generation,own.epoch,frozen.origin.epoch,uint32_t(frozen.provisional_offset_ns)};
  for(unsigned i=0;i<5;i++)for(unsigned j=0;j<4;j++)r.bytes[4+4*i+j]=uint8_t(words[i]>>(8*j));
  const uint64_t fields[]={own.id,own.boot,frozen.origin.root,frozen.origin.boot,c.tick20,
    uint64_t(tx_map.relative_at(c.tick20)),sent.tx_ns,frozen.provisional_id,capture_id};
  for(unsigned i=0;i<9;i++)for(unsigned j=0;j<8;j++)r.bytes[24+8*i+j]=uint8_t(fields[i]>>(8*j));
  const auto& reference=relay_map.selected_reference();
  const uint64_t endpoints[]={reference.address20,uint64_t(reference.address_ns)};
  for(unsigned i=0;i<2;i++)for(unsigned j=0;j<8;j++)r.bytes[96+8*i+j]=uint8_t(endpoints[i]>>(8*j));
  const int32_t adjustments[]={reference.base_ns,reference.residual_ns,reference.total_ns};
  for(unsigned i=0;i<3;i++)for(unsigned j=0;j<4;j++)r.bytes[112+4*i+j]=uint8_t(uint32_t(adjustments[i])>>(8*j));
  for(unsigned j=0;j<4;j++)r.bytes[124+j]=uint8_t(uint32_t(tx_map.receiver_phase_ns)>>(8*j));
  for(unsigned i=0;i<4;i++)for(unsigned j=0;j<8;j++)r.bytes[128+8*i+j]=uint8_t(c.projections20[i]>>(8*j));
  transport_record(r);
}
__attribute__((noinline)) void relay_tx_observation(const periodic_tx::EstimateRecord& c,uint64_t available20){
  const auto logging=log_status();
  if(!logging.capture_active||!c.estimated||c.stage!=5||
     c.provenance!=tx_estimate::Provenance::ProgrammedHalfSlotMean4AndCsa2)return;
  if(logging.capture_id!=relay_tx_capture_id){relay_tx_capture_id=logging.capture_id;relay_tx_capture_left=60;}
  if((c.observed.selected.event&15)||!relay_tx_capture_left)return;
  const auto* frozen=relay_map.selected_snapshot();
  if(!frozen)return;
  const auto& sent=relay_map.sent[0];const auto& own=frozen->path.node[frozen->path.depth];
  Report r{};r.kind=23;r.callback_us=micros();r.actual_length=r.length=184;
  r.bytes[0]=1;r.bytes[1]=uint8_t(c.provenance);r.bytes[2]=c.channel;r.bytes[3]=c.stage;
  r.bytes[4]=uint8_t(c.observed.selected.event);r.bytes[5]=uint8_t(c.observed.selected.event>>8);
  const auto& tx_map=relay_map.selected_newer()?relay_map.map:frozen->map;
  const bool rate_known=std::isfinite(tx_map.rate)&&std::abs(tx_map.rate)<=50000;
  r.bytes[6]=uint8_t(rate_known);r.bytes[7]=uint8_t(relay_map.selected_newer());
  const uint32_t fields[]={sent.publication,sent.generation,own.epoch,frozen->origin.epoch,
    sent.age_us,c.observed.kind,c.anchor.half_slots,c.anchor.half_us,c.uncertainty_ns};
  for(unsigned i=0;i<9;i++)for(unsigned j=0;j<4;j++)r.bytes[8+4*i+j]=uint8_t(fields[i]>>(8*j));
  const uint64_t times[]={own.id,own.boot,frozen->origin.root,frozen->origin.boot,c.tick20,
    c.observed.before20,c.anchor.before,c.anchor.after,sent.tx_ns,available20,tx_map.tick,
    uint64_t(tx_map.epoch),uint64_t(tx_map.phase),relay_map.selected_newer()?relay_map.original20:frozen->original20,
    frozen->queued_at20,frozen->origin.issued,frozen->origin.expires};
  for(unsigned i=0;i<17;i++)for(unsigned j=0;j<8;j++)r.bytes[44+8*i+j]=uint8_t(times[i]>>(8*j));
  const uint32_t rate=rate_known?uint32_t(int32_t(std::llround(tx_map.rate*1000))):0;
  for(unsigned j=0;j<4;j++)r.bytes[180+j]=uint8_t(rate>>(8*j));
  --relay_tx_capture_left;transport_record(r);
  relay_tx_path_observation(c,*frozen,logging.capture_id);
}

#ifdef PTOB_N30_CARRIER_TX
// Copy the controller's selected bank on the serialized worker. Formatting
// and UART writes belong to the main task. An RF transmission is unmeasured.
__attribute__((noinline)) void trace_selected_carrier(const periodic_tx::EstimateRecord& capture){
  if(capture.observed.selected.flags!=1 || !n30_carrier_capture_active())return;
  Report row{};
  row.kind=47;row.length=row.actual_length=190;row.callback_us=micros();
  row.rx_stamp.sequence=capture.observed.sequence;row.rx_stamp.epoch=capture.observed.epoch;
  row.rx_stamp.event=capture.observed.selected.event;row.rx_stamp.channel=capture.channel;
  std::memcpy(row.bytes,capture.observed.selected.data,190);
  transport_record(row);
}
#endif

uint8_t relay_cap[RC_DYNAMIC_CONTROL_BYTES]{};rc7_path relay_cap_path{};
bool relay_configured=false,relay_pa=false,relay_discovery=false,relay_advertising=false,relay_cap_dirty=true,relay_data_dirty=false;
#ifdef PTOB_RC9
uint8_t relay_profile=7;
#endif
bool relay_stopping=false;uint64_t relay_stop_deadline=0;
bool relay_admission_locked=false;
bool relay_parent_locked(uint64_t now){return now<corrected_publication_until()&&lock_protected(now);}
#if defined(PTOB_N30) || (defined(PTOB_W12_BLE_RECOVERY) && defined(PTOB_W12_LORA_RX))
bool relay_acquisition_current(uint64_t now);
#endif
bool relay_session_retained(uint64_t now){
#if defined(PTOB_N30) || (defined(PTOB_W12_BLE_RECOVERY) && defined(PTOB_W12_LORA_RX))
#ifdef PTOB_RC9
  if(relay_profile!=7)return false;
#endif
#ifdef PTOB_N30
  // The original ACL can carry CAP/PENDING during a short same-scope loss.
  if(relay_session.terminating||relay_session.timed_reply)return false;
#endif
  // Continue only an already accepted RC7 exchange in the same live PA
  // acquisition. Its original ACL lifetime also bounds the timing wait.
  return relay_session.handle!=None&&now<relay_session.until&&
    relay_hold.can_retain(now)&&relay_acquisition_current(now)&&
    rc7_path_same(&relay_session.issued_path,&relay_map.path);
#else
  (void)now;
  return false;
#endif
}
bool relay_rescan_pending=false;
rc_slots relay_slots{};uint8_t relay_retained_slot=0;bool relay_startup_checked=false;
bool relay_slot_scanning(){return relay_slots.scanning;}
uint32_t relay_slot_random(){uint32_t value=0;esp_fill_random(&value,sizeof value);return value;}
void relay_slot_observe(const rc7_control& cap,int8_t rssi,uint64_t now){
  if(!cap.publishing||cap.sender==provision.identity||rc7_path_empty(&cap.path))return;
  const auto slot=cap.path.node[cap.path.depth].slot;
  rc_slots_seen(&relay_slots,slot,rssi,now);
  if(cap.path.depth>RC7_LEGACY_DEPTH||relay_slots.cyclic||
     !relay_map.valid||cap.sender>=provision.identity||slot!=relay_slots.old_slot||
     rssi==127||rssi<RC_SLOT_CONFLICT_RSSI)return;
  const auto& a=cap.path.node[0];const auto& b=relay_map.path.node[0];
  if(cap.path.source_epoch==relay_map.path.source_epoch&&a.id==b.id&&a.boot==b.boot&&a.train==b.train&&a.epoch==b.epoch)
    rc_slots_contender(&relay_slots,cap.sender,now);
}
uint16_t relay_quarantined[4]={None,None,None,None};bool relay_quarantine_sent[4]{};
uint64_t relay_quarantine_until[4]{};ble_addr_t relay_quarantine_address[4]{};
bool relay_quarantine_timed_out[4]{};
uint32_t relay_admission_overlaps=0,relay_quarantine_timeouts=0;
bool relay_api(int rc,R2Api site){if(!rc)return true;error(rc,site);return false;}
uint32_t relay_flags(uint64_t now20){
 if(!relay_server_enabled())return 0;
#ifdef PTOB_RC9
 if(relay_profile==9)return 0;
#endif
 uint32_t flags=1u|2u|(uint32_t(relay_advertising)<<2)|(uint32_t(relay_pa)<<3)|
  (uint32_t(relay_map.ready(now20)&&relay_pa)<<4)|(uint32_t(relay_session.handle!=None)<<5)|
  (uint32_t(relay_selected!=0)<<6)|(uint32_t(relay_estimate_refused!=0)<<7)|(uint32_t(relay_admission_locked)<<8)|
  (uint32_t(relay_hold.deadline()!=0)<<9);
#ifdef PTOB_W12_LORA_RX
 // Passive placement state rides on the existing worker snapshot.
 flags|=(uint32_t(relay_slots.scanning)<<10)|(uint32_t(relay_slots.scanning&&relay_slots.listening)<<11)|
  (uint32_t(relay_slots.rollbacks!=0)<<12)|(uint32_t(relay_slots.busy!=0)<<13)|
  (uint32_t(relay_retained_slot)<<14)|(uint32_t(relay_start20!=0)<<16);
#endif
 return flags;
}
bool relay_quarantine_owned(){for(const auto h:relay_quarantined)if(h!=None)return true;return false;}
bool relay_owned(){const auto tx=periodic_tx::status();return relay_configured||relay_pa||relay_discovery||relay_advertising||relay_session.handle!=None||relay_quarantine_owned()||tx.installed||tx.armed;}
bool relay_acl_available(){return relay_session.handle==None&&!relay_quarantine_owned();}
// Fixed observation only: no callback formatting, allocation, controller call
// or eligibility change. Ordinary status and its stack/frame size stay intact.
// Event1 is CONNECT,2/3 are terminate begin/return,4 is a DISCONNECT snapshot.
void relay_owner_trace(uint8_t event,uint8_t decision,uint16_t handle,int lookup,
                       const ble_gap_conn_desc* desc,uint16_t gates,uint8_t slot,
                       uint64_t deadline,int result){
  Report r{};r.kind=22;r.callback_us=micros();r.handle=handle;r.cycle=relay_generation;
  r.actual_length=r.length=64;r.bytes[0]=1;r.bytes[1]=event;r.bytes[2]=decision;
  r.bytes[3]=desc?desc->role:255;
  r.bytes[4]=uint8_t(relay_admission_locked)|uint8_t(peer.connecting)<<1|
    uint8_t(peer.handle!=None)<<2|uint8_t(relay_session.handle!=None)<<3|
    uint8_t(closing)<<4|uint8_t(fault)<<5|uint8_t(relay_stopping)<<6|uint8_t(full_listening())<<7;
  r.bytes[5]=slot;
  for(unsigned i=0;i<4;i++){r.bytes[6+i]=uint8_t(uint32_t(lookup)>>(8*i));r.bytes[10+i]=uint8_t(uint32_t(result)>>(8*i));}
  const uint16_t values[]={gates,peer.handle,relay_session.handle};
  for(unsigned i=0;i<3;i++)for(unsigned j=0;j<2;j++)r.bytes[14+2*i+j]=uint8_t(values[i]>>(8*j));
  if(desc){r.bytes[20]=desc->peer_id_addr.type;std::memcpy(r.bytes+21,desc->peer_id_addr.val,6);}
  r.bytes[27]=uint8_t(client.running)|uint8_t(client.stopping)<<1|uint8_t(stop_pending)<<2|
    uint8_t(r.callback_us<=UINT64_MAX-2000000)<<3;
  const uint64_t times[]={deadline,peer.drain_until,relay_session.drain,peer.identity};
  for(unsigned i=0;i<4;i++)for(unsigned j=0;j<8;j++)r.bytes[32+8*i+j]=uint8_t(times[i]>>(8*j));
  transport_record(r);
}
uint64_t relay_demand_until(){
  uint64_t until=0;
  for(const auto& child:relay_children)
    if(child.id&&child.demand.local_boot==boot_id&&child.demand.deadline>until)until=child.demand.deadline;
  return until;
}
bool relay_demand_live(uint64_t now){const auto until=relay_demand_until();return until&&now<until;}
void relay_quarantine_poll(uint64_t now){
  for(unsigned i=0;i<4;i++)if(relay_quarantined[i]!=None){
    if(now>=relay_quarantine_until[i]&&!relay_quarantine_timed_out[i]){
      relay_quarantine_timed_out[i]=true;inc(relay_quarantine_timeouts);
      error(BLE_HS_ETIMEOUT,R2Api::Disconnect);
    }
    if(relay_quarantine_sent[i])continue;
    const auto handle=relay_quarantined[i];const auto deadline=relay_quarantine_until[i];
    relay_owner_trace(2,0,handle,0,nullptr,0,uint8_t(i),deadline,0);
    const int rc=ble_gap_terminate(handle,BLE_ERR_REM_USER_CONN_TERM);
    relay_owner_trace(3,0,handle,0,nullptr,0,uint8_t(i),deadline,rc);
    if(relay_quarantined[i]!=handle)continue;
    if(rc==BLE_HS_ENOTCONN){relay_quarantined[i]=None;relay_quarantine_until[i]=0;}
    else if(!rc||rc==BLE_HS_EALREADY)relay_quarantine_sent[i]=true;
    else relay_api(rc,R2Api::Disconnect);
  }
}
void relay_fence(){
#ifdef PTOB_G1_RC9_SERVER
 // Background normal-BLE scope changes cannot retire a live RC9 source lease.
 if(relay_profile==9&&!closing&&!fault&&!relay_stopping)return;
#endif
relay_hold.clear();relay_admission_locked=false;relay_slots.scanning=false;relay_rescan_pending=false;relay_map.fence();relay_cap_dirty=true;relay_data_dirty=false;relay_start20=0;relay_queue_diagnostic.busy_since=0;}
void relay_pause_cap(){
#ifdef PTOB_G1_CAP_RECOVERY
  // A delayed ADV_COMPLETE can clear our earlier-start flag while NimBLE
  // still owns a later active CAP. Its public state must also be stopped
  // before set_data/remove; EBUSY is not proof of removal or radio OFF.
  if(!relay_advertising&&!ble_gap_ext_adv_active(1))return;
#else
  if(!relay_advertising)return;
#endif
  const int rc=ble_gap_ext_adv_stop(1);
  if(!rc||rc==BLE_HS_EALREADY)relay_advertising=false;else relay_api(rc,R2Api::AdvStop);}
void relay_stop_pa(){
#if defined(PTOB_N30) && !defined(PTOB_TWATCH)
  relay_tx_recovery.corrected();
#endif
  if(relay_pa){const int rc=ble_gap_periodic_adv_stop(0);if(!rc||rc==BLE_HS_EALREADY)relay_pa=false;else relay_api(rc,R2Api::AdvStop);}
  if(relay_discovery){const int rc=ble_gap_ext_adv_stop(0);if(!rc||rc==BLE_HS_EALREADY)relay_discovery=false;else relay_api(rc,R2Api::AdvStop);}
  if(!relay_pa&&!relay_discovery&&!periodic_tx::stop())fault=true;
}
constexpr uint8_t FinalNoticeDataSite=68;
bool relay_publication_data_accepted(int result,uint8_t site);
// Trial control packet is the only payload this worker submits during retirement.
struct Rc7FinalNotice {
 uint8_t wire[190]{};
 uint64_t deadline=0;
 bool queued=false;
};
Rc7FinalNotice final_notice;
void relay_begin_notice(uint64_t now,unsigned cause){
#ifdef PTOB_RC9
 if(relay_profile!=7)return;
#endif
 if(final_notice.deadline || !relay_pa || !relay_map.valid || closing || fault ||
    relay_stopping || client.stopping || !relay_demand_live(now) || relay_map.publication==UINT32_MAX)return;
 if(!cause)cause=relay_map.path.depth;
 if(!withdrawal_encode(final_notice.wire,&relay_map.path,cause,relay_map.publication+1,&provision.group))return;
 final_notice.deadline=std::min(now+UINT64_C(187500),relay_demand_until());
 if(parent_diagnostic.pending())final_notice.deadline=std::min(final_notice.deadline,parent_diagnostic.deadline_us);
 final_notice.queued=false;
}
bool relay_notice_poll(uint64_t now){
 if(!final_notice.deadline)return false;
 // The existing stop and lease deadlines always take precedence.
 if(now>=final_notice.deadline || closing || fault || client.stopping || !relay_pa){
   final_notice={};relay_stop_pa();return false;
 }
 periodic_tx::EstimateRecord discarded{};
 for(unsigned i=0;i<periodic_tx::Capacity&&periodic_tx::pop_estimated(discarded);++i){}
 if(periodic_tx::status().fault){final_notice={};relay_stop_pa();return false;}
 if(!final_notice.queued && periodic_tx::prepare_estimated_payload(final_notice.wire,190)){
   auto* mb=ble_hs_mbuf_from_flat(final_notice.wire,190);
   if(!mb){final_notice={};relay_stop_pa();return false;}
   if(!relay_publication_data_accepted(ble_gap_periodic_adv_set_data(0,mb),FinalNoticeDataSite)){
     final_notice={};relay_stop_pa();return false;
   }
   final_notice.queued=true;
 }
 return true;
}

void relay_idle_publication(uint64_t now){
  const auto tx=periodic_tx::status();
  if(!relay_pa&&!relay_discovery&&!tx.installed&&!tx.armed&&!relay_start20)return;
  const auto until=relay_demand_until();const auto drain_begin=until&&until<=now?until:now;
  // Public controller stops and hook retirement precede ring/bank retirement.
  // This is a downstream owner drain, never a shutdown of healthy reception.
  relay_stop_pa();
  periodic_tx::EstimateRecord discarded{};
  for(unsigned i=0;i<periodic_tx::Capacity&&periodic_tx::pop_estimated(discarded);i++){}
  const auto stopped=periodic_tx::status();const auto done=micros();
  if(relay_pa||relay_discovery||stopped.installed||stopped.armed||done<now||done-drain_begin>=2000000){fault=true;return;}
  if(!relay_map.retire_publication()){fault=true;return;}
  relay_start20=0;relay_data_dirty=false;relay_cap_dirty=true;relay_queue_diagnostic.busy_since=0;
}
bool relay_publication_data_accepted(int result,uint8_t site){
  if(!result)return true;
#if defined(PTOB_N30) && !defined(PTOB_TWATCH)
  constexpr uint64_t RetryUs=1000000;
  const auto now=micros();
  if(result==0x207&&now<=UINT64_MAX-RetryUs){
    // Retire the downstream publication so a refused update cannot leave
    // a pending TX bank. The final notice already stops PA on failure.
    relay_publication_retry_at=now+RetryUs;
    note(result,R2Api::AdvData);inc(setup_retries);
    if(site!=FinalNoticeDataSite)relay_idle_publication(now);
    return false;
  }
#endif
  error(result,R2Api::AdvData,site);return false;
}
bool relay_publication_demand(){
  const auto now=micros();if(relay_demand_live(now))return true;
  relay_idle_publication(now);return false;
}
void relay_terminate(uint64_t now){if(relay_session.handle==None||relay_session.terminating)return;
  const auto handle=relay_session.handle;const auto generation=relay_session.generation;
  const int rc=ble_gap_terminate(handle,BLE_ERR_REM_USER_CONN_TERM);
  if(relay_session.handle!=handle||relay_session.generation!=generation)return;
  if(!rc||rc==BLE_HS_EALREADY||rc==BLE_HS_ENOTCONN){relay_session.terminating=true;relay_session.drain=now+2000000;
    if(relay_stopping&&relay_session.drain>relay_stop_deadline)relay_session.drain=relay_stop_deadline;
    if(rc==BLE_HS_ENOTCONN)relay_session={};
  }else relay_api(rc,R2Api::Disconnect);
}
void relay_close(uint64_t now,bool preserve_demand){
  if(!relay_stopping){relay_stopping=true;relay_stop_deadline=closing?close_until:client.stop_deadline_us?client.stop_deadline_us:now+2000000;relay_fence();}
  // A normal-parent rebind does not revoke independent original RC9 leases.
  // OFF/fault/profile switches use the ordinary clearing path.
  if(!preserve_demand)for(auto& child:relay_children)child={};
  relay_pause_cap();if(!relay_notice_poll(now))relay_stop_pa();relay_terminate(now);
  // Retire frozen-bank references before a later explicit activation. No
  // stopped-scope estimate may survive as publication or block a fresh start.
  periodic_tx::EstimateRecord discarded{};
  for(unsigned i=0;i<periodic_tx::Capacity&&periodic_tx::pop_estimated(discarded);i++){}
  relay_quarantine_poll(now);
  RelayWrite discard{};while(relay_writes.pop(discard)){}
  if(relay_session.handle!=None&&now>=relay_session.drain&&relay_session.terminating)fault=true;
  if(!relay_pa&&!relay_discovery&&!relay_advertising&&relay_session.handle==None&&relay_configured){
    const int a=ble_gap_ext_adv_remove(0),b=ble_gap_ext_adv_remove(1);
    if((!a||a==BLE_HS_ENOENT||a==BLE_HS_EALREADY)&&(!b||b==BLE_HS_ENOENT||b==BLE_HS_EALREADY))relay_configured=false;else fault=true;
  }
  if(relay_owned()&&now>=relay_stop_deadline)fault=true;
}
int relay_gap(ble_gap_event* e,void*){
  const auto now=micros();
  if(e->type==BLE_GAP_EVENT_CONNECT){relay_advertising=false;
    if(e->connect.status){relay_owner_trace(1,0,e->connect.conn_handle,0,nullptr,0,255,0,e->connect.status);relay_cap_dirty=true;return 0;}
    ble_gap_conn_desc d{};
    const int lookup=ble_gap_conn_find(e->connect.conn_handle,&d);
    const bool descriptor=!lookup&&d.role==BLE_GAP_ROLE_SLAVE;
    // NimBLE may report the same established slave ACL again after remote
    // feature/version exchange. The exact live descriptor acknowledges its
    // existing owner; it cannot renew a challenge, lifetime or drain deadline.
    if(descriptor&&e->connect.conn_handle==relay_session.handle&&same_address(d.peer_id_addr,relay_session.address)){
      relay_owner_trace(1,4,e->connect.conn_handle,lookup,&d,0,255,relay_session.until,0);return 0;
    }
    for(unsigned i=0;i<4;i++)if(descriptor&&e->connect.conn_handle==relay_quarantined[i]&&
        same_address(d.peer_id_addr,relay_quarantine_address[i])){
      relay_owner_trace(1,4,e->connect.conn_handle,lookup,&d,0,uint8_t(i),relay_quarantine_until[i],0);return 0;
    }
    const uint16_t observed_gates=uint16_t(!lookup)|uint16_t(descriptor)<<1|
      uint16_t(relay_admission_locked)<<2|uint16_t(relay_acl_available())<<3|
      uint16_t(peer.handle==None)<<4|uint16_t(!peer.connecting)<<5|uint16_t(full_listening())<<6|
      uint16_t(!closing)<<7|uint16_t(!fault)<<8|uint16_t(!relay_stopping)<<9|
      uint16_t(relay_generation!=UINT32_MAX)<<10|uint16_t(relay_challenge<UINT64_MAX-1)<<11|
      uint16_t(e->connect.conn_handle!=peer.handle)<<14|uint16_t(e->connect.conn_handle!=relay_session.handle)<<15;
    const bool owned=relay_server_enabled()&&descriptor&&relay_admission_locked&&
      relay_acl_available()&&peer.handle==None&&!peer.connecting&&full_listening()&&!closing&&!fault&&!relay_stopping&&
      relay_generation!=UINT32_MAX&&relay_challenge<UINT64_MAX-1;
    if(!owned){
      // A delayed CONNECT is still a real controller owner. Preserve it for
      // worker teardown even after an earlier fault closed normal service.
      unsigned at=4;for(unsigned i=0;i<4;i++)if(relay_quarantined[i]==e->connect.conn_handle){at=i;break;}
      if(at==4)for(unsigned i=0;i<4;i++)if(relay_quarantined[i]==None){at=i;break;}
      // Stopping CAP advertising can yield while an already established
      // incoming ACL's CONNECT is still queued. Refuse all access, account
      // this real owner and drain it in the worker. A healthy upstream
      // admission overlap is recoverable; malformed/aliased/late owners and
      // a missed original drain remain hard faults.
      const bool overlap=descriptor&&at<4&&relay_quarantined[at]==None&&
        e->connect.conn_handle!=peer.handle&&e->connect.conn_handle!=relay_session.handle&&
        (peer.connecting||peer.handle!=None||!relay_admission_locked||relay_session.handle!=None||relay_quarantine_owned())&&
        full_listening()&&client.running&&!client.stopping&&!closing&&!fault&&!relay_stopping&&
        !stop_pending&&relay_generation!=UINT32_MAX&&relay_challenge<UINT64_MAX-1&&now<=UINT64_MAX-2000000;
      const bool empty=at<4&&relay_quarantined[at]==None;
      if(empty){
        relay_quarantined[at]=e->connect.conn_handle;relay_quarantine_address[at]=d.peer_id_addr;
        relay_quarantine_sent[at]=relay_quarantine_timed_out[at]=false;
        relay_quarantine_until[at]=now<=UINT64_MAX-2000000?now+2000000:now;
        if(closing&&close_until<relay_quarantine_until[at])relay_quarantine_until[at]=close_until;
        if(relay_stopping&&relay_stop_deadline<relay_quarantine_until[at])relay_quarantine_until[at]=relay_stop_deadline;
      }
      const uint16_t gates=observed_gates|uint16_t(at<4)<<12|uint16_t(empty)<<13;
      relay_owner_trace(1,overlap?2:3,e->connect.conn_handle,lookup,lookup?nullptr:&d,gates,
        at<4?uint8_t(at):255,at<4?relay_quarantine_until[at]:0,0);
      if(overlap){inc(relay_admission_overlaps);inc(relay_refused);note(BLE_HS_EBUSY,R2Api::Connect);}
      else error(BLE_HS_EBUSY,R2Api::Connect,2);
      return 0;
    }
    relay_owner_trace(1,1,e->connect.conn_handle,lookup,&d,observed_gates,255,now+2000000,0);
    relay_session={};relay_session.handle=e->connect.conn_handle;relay_session.generation=++relay_generation;
    relay_session.until=now+2000000;relay_session.address=d.peer_id_addr;relay_session.challenge=relay_challenge++;
    relay_session.issued_path=relay_cap_path;std::memcpy(relay_session.reply,relay_cap,RC_DYNAMIC_CONTROL_BYTES);relay_cap_dirty=true;
  }else if(e->type==BLE_GAP_EVENT_DISCONNECT){const auto& d=e->disconnect.conn;
    relay_owner_trace(4,0,d.conn_handle,0,&d,0,255,0,e->disconnect.reason);
    for(unsigned i=0;i<4;i++)if(d.conn_handle==relay_quarantined[i]){
      if(now>=relay_quarantine_until[i]&&!relay_quarantine_timed_out[i]){inc(relay_quarantine_timeouts);error(BLE_HS_ETIMEOUT,R2Api::Disconnect);}
      relay_quarantined[i]=None;relay_quarantine_sent[i]=relay_quarantine_timed_out[i]=false;relay_quarantine_until[i]=0;
    }
    if(d.conn_handle==relay_session.handle&&d.role==BLE_GAP_ROLE_SLAVE&&same_address(d.peer_id_addr,relay_session.address)){
      if(relay_stopping&&now>=relay_stop_deadline)fault=true;
      relay_session={};relay_cap_dirty=true;
    }
  }else if(e->type==BLE_GAP_EVENT_ADV_COMPLETE){
    if(e->adv_complete.instance==1)relay_advertising=false;
    else if(e->adv_complete.instance==0){relay_discovery=false;if(!relay_stopping){fault=true;relay_fence();}}
  }
  return 0;
}
uint16_t relay_control_bytes(){
#ifdef PTOB_G1_RC9_SERVER
 if(relay_profile==9)return rc9::ControlBytes;
#endif
 return RC_DYNAMIC_CONTROL_BYTES;
}
int relay_access(uint16_t h,uint16_t,ble_gatt_access_ctxt* ctx,void* profile){
  if(!relay_server_enabled())return BLE_ATT_ERR_UNLIKELY;
#ifdef PTOB_G1_RC9_SERVER
  const auto expected=reinterpret_cast<uintptr_t>(profile)==9?9:7;
  if(relay_profile!=expected)return BLE_ATT_ERR_UNLIKELY;
#else
  (void)profile;
#endif
  const auto now=micros();
  if(h!=relay_session.handle||relay_session.terminating||relay_stopping||closing||fault||!full_listening()||
    now>=relay_session.until||(!relay_admission_locked&&!relay_session_retained(now))||
    ble_att_mtu(h)<226)return BLE_ATT_ERR_UNLIKELY;
  if(ctx->offset)return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
  const auto bytes=relay_control_bytes();
  if(ctx->op==BLE_GATT_ACCESS_OP_READ_CHR){
#if defined(PTOB_W12_BLE_RECOVERY) && defined(PTOB_W12_LORA_RX)
    // The authenticated CAP lets the client poll within its existing
    // transaction deadline. A stored READY must wait for actual timing.
    if(relay_session.ready&&!relay_admission_locked)
      return os_mbuf_append(ctx->om,relay_cap,bytes)?BLE_ATT_ERR_INSUFFICIENT_RES:0;
#endif
    if(os_mbuf_append(ctx->om,relay_session.reply,bytes))return BLE_ATT_ERR_INSUFFICIENT_RES;
#ifdef PTOB_W12_PORTRAIT
    if(relay_session.replied&&relay_session.ready_child<8){
      auto& child=relay_children[relay_session.ready_child];
      child.shown_grant_until=child.demand.deadline;
      mark_lamp(PacketLamp::GrantTx,micros());
    }
#endif
    return 0;
  }
#if defined(PTOB_W12_BLE_RECOVERY) && defined(PTOB_W12_LORA_RX)
  if(relay_session.request_child<8)return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
#endif
  if(ctx->op!=BLE_GATT_ACCESS_OP_WRITE_CHR||OS_MBUF_PKTLEN(ctx->om)!=bytes||relay_session.replied)return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
  RelayWrite row{};row.at=micros();row.generation=relay_session.generation;row.handle=h;
  if(os_mbuf_copydata(ctx->om,0,bytes,row.wire))return BLE_ATT_ERR_UNLIKELY;
  return relay_writes.push(row)?0:BLE_ATT_ERR_INSUFFICIENT_RES;
}
const ble_gatt_chr_def relay_chars[]={[]{ble_gatt_chr_def c{};c.uuid=&rc_data_uuid.u;c.access_cb=relay_access;
  c.flags=BLE_GATT_CHR_F_WRITE|BLE_GATT_CHR_F_READ;return c;}(),{}};
#ifdef PTOB_G1_RC9_SERVER
const ble_gatt_chr_def rc9_chars[]={[]{ble_gatt_chr_def c{};c.uuid=&rc9_data_uuid.u;c.access_cb=relay_access;
 c.arg=reinterpret_cast<void*>(uintptr_t(9));c.flags=BLE_GATT_CHR_F_WRITE|BLE_GATT_CHR_F_READ;return c;}(),{}};
#endif
void relay_input(const rc7_path& parent,const rc5_origin& origin,const uint8_t* proof,uint64_t original20,
                 uint32_t incarnation,uint64_t completion20,uint32_t inherited_age,uint64_t parent_tx_ns=0){
  (void)parent_tx_ns;
  if(!relay_server_enabled())return;
#ifdef PTOB_G1_RC9_SERVER
  if(relay_profile==9||rc9_server_selected(micros()))return;
#endif
  if(!full_listening()||closing||fault||relay_stopping)return;
  const auto old=relay_map.path;
  const auto reference=periodic_rx::rf_reference();
  if(relay_map.input(parent,origin,proof,corrected_clock.prediction(),original20,incarnation,completion20,
    inherited_age,provision.identity,boot_id,provision.group,rc7_provisional_config(),
    reference.valid&&reference.phy==0&&reference.extra_us==4&&incarnation&&reference.epoch==incarnation)){
#if !defined(PTOB_TWATCH) && (defined(PTOB_N30) || defined(PTOB_W12_BLE_RECOVERY))
    uint64_t installed20=0;
    if(clock_reference_read(&installed20)){
      relay_map.confirm_activation(installed20);
#ifdef PTOB_RC7_DEFERRED_FOLLOWUPS
      if(parent_tx_ns)relay_map.verified_parent(installed20,parent_tx_ns,
                                                corrected_clock.frequency_trained(installed20));
#endif
    }
#endif
    inc(relay_queue_diagnostic.inputs);
    relay_data_dirty=true;
    if(!rc7_path_same(&old,&relay_map.path)){
#ifdef PTOB_W12_LORA_RX
      if(relay_slots.scanning)rc_slots_rollback(&relay_slots,micros());
#endif
      relay_hold.clear();relay_cap_dirty=true;relay_stop_pa();relay_start20=0;
    }
  }else inc(relay_queue_diagnostic.input_refused);
}
void relay_stage_origin(const rc7_path& parent,const rc5_origin& origin,const uint8_t* proof,
                        const periodic_rx::Stamp& capture,uint64_t available20){
  if(!relay_server_enabled()||!relay_pa||!full_listening()||!synced||sync_terminating||sync_cleanup_requested||
     sync_cleanup_queued||capture.epoch!=sync_capture_epoch||
     !Rc7Client::captured(capture,available20))return;
  const auto now=micros();
  const auto until=std::min(corrected_publication_until(),anchor.until);
  if(now>=until||!current_parent_time(now))return;
  const uint64_t remaining=until-now;
  // available20 was read before now, so adding the remaining host interval
  // at the conservative -300 ppm rate gives an earlier local ceiling.
  if(remaining>1500000)return;
  const auto ticks=remaining*19994/1000;
  if(available20<=UINT64_MAX-ticks&&
     relay_map.stage_origin(parent,origin,proof,available20,available20+ticks,provision.group))
    relay_data_dirty=true;
}
bool relay_cap_configure(){
  ble_gap_ext_adv_params a{};a.own_addr_type=BLE_OWN_ADDR_RANDOM;a.itvl_min=a.itvl_max=160;
  a.primary_phy=a.secondary_phy=Rc7TxReference::Ble1MPhy;a.tx_power=0;int8_t power=127;
  a.sid=13;a.connectable=1;
#ifdef PTOB_G1_RC9_SERVER
  if(relay_profile==9)a.sid=15;
#endif
  return relay_api(ble_gap_ext_adv_configure(1,&a,&power,relay_gap,nullptr),R2Api::AdvConfigure);
}
#ifdef PTOB_G1_CAP_RECOVERY
bool relay_cap_blocked(){return fault||closing||relay_stopping||control_acl_owned();}
#endif
#if defined(PTOB_N30) && defined(PTOB_G1_CAP_RECOVERY)
bool n30_cap_data_complete(int result,uint64_t now,uint8_t site){
  if(!result&&!relay_cap_retry.expired(now)){relay_cap_retry.reset();return true;}
  if(!result)result=0x207;
  // A paused discovery advertiser has no time authority. Keep its original
  // two short retries, then leave it quiet for a second without recreating
  // the controller set or stopping upstream reception or downstream PA.
  if((result==0x207||result==BLE_HS_ENOMEM)&&
     (relay_cap_retry.defer(result,now)||relay_cap_retry.cool_down(now))){
    note(result,R2Api::AdvData);inc(setup_retries);return false;
  }
  error(result,R2Api::AdvData,site);return false;
}
#endif
[[gnu::noinline]] bool relay_cap_update(uint64_t now){
#ifdef PTOB_G1_CAP_RECOVERY
  auto& capacity_retry=relay_cap_retry;
#elif defined(PTOB_N30)
  static n30::AdvDataRetry capacity_retry;
#endif
#if defined(PTOB_N30) || defined(PTOB_G1_CAP_RECOVERY)
  if(!capacity_retry.ready(now))return false;
#endif
#ifdef PTOB_G1_CAP_RECOVERY
  if(relay_cap_blocked())return false;
#else
  if(relay_session.handle!=None||peer.connecting||peer.handle!=None)return false;
#endif
  relay_pause_cap();
#ifdef PTOB_G1_CAP_RECOVERY
  // A stop can yield to GAP callbacks. Recheck owners before another HCI call.
  if(relay_cap_blocked()||relay_advertising)return false;
#if defined(PTOB_N30)
  if(capacity_retry.expired(micros()))return n30_cap_data_complete(0x207,micros(),61);
#else
  if(capacity_retry.expired(micros())){error(0x207,R2Api::AdvData,61);return false;}
  if(capacity_retry.needs_configure()){
    if(!relay_cap_configure())return false;
    capacity_retry.configured();
    if(relay_cap_blocked())return false;
    if(capacity_retry.expired(micros())){error(0x207,R2Api::AdvData,61);return false;}
  }
#endif
#endif
  auto c=relay_map.capability(provision.identity,boot_id,relay_challenge,relay_pa);
#ifdef R2_TZ_WIRE
  c.tz=r2_tz_current(&coarse_tz,now);
  const auto previous=r2_tz_get(relay_cap+196);
  if(relay_cap_at&&!G1TimeZoneOrder::same(previous,c.tz)){
    if(relay_challenge>=UINT64_MAX-1){fault=true;return false;}
    c.next_challenge=++relay_challenge; // Reuse the existing monotonic admission token.
  }
#endif
  // Only the serialized host owner stages discovery; the SDK receives an mbuf copy.
  static uint8_t wire[23+RC_DYNAMIC_CAPABILITY_BYTES+14]={2,1,6,17,7};
  std::memcpy(wire+5,rc_service.value,16);wire[21]=RC_DYNAMIC_CAPABILITY_BYTES+1;wire[22]=255;
  if(rc7_control_encode(relay_cap,&c,&provision.group)||rc7_capability_encode(wire+23,&c,&provision.group)){fault=true;return false;}
  // Like T096, append the MAC context for this RQ7 in the same SID13 report.
  constexpr uint8_t m1[]={13,255,255,255,'M','1'};
  auto* mesh=wire+23+RC_DYNAMIC_CAPABILITY_BYTES;
  std::memcpy(mesh,m1,sizeof m1);
  r2_group_put(mesh+sizeof m1,provision.group.id,8);
  relay_cap_path=c.path;auto* mb=ble_hs_mbuf_from_flat(wire,sizeof wire);
#if defined(PTOB_N30) && defined(PTOB_G1_CAP_RECOVERY)
  const int cap_result=mb?ble_gap_ext_adv_set_data(1,mb):BLE_HS_ENOMEM;
  if(!n30_cap_data_complete(cap_result,micros(),61)||relay_cap_blocked())return false;
#else
  if(!mb){fault=true;return false;}
  int cap_result=ble_gap_ext_adv_set_data(1,mb);
#if defined(PTOB_N30) || defined(PTOB_G1_CAP_RECOVERY)
  const auto completed=micros();
#ifdef PTOB_G1_CAP_RECOVERY
  // set_data can yield beyond the original recovery deadline. Check before
  // a successful result clears the retry episode and permits publication.
  if(!cap_result&&capacity_retry.expired(completed))cap_result=0x207;
#endif
  if(capacity_retry.defer(cap_result,completed)){note(cap_result,R2Api::AdvData);inc(setup_retries);return false;}
#ifdef PTOB_G1_CAP_RECOVERY
  // set_data/configure may yield to a quarantined CONNECT. Defer known
  // capacity recovery without restarting its original500ms budget; retain
  // other SDK errors even when an owner arrived during the call.
  if((!cap_result||cap_result==0x207)&&relay_cap_blocked())return false;
  if(cap_result==0x207&&!relay_advertising&&capacity_retry.recreate(micros())){
    // No CAP/ACL owner is active here. Recreate handle1 only; never stop or
    // reconfigure the upstream PA receiver or downstream periodic handle0.
    note(cap_result,R2Api::AdvData);inc(setup_retries);
    if(relay_api(ble_gap_ext_adv_remove(1),R2Api::AdvRemove))capacity_retry.removed();
    return false;
  }
#endif
  if(cap_result){error(cap_result,R2Api::AdvData,61);return false;}
#else
  if(!relay_api(cap_result,R2Api::AdvData))return false;
#endif
#endif
  relay_cap_at=now;relay_cap_dirty=false;return true;
}
bool relay_configure(){
  // Match T096 RC discovery: GAP units are625us, independent of the
  // periodic train's1.25ms units and existing parent-relative RF phase.
  ble_gap_ext_adv_params a{};a.own_addr_type=BLE_OWN_ADDR_RANDOM;a.itvl_min=a.itvl_max=160; //100ms request
  static_assert(Rc7TxReference::Ble1MPhy==BLE_HCI_LE_PHY_1M,"Relay endpoint requires1M");
  a.primary_phy=a.secondary_phy=Rc7TxReference::Ble1MPhy;a.sid=12;a.tx_power=0;
#ifdef PTOB_G1_RC9_SERVER
  if(relay_profile==9)a.sid=14;
#endif
  ble_gap_periodic_adv_params p{};p.itvl_min=p.itvl_max=50;
  int8_t power=127;if(!relay_api(ble_gap_ext_adv_configure(0,&a,&power,relay_gap,nullptr),R2Api::AdvConfigure))return false;
  relay_configured=true;
  if(!relay_api(ble_gap_periodic_adv_configure(0,&p),R2Api::AdvConfigure))return false;
  const bool cap=relay_cap_configure();
#ifdef PTOB_G1_CAP_RECOVERY
  if(cap)relay_cap_retry.reset(); // A fresh controller owner gets a fresh budget.
#endif
  return cap;
}
bool relay_response(rc7_control& response,const rc7_control& request,uint64_t now20,
                    bool permit_ready=true){
  if(!relay_map.response(response,request,relay_challenge,now20))return false;
  const bool deep=response.path.depth>RC7_LEGACY_DEPTH||
    relay_session.issued_path.depth>RC7_LEGACY_DEPTH;
  if(!permit_ready||!relay_admission_locked||!relay_pa||
     (deep&&!rc7_path_same(&response.path,&relay_session.issued_path))){
    response.ready=false;response.path={};response.publication_floor=0;
    response.root_lo_ns=response.root_hi_ns=response.source_expires_ns=0;
  }
  return true;
}
bool relay_send_response(rc7_control& response,unsigned at,uint64_t now){
#ifdef R2_TZ_WIRE
  response.tz=r2_tz_current(&coarse_tz,now);
#else
  (void)now;
#endif
  uint8_t reply[RC_DYNAMIC_CONTROL_BYTES];
  if(rc7_control_encode(reply,&response,&provision.group))return false;
  std::memcpy(relay_session.reply,reply,sizeof reply);
  relay_session.replied=true;
#ifdef PTOB_N30
  relay_session.timed_reply=response.ready;
#endif
#if defined(PTOB_W12_BLE_RECOVERY) && defined(PTOB_W12_LORA_RX)
  relay_session.ready=response.ready;
#endif
#ifdef PTOB_W12_PORTRAIT
  relay_session.ready_child=response.ready?at:255;
#else
  (void)at;
#endif
  return true;
}
#if defined(PTOB_W12_BLE_RECOVERY) && defined(PTOB_W12_LORA_RX)
enum class RelayReplyTrace:uint8_t {Request=1, Ready, Pending, Refused};
void relay_reply_trace(RelayReplyTrace stage,const rc7_control& request,uint64_t now,
                       uint64_t now20,uint8_t refusal=0){
  if(!log_status().capture_active)return;
  Report row{};row.kind=26;row.callback_us=now;row.handle=relay_session.handle;
  row.cycle=relay_session.generation;row.actual_length=row.length=48;
  row.bytes[0]=1;row.bytes[1]=uint8_t(stage);row.bytes[2]=refusal;
  row.bytes[3]=relay_map.path.depth;
  r2_group_put(row.bytes+4,relay_flags(now20),4);
  r2_group_put(row.bytes+8,request.sender,8);
  r2_group_put(row.bytes+16,request.sequence,4);
  r2_group_put(row.bytes+20,relay_map.publication,4);
  r2_group_put(row.bytes+24,relay_session.until,8);
  r2_group_put(row.bytes+32,now20,8);
  r2_group_put(row.bytes+40,relay_map.original20,8);
  transport_record(row);
}
bool relay_finish_deferred(uint64_t now,uint64_t now20){
  const auto at=relay_session.request_child;
  if(at>=8)return false;
  const auto& request=relay_session.request;
  const auto& demand=relay_children[at].demand;
  rc7_control response{};
  if(!rc5_demand_live(&demand,now)||demand.peer_boot!=request.sender_boot||
     (!rc7_path_empty(&request.path)&&!rc7_path_same(&request.path,&relay_map.path))||
     !relay_response(response,request,now20,now<relay_session.request_until)){
    relay_reply_trace(RelayReplyTrace::Refused,request,now,now20,3);
    inc(relay_refused);relay_terminate(now);return true;
  }
  if(!response.ready&&now<relay_session.request_until)return true;
  if(relay_send_response(response,at,now)){
    relay_reply_trace(response.ready?RelayReplyTrace::Ready:RelayReplyTrace::Pending,
                      request,now,now20);
    relay_session.request_child=255;
  }else{
    relay_reply_trace(RelayReplyTrace::Refused,request,now,now20,4);
    inc(relay_refused);relay_terminate(now);
  }
  return true;
}
#endif
void relay_requests(uint64_t now,uint64_t now20){
#ifdef PTOB_N30
  // On an established relay train beyond RC1, the incoming ACL can land between eligible
  // corrections. Give the queued request the remainder of this same ACL,
  // reserving time for a PENDING response if a fresh correction never arrives.
  // A cold request still establishes demand immediately to start the train.
  constexpr uint64_t reply_reserve_us=150000;
  if(relay_pa&&relay_map.path.depth>=2&&rc7_path_same(&relay_session.issued_path,&relay_map.path)&&
     relay_session.until>now&&relay_session.until-now>reply_reserve_us&&
     (!relay_admission_locked||!relay_map.ready(now20)))return;
#elif defined(PTOB_W12_BLE_RECOVERY) && defined(PTOB_W12_LORA_RX)
  if(relay_finish_deferred(now,now20))return;
#elif defined(PTOB_W12_BLE_RECOVERY)
  // Cold writes establish demand immediately. For a running train, give a
  // queued write up to four frames to encounter an eligible correction,
  // including across source expiry. Reserve time to return PENDING on the
  // original ACL if fresh time never arrives.
  if(relay_pa&&relay_writes.count&&relay_session.until>now&&relay_session.until-now>150000&&
     !rc7_path_empty(&relay_session.issued_path)&&
     rc7_path_same(&relay_session.issued_path,&relay_map.path)&&
     (relay_parent_locked(now)||relay_session_retained(now))&&
     !relay_map.ready(now20)){
    const auto& queued=relay_writes.records[relay_writes.tail];
    if(queued.handle==relay_session.handle&&queued.generation==relay_session.generation&&
       now>=queued.at&&now-queued.at<250000)return;
  }
#endif
  RelayWrite row{};for(unsigned n=0;n<2&&relay_writes.pop(row);n++){
    now=micros();
    if(!clock_reference_read(&now20)){fault=true;return;}
    if(row.handle!=relay_session.handle||row.generation!=relay_session.generation||relay_session.replied||
      relay_session.terminating||now<row.at||now>=relay_session.until){inc(relay_refused);continue;}
    rc7_control request{};
#ifdef R2_TZ_WIRE
    const auto decoded=rc7_control_decode_scoped_tz(&request,row.wire,RC_DYNAMIC_CONTROL_BYTES,&relay_session.issued_path,&provision.group);
#else
    const auto decoded=rc7_control_decode(&request,row.wire,RC_DYNAMIC_CONTROL_BYTES,&provision.group);
#endif
    if(decoded||request.type!=RC7_REQUEST||
      request.target!=provision.identity||request.target_boot!=boot_id||request.challenge!=relay_session.challenge||
      !rc7_path_same(&request.path,&relay_session.issued_path)){
#if defined(PTOB_W12_BLE_RECOVERY) && defined(PTOB_W12_LORA_RX)
      relay_reply_trace(RelayReplyTrace::Refused,{},now,now20,1);
#endif
      inc(relay_refused);relay_terminate(now);continue;
    }
    unsigned at=8;for(unsigned i=0;i<8;i++)if(relay_children[i].id==request.sender){at=i;break;}
    if(at==8)for(unsigned i=0;i<8;i++)if(!relay_children[i].id||!rc5_demand_live(&relay_children[i].demand,now)){at=i;break;}
    if(at==8){inc(relay_refused);relay_terminate(now);continue;}
    auto child=relay_children[at];if(child.id!=request.sender)child={};child.id=request.sender;
#ifdef PTOB_W12_PORTRAIT
    if(child.demand.peer_boot!=request.sender_boot)child.shown_grant_until=0;
#endif
    if(!rc5_demand_begin(&child.demand,boot_id,request.sender_boot,request.challenge,now)||
      !rc5_demand_accept(&child.demand,boot_id,request.sender_boot,request.challenge,request.sequence,request.lease_us,now)){
      inc(relay_refused);relay_terminate(now);continue;}
#ifdef PTOB_W12_PORTRAIT
    mark_lamp(PacketLamp::JoinRx,now);
#endif
#if defined(PTOB_W12_BLE_RECOVERY) && defined(PTOB_W12_LORA_RX)
    // First authenticate and start child demand. CAP stays readable during
    // the wait, so even an idle train can deliver READY on this same ACL.
    relay_children[at]=child;
    relay_session.request=request;
    relay_session.request_child=uint8_t(at);
    // The receiver widens the replay interval by the full request RTT.
    // Leave room inside its 1.2 s bound for ATT scheduling in both directions.
    constexpr uint64_t request_wait_us=900000, reply_reserve_us=200000;
    relay_session.request_until=relay_session.until-now<=reply_reserve_us ? now :
      std::min(relay_session.until-reply_reserve_us,row.at+request_wait_us);
    inc(relay_admissions);
    relay_reply_trace(RelayReplyTrace::Request,request,now,now20);
#else
    rc7_control response{};
    if(!relay_response(response,request,now20)||!relay_send_response(response,at,now)){
      inc(relay_refused);relay_terminate(now);continue;
    }
    relay_children[at]=child;
    inc(relay_admissions);
#endif

    if(request.operation&&!relay_slots.scanning&&now>=relay_slots.retry_at&&
       (!relay_slots.changed_at||now-relay_slots.changed_at>=RC_SLOT_COOLDOWN_US))relay_rescan_pending=true;
#if defined(PTOB_W12_BLE_RECOVERY) && defined(PTOB_W12_LORA_RX)
    (void)relay_finish_deferred(now,now20);
    return;
#endif
  }
}
#if defined(PTOB_W12_LORA_RX) || defined(PTOB_N30)
bool relay_acquisition_current(uint64_t now){
  return relay_map.valid&&joined_peer&&sync_identity==joined_peer&&synced&&
    !sync_terminating&&!sync_cleanup_queued&&!sync_cleanup_requested&&anchor_valid(now);
}
#endif
void relay_slot_poll(uint64_t now,bool upstream_due){
#if defined(PTOB_W12_LORA_RX) || defined(PTOB_N30)
  // Passive placement follows the acquired train and its replay context.
  // Timing permission and child demand have separate lifetimes.
  if(relay_slots.scanning&&!relay_acquisition_current(now)){
    rc_slots_rollback(&relay_slots,now);
    return;
  }
#endif
  if(!relay_map.valid||relay_session.handle!=None||peer.handle!=None||peer.connecting||upstream_due){
    rc_slots_listen(&relay_slots,now,false);
    if(relay_slots.scanning&&now>=relay_slots.scan_limit)rc_slots_rollback(&relay_slots,now);
    return;
  }
  const auto& path=relay_map.path;const auto own=path.node[path.depth].slot;
  const auto parent=path.node[path.depth-1].slot;
  const bool selected=relay_retained_slot==own;
  uint64_t now20=0;if(!clock_reference_read(&now20)){fault=true;return;}
  if(!relay_slots.scanning){
    if(!selected&&(relay_slots.slot!=own||relay_slots.parent_slot!=parent))
      rc_slots_init(&relay_slots,own,parent);
    relay_slots.parent_slot=parent;
    relay_slots.preferred_max_slot=rc_slots_publish_max(path.depth);
    relay_slots.cyclic=path.depth>RC7_LEGACY_DEPTH;
  }
  if(selected&&!relay_startup_checked&&!relay_slots.scanning&&relay_pa&&relay_map.ready(now20)&&
     rc_slots_begin_startup_check(&relay_slots,now,relay_slot_random()))relay_startup_checked=true;
  if(!relay_slots.scanning&&(!selected||relay_rescan_pending)&&relay_demand_live(now)){
    if(rc_slots_begin(&relay_slots,now,selected,relay_slot_random()))relay_rescan_pending=false;
  }
  if(!relay_slots.scanning)return;
  // A scanner retry deadline is never renewed to satisfy a placement scan.
  if(!scan&&scan_retry_until&&now>=scan_retry_until){
    rc_slots_rollback(&relay_slots,now);scan_retry_at=scan_retry_until=0;return;
  }
  if(!scan&&!sync_pending)start_scan();
  rc_slots_listen(&relay_slots,micros(),scan&&!sync_pending);
  if(!rc_slots_finish(&relay_slots,micros(),relay_slot_random()))return;
  stop_scan();
  if(!relay_slots.available)return;
  if(relay_slots.moving){
    relay_stop_pa();if(fault)return;
    if(!relay_map.select_slot(relay_slots.target)){fault=true;return;}
    relay_start20=0;relay_data_dirty=false;relay_cap_dirty=true;
  }
  relay_retained_slot=relay_slots.target;rc_slots_commit(&relay_slots,micros());
}
void relay_timing_withdrawn(){
  relay_data_dirty=true;
#if !defined(PTOB_N30_DEFERRED_FOLLOWUPS) && \
    !(defined(PTOB_W12_BLE_RECOVERY) && defined(PTOB_W12_LORA_RX))
  relay_cap_dirty=true;
#endif
  // N30 CAP carries path, PA status, challenge and TZ. Their owners mark CAP
  // dirty separately. Withdrawing a correction changes only the PA payload.
}
bool relay_poll_withdraw(uint64_t tick){
#ifdef PTOB_RC7_CAUSAL_BANKS
  const auto now=micros();
  const bool retained=relay_pa&&relay_hold.can_retain(now)&&relay_acquisition_current(now);
  return relay_map.withdraw_on_poll(tick,relay_parent_locked(now),retained);
#else
  (void)tick;return relay_map.withdraw_time();
#endif
}
bool relay_check_lock(){
  uint64_t now20=0;const bool counter=clock_reference_read(&now20);
  if(!counter)fault=true;
  const auto now=micros();
  const bool parent_locked=counter&&!fault&&relay_parent_locked(now);
  const bool timing=parent_locked&&relay_map.live(now20);
#if defined(PTOB_W12_LORA_RX) || defined(PTOB_N30)
  // Keep the existing train and child deadlines through a short timing gap
  // on the same upstream acquisition. Fresh admissions still need lock.
  const bool retain=counter&&!fault&&relay_hold.update(now,timing,relay_map.path,
    parent_locked||relay_acquisition_current(now),relay_map.original20);
  relay_admission_locked=parent_locked&&retain;
#else
  relay_admission_locked=counter&&!fault&&relay_map.valid&&relay_hold.update(now,timing,relay_map.path);
  const bool retain=relay_admission_locked;
#endif
  // Withdraw corrections immediately. The ownership hold is scoped to the
  // same authenticated train and retains the child demands only while armed.
  // A fresh accepted parent original is required before timing can resume.
#ifdef PTOB_RC7_CAUSAL_BANKS
  const bool retain_identity=retain&&relay_pa&&relay_acquisition_current(now);
#else
  constexpr bool retain_identity=false;
#endif
  if(!timing&&relay_map.withdraw_on_poll(now20,parent_locked,retain_identity))relay_timing_withdrawn();
  if(!relay_admission_locked)relay_pause_cap();
  if(!retain){
    // Loss beyond the original hold deadline retires downstream owners;
    // parent reception and its fitter survive.
    relay_idle_publication(micros());
    // A deliberate slot move fences only the downstream map until the next
    // parent original. It must not erase demand while that parent stays locked.
    if(!parent_locked||relay_map.valid)for(auto& child:relay_children)child={};
#if !defined(PTOB_W12_LORA_RX) && !defined(PTOB_N30)
    if(!parent_locked&&relay_slots.scanning)rc_slots_rollback(&relay_slots,micros());
#endif
  }
  if(!relay_admission_locked&&!relay_session_retained(now)){
    relay_terminate(micros());
    RelayWrite discard{};while(relay_writes.pop(discard)){}
  }
  return retain&&!fault;
}
#include "rc9_server_native.inc"
void relay_poll(uint64_t now,bool upstream_due,bool admitting){
  if(!relay_server_enabled()){
    // Still retire delayed connections. relay_close would stop shared GM TX.
    relay_quarantine_poll(now);
    return;
  }
  if(final_notice.deadline && relay_notice_poll(now))return;
  const bool actual_upstream=admitting||peer.connecting||peer.handle!=None;
  if(!full_listening()||closing||fault){if(relay_owned())relay_close(now);return;}
#ifdef PTOB_RC9
  if(rc9_bound()&&!rc9_server_selected(now)){if(relay_owned())relay_close(now);return;}
#endif
#ifdef PTOB_G1_RC9_SERVER
  if(relay_stopping){
   // A controller disconnect can complete after the original stop call.
   // Keep driving that same drain until the remaining advertisers retire.
   if(relay_owned())relay_close(now);
   if(fault||relay_owned())return;
   relay_stopping=false;relay_stop_deadline=0;relay_cap_dirty=true;
  }
  const uint8_t desired=rc9_server_selected(now)?9:7;
  if(relay_profile!=desired){
   if(relay_owned()){relay_close(now);if(fault||relay_owned())return;}
   relay_stopping=false;relay_stop_deadline=0;relay_profile=desired;
   relay_map.fence();relay_hold.clear();relay_cap_dirty=relay_data_dirty=true;
  }
  if(relay_profile==9){
   // A missing upstream clock is not an actual admission owner. Otherwise
   // speculative due=true starves CAP throughout the very RC8 fallback that
   // must advertise RC9. connect() yields CAP explicitly before its real ACL.
   if(actual_upstream)relay_pause_cap();
   rc9_server_poll(now,actual_upstream);return;
  }
#endif
  relay_quarantine_poll(now);
  if(fault)return;
  if(relay_stopping){if(relay_owned())return;relay_stopping=false;relay_stop_deadline=0;relay_cap_dirty=true;}
  if(!relay_configured&&!relay_configure())return;
  uint64_t now20=0;if(!clock_reference_read(&now20)){fault=true;return;}
  relay_check_lock();
  // Keep the authenticated context separate from advertising eligibility.
  // A timing gap can retain its path while all downstream radio is stopped.
  if((relay_pa||relay_discovery)&&!relay_map.valid)relay_stop_pa();
  if(relay_map.valid&&!relay_map.live(now20)&&relay_poll_withdraw(now20))relay_timing_withdrawn();
#if !defined(PTOB_TWATCH) && (defined(PTOB_N30) || defined(PTOB_W12_BLE_RECOVERY))
  // Renewal can be due while the selected parent's locator is missing.
  // Keep downstream CAP and any accepted ACL available until connect()
  // explicitly yields them for a real upstream attempt.
  const bool yield_session=actual_upstream;
#else
  const bool yield_session=upstream_due;
#endif
  const bool yield_cap=yield_session||actual_upstream;
  if(relay_session.handle!=None){
    if(now>=relay_session.until||yield_session)relay_terminate(now);
    if(relay_session.terminating&&now>=relay_session.drain)fault=true;
    if(!relay_session.terminating&&(relay_admission_locked||relay_session_retained(now)))
      relay_requests(now,now20);
  }
  // A locked parent permits RQ7 discovery without child demand, avoiding a
  // demand/PA readiness cycle. Only an authenticated child lease starts SID12.
  relay_publication_demand();
  if(fault)return;
  if(yield_cap)relay_pause_cap();
  if(relay_admission_locked
#if defined(PTOB_W12_LORA_RX) || defined(PTOB_N30)
     ||relay_slots.scanning
#endif
  )relay_slot_poll(micros(),upstream_due);
  if(fault)return;
  if(synced&&!upstream_due&&!relay_slots.scanning)stop_scan();
  if(relay_admission_locked&&relay_acl_available()&&peer.handle==None&&!peer.connecting){
#ifdef R2_TZ_WIRE
    // Refresh coarse metadata on lease transitions, independently of fit changes.
    const auto tz=r2_tz_current(&coarse_tz,now);
    const auto previous=r2_tz_get(relay_cap+196);
    if(tz.id!=previous.id||tz.offset_min!=previous.offset_min)relay_cap_dirty=true;
#endif
    if(relay_cap_dirty&&!relay_cap_update(now))return;
    if(!clock_reference_read(&now20)){fault=true;return;}
    if(!relay_check_lock())return;
#ifdef PTOB_G1_CAP_RECOVERY
    if(relay_cap_blocked())return;
#endif
    if(relay_admission_locked&&!yield_cap&&!relay_advertising&&
       relay_api(ble_gap_ext_adv_start(1,0,0),R2Api::AdvStart))relay_advertising=true;
  }
  periodic_tx::EstimateRecord capture{};
  for(unsigned i=0;i<periodic_tx::Capacity&&periodic_tx::pop_estimated(capture);i++){
    // Public controller calls above and the pop's clock brackets may yield.
    // Validate causality against a fresh time, never the pre-call snapshot.
    if(!clock_reference_read(&now20)){fault=true;relay_fence();relay_stop_pa();return;}
#if defined(PTOB_N30) && !defined(PTOB_TWATCH)
#ifdef PTOB_N30_CARRIER_TX
    trace_selected_carrier(capture);
#endif
    if(capture.stage==3){
      uint8_t mapped=0;
      uint64_t low=UINT64_MAX,high=0;
      for(unsigned i=0;i<4;i++){
        const auto tick=capture.projections20[i];
        if(tick){mapped|=uint8_t(1u<<i);low=std::min(low,tick);high=std::max(high,tick);}
      }
      inc(mapped==15?tx_projection_spread:tx_projection_missing);
      tx_projection_masks=capture.bracket_mask|(uint32_t(capture.wide_bracket_mask)<<4)|(uint32_t(mapped)<<8);
      tx_projection_range20=mapped?uint32_t(std::min<uint64_t>(high-low,UINT32_MAX)):0;
    }
#endif
    if(capture.estimated&&capture.uncertainty_ns==UINT32_MAX&&relay_map.selected(capture.observed.selected.data,
      capture.observed.selected.event,capture.channel,capture.tick20,now20,provision.group,
      Rc7TxReference::Ble1MPhy,*std::min_element(capture.projections20,capture.projections20+4))){
#ifdef PTOB_W12_RC1_SKIP_ONE
      const auto* snapshot=relay_map.selected_snapshot();
      if(relay_map.selected_after_age_gap())inc(selected_after_age_gap);
      else if(snapshot&&!snapshot->map.tick&&relay_map.selected_newer())inc(reacquired_standby);
#endif
      inc(relay_selected);relay_last_channel=capture.channel;relay_data_dirty=true;
#ifdef PTOB_W12_PORTRAIT
 // Count byte of the RC7 packet just validated by selected().
 timing_lamps(true,capture.observed.selected.data[7]!=0,micros());
#endif

#if defined(PTOB_N30) && !defined(PTOB_TWATCH)
      relay_tx_recovery.corrected();
#endif
#if !defined(PTOB_N30_CARRIER_TX) && !defined(PTOB_N30_CARRIER_RX)
      relay_tx_observation(capture,now20);
#endif
    }else{inc(relay_estimate_refused);relay_selection_reason=capture.estimated?uint8_t(relay_map.selected_reason()):254;
#if defined(PTOB_N30) && !defined(PTOB_TWATCH)
      using Reason=Rc7RelayEstimate::SelectionReason;
      constexpr unsigned first_selection=5,first_source=17;
      static_assert(first_selection+unsigned(Reason::WithdrawnPublication)-1==first_source);
      static_assert(first_source+unsigned(Rc7RelayEstimate::SourceBlock::Count)==R2Status::TxRefusalCount);
      unsigned bucket=4; // Unknown stage or non-sentinel uncertainty.
      if(!capture.estimated && capture.stage>=1 && capture.stage<=4)bucket=capture.stage-1;
      else if(capture.estimated && capture.uncertainty_ns==UINT32_MAX){
        const auto reason=relay_map.selected_reason();
        if(reason==Reason::CurrentSource)bucket=first_source+unsigned(relay_map.source_block(now20));
        else if(reason>=Reason::Time && reason<=Reason::WithdrawnPublication)
          bucket=first_selection+unsigned(reason)-unsigned(Reason::Time);
      }
      inc(tx_refusals[bucket]);
#endif
#ifdef PTOB_RC7_DEFERRED_FOLLOWUPS
        if(capture.estimated && capture.uncertainty_ns==UINT32_MAX && relay_parent_locked(micros())){
#ifdef PTOB_N30_DEFERRED_FOLLOWUPS
          if(capture.observed.selected.flags==1)
            relay_map.observed_standby(capture.observed.selected.data,capture.tick20,now20);
#endif
          const auto bounds=std::minmax_element(capture.projections20,capture.projections20+4);
          const auto before=relay_map.deferred_count();
          relay_map.remember_declined(capture.observed.selected.data,capture.observed.selected.event,
              capture.channel,*bounds.first,capture.tick20,*bounds.second,now20,provision.group);
          if(relay_map.deferred_count()!=before)relay_data_dirty=true;
        }
#endif
#ifdef PTOB_W12_RC1_SKIP_ONE
      if(capture.estimated){
        using Why=Rc7RelayEstimate::SelectionReason;
        switch(relay_map.selected_reason()){
          case Why::MissingSnapshot:inc(missing_snapshot);break;
          case Why::StandbyPublication:inc(standby_selected);break;
          case Why::QueueExpired:inc(expired_upload);break;
          case Why::WithdrawnPublication:inc(withdrawn_selected);break;
          default:break;
        }
      }
#endif
      relay_estimate_diagnostic={capture.tick20,capture.observed.before20,capture.anchor.before,capture.anchor.after,
        relay_map.map.tick,relay_map.original20,capture.observed.kind,capture.anchor.half_slots,capture.anchor.half_us,
        capture.stage,capture.observed.selected.reason};}
  }
  if(periodic_tx::status().fault){fault=true;relay_fence();relay_stop_pa();return;}
  if(now>=relay_trace_at){
    relay_trace_at=now+1000000;const auto logging=log_status();
    if(logging.capture_active&&logging.capture_id!=relay_trace_capture){relay_trace_capture=logging.capture_id;relay_trace_remaining=60;}
    if(relay_trace_remaining){--relay_trace_remaining;Report row{};row.kind=20;row.callback_us=now;
    row.actual_length=row.length=173;row.bytes[0]=4;row.bytes[1]=relay_last_channel;
    const uint32_t values[]={relay_flags(now20),relay_map.publication,relay_admissions,relay_refused,relay_selected,relay_estimate_refused};
    for(unsigned i=0;i<6;i++)for(unsigned j=0;j<4;j++)row.bytes[2+4*i+j]=uint8_t(values[i]>>(8*j));
    row.bytes[26]=relay_selection_reason;
    const auto& d=relay_estimate_diagnostic;row.bytes[27]=d.stage;row.bytes[28]=d.selected_reason;
    const uint64_t times[]={d.tick,d.before,d.anchor_before,d.anchor_after,d.map_tick,d.original};
    for(unsigned i=0;i<6;i++)for(unsigned j=0;j<8;j++)row.bytes[29+8*i+j]=uint8_t(times[i]>>(8*j));
    const uint32_t fields[]={d.cookie,d.half_slots,d.half_us,periodic_tx::status().fault,
      corrected_clock.accepted(),corrected_clock.refused(),corrected_clock.rate_pairs(),corrected_clock.discontinuities()};
    for(unsigned i=0;i<8;i++)for(unsigned j=0;j<4;j++)row.bytes[77+4*i+j]=uint8_t(fields[i]>>(8*j));
    const auto& q=relay_queue_diagnostic;
    const uint32_t queues[]={q.inputs,q.input_refused,q.attempts,q.busy,q.queued,q.last_us,q.max_us,
      q.max_busy_us,q.prepared,q.current,rc_client.receiver.clock.accepted,
      rc_client.receiver.clock.rejected,rc_client.receiver.clock.evicted};
    for(unsigned i=0;i<13;i++)for(unsigned j=0;j<4;j++)row.bytes[109+4*i+j]=uint8_t(queues[i]>>(8*j));
    for(unsigned j=0;j<8;j++)row.bytes[161+j]=uint8_t(relay_map.original20>>(8*j));
    for(unsigned j=0;j<4;j++)row.bytes[169+j]=uint8_t(q.packet_refused>>(8*j));
#ifdef PTOB_W12_RC1_SKIP_ONE
    static_assert(sizeof row.bytes>=191);
    row.actual_length=row.length=191;row.bytes[0]=7;row.bytes[173]=requested_sync_skip;
    row.bytes[190]=uint8_t(reacquired_standby);
    row.bytes[1]=uint8_t(selected_after_age_gap);
    const uint32_t refusals[]={missing_snapshot,standby_selected,expired_upload,withdrawn_selected};
    for(unsigned i=0;i<4;++i)for(unsigned j=0;j<4;++j)row.bytes[174+4*i+j]=uint8_t(refusals[i]>>(8*j));
#endif
#ifdef PTOB_W12_RC2_DEFERRED_FOLLOWUPS
    Report extra{};extra.kind=25;extra.callback_us=now;
    extra.actual_length=extra.length=45;extra.bytes[0]=2;
    const auto& sample=relay_map.deferred_sample();
    const uint64_t values64[]={boot_id,relay_map.origin.boot,sample.tx_ns};
    for(unsigned i=0;i<3;++i)for(unsigned j=0;j<8;++j)extra.bytes[5+8*i+j]=uint8_t(values64[i]>>(8*j));
    const uint32_t values32[]={relay_map.origin.epoch,sample.generation,sample.publication};
    for(unsigned i=0;i<3;++i)for(unsigned j=0;j<4;++j)extra.bytes[29+4*i+j]=uint8_t(values32[i]>>(8*j));
    extra.bytes[41]=uint8_t(sample.event);extra.bytes[42]=uint8_t(sample.event>>8);
    extra.bytes[43]=sample.channel;extra.bytes[44]=uint8_t(relay_map.ready(now20));
    for(unsigned j=0;j<4;++j)extra.bytes[j+1]=uint8_t(relay_map.deferred_count()>>(8*j));
    transport_record(extra);
#endif
    transport_record(row);
    }
  }
  if(!clock_reference_read(&now20)){fault=true;relay_fence();relay_stop_pa();return;}
  if(relay_map.valid&&!relay_map.live(now20)&&relay_poll_withdraw(now20))relay_timing_withdrawn();
  if(!relay_check_lock())return;
  // SDK calls and capture draining above may yield across the final lease.
  // Recheck before every start/data queue; expired demand cannot publish.
  if(!relay_publication_demand())return;
#if defined(PTOB_N30) && !defined(PTOB_TWATCH)
  if(micros()<relay_publication_retry_at)return;
  const bool tx_stalled=relay_tx_recovery.stalled(now20,relay_map.original20,
    relay_pa&&relay_map.path.depth==2&&relay_acquisition_current(micros()));
  if(tx_stalled&&relay_admission_locked&&relay_map.live(now20)&&
     relay_session.handle==None&&peer.handle==None&&!peer.connecting&&!relay_slots.scanning){
    // Retire just the downstream PA owner. Restart at the existing slot,
    // against a recent parent capture, with a fresh train and publication.
    relay_tx_recovery.restarted(now20);relay_idle_publication(micros());return;
  }
#endif
  if(!relay_pa){
    if(relay_slots.scanning||!relay_map.valid||relay_retained_slot!=relay_map.path.node[relay_map.path.depth].slot)return;
    if(!relay_map.live(now20))return;
    if(!relay_start20&&!relay_map.phase.request(relay_map.path.node[relay_map.path.depth].slot,now20,boot_id,true,relay_start20))return;
    // Intent-only placement at the accepted ORIGINAL parent RX + later slot.
    // The public SDK start/scheduler latency is UNKNOWN and stays unqualified.
    if(now20<relay_start20)return;
    uint8_t packet[190];
#if !defined(PTOB_TWATCH) && (defined(PTOB_N30) || defined(PTOB_W12_BLE_RECOVERY))
    // start_estimated resets the payload pool and installs its first packet in bank zero.
    Rc7RelayEstimate::PreparedPublication initial{};
    if(!relay_map.prepare_packet(packet,initial,now20,provision.group)||
       !relay_map.commit_packet(initial,now20,0))return;
#else
    if(!relay_map.packet(packet,now20,provision.group))return;
#endif
    auto* mb=ble_hs_mbuf_from_flat(packet,190);if(!mb){fault=true;return;}
    if(!relay_publication_data_accepted(ble_gap_periodic_adv_set_data(0,mb),65))return;
    if(!relay_check_lock()||!relay_publication_demand()||!relay_map.live(now20))return;
    if(!periodic_tx::start_estimated(packet,190)){fault=true;return;}
    if(!relay_check_lock()||!relay_publication_demand())return;
    if(!relay_map.live(now20)){relay_stop_pa();return;}
    if(!relay_api(ble_gap_periodic_adv_start(0),R2Api::AdvStart))return;
    relay_pa=true;
    if(!relay_check_lock()||!relay_publication_demand())return;
    // Advertiser0 provides SyncInfo; advertiser1 owns transient RC admission.
    static const uint8_t marker[3]={2,1,6};auto* discovery=ble_hs_mbuf_from_flat(marker,sizeof marker);
    if(!discovery){fault=true;return;}
    if(!relay_publication_data_accepted(ble_gap_ext_adv_set_data(0,discovery),66)||!relay_check_lock()||
       !relay_api(ble_gap_ext_adv_start(0,0,0),R2Api::AdvStart))return;
    relay_discovery=true;relay_data_dirty=!relay_map.live(now20);relay_cap_dirty=true;
    relay_publication_demand();
  }else if(relay_data_dirty
#ifdef PTOB_N30_DEFERRED_FOLLOWUPS
           || relay_map.standby_refresh_due(now20)
#endif
           ){
#if (defined(PTOB_W12_BLE_RECOVERY) && !defined(PTOB_N30)) || (defined(PTOB_N30) && !defined(PTOB_TWATCH))
    if(relay_map.awaiting_parent_update(now20))return;
#endif
    // Reserve a frozen expected payload before the yielding SDK data update.
    // BUSY retains the request; no unfrozen payload is queued to the controller.
    Rc7RelayEstimate::PreparedPublication prepared{};uint8_t packet[190];
    auto& q=relay_queue_diagnostic;inc(q.attempts);
    // A distinct publication cannot replace the outstanding expected bank
    // until the controller selects it. Avoid authenticating identical retry
    // work on every owner poll. Reservation still checks ownership after encode.
    const auto banks=periodic_tx::estimate_queue();
    const bool waiting=banks.prepared&&banks.prepared!=banks.current;
    if(!waiting&&!relay_map.prepare_packet(packet,prepared,now20,provision.group)){
      inc(q.packet_refused);return;
    }
    if(waiting||!periodic_tx::prepare_estimated_payload(packet,190)){
      inc(q.busy);const auto busy_now=micros();if(!q.busy_since)q.busy_since=busy_now;
      if(busy_now>=q.busy_since){const auto elapsed=busy_now-q.busy_since;
        if(elapsed>q.max_busy_us){q.max_busy_us=uint32_t(std::min<uint64_t>(elapsed,UINT32_MAX));
          const auto banks=periodic_tx::estimate_queue();q.prepared=banks.prepared;q.current=banks.current;}}
      return;
    }
    q.busy_since=0;
    auto* mb=ble_hs_mbuf_from_flat(packet,190);if(!mb){fault=true;return;}
    const auto queue_begin=micros();
    if(!relay_publication_data_accepted(ble_gap_periodic_adv_set_data(0,mb),67))return;
    const auto queue_end=micros();inc(q.queued);
    q.last_us=queue_end>=queue_begin?uint32_t(std::min<uint64_t>(queue_end-queue_begin,UINT32_MAX)):UINT32_MAX;
    q.max_us=std::max(q.max_us,q.last_us);
    uint64_t committed20=0;
    if(!clock_reference_read(&committed20)){fault=true;relay_fence();relay_stop_pa();return;}
#if !defined(PTOB_TWATCH) && (defined(PTOB_N30) || defined(PTOB_W12_BLE_RECOVERY))
    // The serialized producer owns prepared until its next upload. A pinned
    // controller bank therefore retains its map even as other banks rotate.
    static_assert(Rc7RelayEstimate::SnapshotCapacity==tx_estimate::Banks);
    const bool committed=relay_map.commit_packet(prepared,committed20,periodic_tx::prepared_bank());
#else
    const bool committed=relay_map.commit_packet(prepared,committed20);
#endif
    if(!committed){fault=true;relay_fence();relay_stop_pa();return;}
    relay_data_dirty=false;
    if(!relay_check_lock()||!relay_publication_demand())return;
    if(!relay_map.live(committed20)&&relay_poll_withdraw(committed20))relay_timing_withdrawn();
  }
}
#else
#ifdef PTOB_RC9
uint64_t rc9_server_demand_until(){return 0;}
uint8_t rc9_server_clients(uint64_t){return 0;}
bool rc9_server_selected(uint64_t){return false;}
bool rc9_server_serving(uint64_t){return false;}
uint8_t rc9_server_flags(){return 0;}
#endif
bool relay_slot_scanning(){return false;}
void relay_slot_observe(const rc7_control&,int8_t,uint64_t){}
void relay_fence(){}
void relay_close(uint64_t,bool){}
bool relay_owned(){return false;}
bool relay_acl_available(){return true;}
void relay_poll(uint64_t,bool,bool){}
#endif
