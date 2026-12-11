// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Sole relay controller owner: RC9 replaces RC7, never overlaps its adverts.
#ifdef PTOB_G1_RC9_SERVER
rc9::Time rc9_sent;
uint32_t rc9_publication=0;
uint64_t rc9_packet_at=0;
uint64_t rc9_server_demand_until(){return relay_profile==9?relay_demand_until():0;}
uint8_t rc9_server_clients(uint64_t now){
 uint8_t n=0;if(relay_profile==9)for(const auto& c:relay_children)if(c.id&&rc5_demand_live(&c.demand,now))++n;return n;
}
uint8_t rc9_server_flags(){
 if(relay_profile!=9||relay_stopping)return 0;
 return uint8_t(relay_configured)|uint8_t(relay_pa)<<1|uint8_t(relay_discovery)<<2|uint8_t(relay_advertising)<<3;
}
#ifdef PTOB_N30_RC9_SERVER
using Rc9LoRaView=rc9::Time;
bool rc9_lora_snapshot(Rc9LoRaView& l){return n30_rc9_lora_snapshot(l);}
bool rc9_lora_time(const Rc9LoRaView& l,uint64_t now,uint64_t& utc){
 if(!l.utc_us||now<l.sampled_us||now-l.sampled_us>=250000||now>=l.until_us||
    now-l.sampled_us>UINT64_MAX-l.utc_us)return false;
 utc=l.utc_us+now-l.sampled_us;return true;
}
#else
using Rc9LoRaView=w12_lora_view;
bool rc9_lora_snapshot(Rc9LoRaView& l){
 w12_lora_snapshot(l);return l.mode!=uint8_t(w12::LoRaMode::KeepOff)&&!l.fault;
}
bool rc9_lora_time(const Rc9LoRaView& l,uint64_t now,uint64_t& utc){
 return l.time_valid&&w12::lora_time(l,now,utc); // state 2 requires the current authenticated fit
}
#endif
w12::Rc9SourceDecision rc9_server_source(uint64_t now){
 Rc9LoRaView l;const bool radio_permit=rc9_lora_snapshot(l);now=micros();uint64_t utc=0;
 portENTER_CRITICAL(&mux);const bool client_pin=rc9_target!=0;portEXIT_CRITICAL(&mux);
#if defined(PTOB_W12_LORA_RX) || defined(PTOB_N30)
 // A profile swap would discard an in-progress survey or an existing RC7
 // train. Give both their original bounded recovery window.
 const bool holding_rc7=relay_hold.can_retain(now)
#ifndef PTOB_N30
   &&relay_demand_live(now)
#endif
   ;
#ifdef PTOB_N30_RC9_SERVER
 // An authenticated RC7 acquisition can still recover without a live map.
 // Keep its existing progress budget before starting a second advertising
 // workload. This reservation grants no time and does not delay local LoRa.
 const bool receiving_rc7=relay_acquisition_reserved(now);
#else
 constexpr bool receiving_rc7=false;
#endif
 const bool normal_relay=relay_profile==7&&(receiving_rc7||
   (relay_acquisition_current(now)&&((relay_slots.scanning&&now<relay_slots.scan_limit)||holding_rc7)));
#else
 constexpr bool normal_relay=false;
#endif
 const bool ble_lock=relay_parent_locked(now);
 static w12::Rc9AdvertisingHoldoff holdoff;
 const bool blocked=holdoff.blocked(now,ble_lock);
 const bool permit=radio_permit&&!client_pin&&!normal_relay&&!blocked&&full_listening()&&!closing&&!fault&&!stop_pending;
 return w12::rc9_source(ble_lock,rc9_lora_time(l,now,utc),rc9_server_demand_until(),now,permit);
}
bool rc9_server_selected(uint64_t now){return rc9_server_source(now).select_rc8;}
bool rc9_server_serving(uint64_t now){
 return relay_profile==9&&!relay_stopping&&relay_pa&&rc9_sent.valid&&now<rc9_sent.until_us;
}
bool rc9_cap_update(uint64_t now){
#if defined(PTOB_N30_RC9_SERVER) && defined(PTOB_G1_CAP_RECOVERY)
 if(!relay_cap_retry.ready(now)||relay_cap_blocked())return false;
 relay_pause_cap();
 if(relay_cap_blocked()||relay_advertising)return false;
 if(relay_cap_retry.expired(micros()))return n30_cap_data_complete(0x207,micros(),62);
#else
 if(relay_session.handle!=None||peer.connecting||peer.handle!=None)return false;
 relay_pause_cap();
#endif
 rc9::Control c;c.sender=provision.identity;c.sender_boot=boot_id;c.next_challenge=relay_challenge;
 uint8_t wire[167]={2,1,6,17,7};std::memcpy(wire+5,rc9_service.value,16);wire[21]=145;wire[22]=255;
 if(!rc9::encode_control(relay_cap,c,provision.group)||!rc9::encode_capability(wire+23,c,provision.group)){fault=true;return false;}
 relay_cap_path={};auto* mb=ble_hs_mbuf_from_flat(wire,sizeof wire);
#if defined(PTOB_N30_RC9_SERVER) && defined(PTOB_G1_CAP_RECOVERY)
 const int result=mb?ble_gap_ext_adv_set_data(1,mb):BLE_HS_ENOMEM;
 if(!n30_cap_data_complete(result,micros(),62)||relay_cap_blocked())return false;
#else
 if(!mb){fault=true;return false;}
 if(const int rc=ble_gap_ext_adv_set_data(1,mb)){error(rc,R2Api::AdvData,62);return false;}
#endif
 relay_cap_at=now;relay_cap_dirty=false;return true;
}
void rc9_requests(uint64_t now){
 RelayWrite row{};for(unsigned n=0;n<2&&relay_writes.pop(row);++n){
  if(row.handle!=relay_session.handle||row.generation!=relay_session.generation||relay_session.replied||
     relay_session.terminating||now<row.at||now>=relay_session.until){inc(relay_refused);continue;}
  rc9::Control q;
  if(!rc9::decode_control(q,row.wire,212,provision.group)||q.type!=rc9::Type::Request||q.target!=provision.identity||
     q.target_boot!=boot_id||q.challenge!=relay_session.challenge){inc(relay_refused);relay_terminate(now);continue;}
  // Recheck after the exchange. A queued request cannot create a lease after
  // LoRa withdrawal or recovery of qualified normal BLE.
  if(!rc9_server_source(micros()).admit_rc9){inc(relay_refused);relay_terminate(now);continue;}
  unsigned at=8;for(unsigned i=0;i<8;++i)if(relay_children[i].id==q.sender){at=i;break;}
  if(at==8)for(unsigned i=0;i<8;++i)if(!relay_children[i].id||!rc5_demand_live(&relay_children[i].demand,now)){at=i;break;}
  if(at==8||rc9_publication==UINT32_MAX){inc(relay_refused);relay_terminate(now);continue;}
  auto child=relay_children[at];if(child.id!=q.sender)child={};child.id=q.sender;
#ifdef PTOB_W12_PORTRAIT
    if(child.demand.peer_boot!=q.sender_boot)child.shown_grant_until=0;
#endif
  if(!rc5_demand_begin(&child.demand,boot_id,q.sender_boot,q.challenge,now)||
     !rc5_demand_accept(&child.demand,boot_id,q.sender_boot,q.challenge,q.sequence,q.lease_us,now)){
   inc(relay_refused);relay_terminate(now);continue;
  }
  rc9::Control c;c.type=rc9::Type::Response;c.sender=provision.identity;c.sender_boot=boot_id;
  c.target=q.sender;c.target_boot=q.sender_boot;c.challenge=q.challenge;c.nonce=q.nonce;c.sequence=q.sequence;
  c.lease_us=q.lease_us;c.next_challenge=relay_challenge;c.server_us=micros();c.publication_floor=rc9_publication+1;c.ready=rc9_sent.valid&&relay_pa;
  uint8_t reply[212];if(!rc9::encode_control(reply,c,provision.group)){inc(relay_refused);relay_terminate(now);continue;}
  relay_children[at]=child;std::memcpy(relay_session.reply,reply,212);relay_session.replied=true;
#ifdef PTOB_W12_PORTRAIT
 mark_lamp(PacketLamp::JoinRx,now);relay_session.ready_child=c.ready?at:255;
#endif

  relay_data_dirty=true;inc(relay_admissions);
 }
}
bool rc9_make_time(const Rc9LoRaView& l,uint64_t now,uint64_t utc,uint8_t wire[190]){
 if(rc9_publication==UINT32_MAX){fault=true;return false;}
 rc9::Time p;
 p.sender=provision.identity;p.sender_boot=boot_id;p.publication=rc9_publication+1;p.sampled_us=now;
 p.valid=utc!=0;p.utc_us=utc;
 if(p.valid){
  p.edge_us=l.edge_us;p.until_us=l.until_us;p.event_ns=l.event_ns;p.root=l.root;p.root_boot=l.root_boot;
  p.emitter=l.emitter;p.emitter_boot=l.emitter_boot;p.stream=l.stream;
  p.source_epoch=l.source_epoch;p.generation=l.generation;p.corrected_sequence=l.corrected_sequence;
  p.link_rms_ns=l.link_rms_ns;p.link_samples=l.link_samples;p.kind=l.kind;
  std::memcpy(p.context,l.context,16);
 }
 if(!rc9::encode_time(wire,p,provision.group)){fault=true;return false;}
 rc9_sent=p;++rc9_publication;rc9_packet_at=now;return true;
}
bool rc9_publish(){
 // Source withdrawal takes effect without waiting for the routine250ms update.
 Rc9LoRaView l;rc9_lora_snapshot(l);const auto now=micros();uint64_t utc=0;
#ifdef PTOB_N30_RC9_SERVER
 if(now<relay_publication_retry_at)return true;
#endif
 const bool live=rc9_lora_time(l,now,utc);
 if(!relay_pa||relay_data_dirty||now-rc9_packet_at>=250000||live!=rc9_sent.valid){
  uint8_t wire[190];if(!rc9_make_time(l,now,live?utc:0,wire)){fault=true;return false;}
  auto* mb=ble_hs_mbuf_from_flat(wire,sizeof wire);
  if(!mb){error(BLE_HS_ENOMEM,R2Api::AdvData,63);return false;}
  if(const int rc=ble_gap_periodic_adv_set_data(0,mb)){
   if(!relay_publication_capacity_refused(rc))error(rc,R2Api::AdvData,63);
   return false;
  }
#ifdef PTOB_W12_PORTRAIT
 if(live)timing_lamps(true,false,now);
#endif

  relay_data_dirty=false;
 }
 if(!relay_pa){
#ifdef PTOB_N30_RC9_SERVER
  if(!relay_demand_live(micros()))return true;
#endif
  if(!relay_api(ble_gap_periodic_adv_start(0),R2Api::AdvStart))return false;
  relay_pa=true;
  static const uint8_t marker[3]={2,1,6};auto* mb=ble_hs_mbuf_from_flat(marker,sizeof marker);
  if(!mb){error(BLE_HS_ENOMEM,R2Api::AdvData,64);return false;}
  if(const int rc=ble_gap_ext_adv_set_data(0,mb)){
   if(!relay_publication_capacity_refused(rc))error(rc,R2Api::AdvData,64);
   return false;
  }
  if(!relay_api(ble_gap_ext_adv_start(0,0,0),R2Api::AdvStart))return false;
  relay_discovery=true;relay_cap_dirty=true;
 }
 return true;
}
void rc9_server_poll(uint64_t now,bool upstream_due){
 const auto source=rc9_server_source(now);
 if(!source.select_rc8){
  if(relay_owned())relay_close(now);
  return;
 }
 if(!relay_configured&&!relay_configure())return;
 relay_quarantine_poll(now);if(fault)return;
 relay_admission_locked=source.admit_rc9;
 if(!relay_admission_locked)relay_pause_cap();
 if(relay_session.terminating&&now>=relay_session.drain){fault=true;return;}
 if(relay_session.handle!=None&&(now>=relay_session.until||!relay_admission_locked))relay_terminate(now);
 rc9_requests(now);if(fault)return;
#ifdef PTOB_N30_RC9_SERVER
 // CAP stays available for the cold admission. TIME and SyncInfo start only
 // for an authenticated child, using the child's original demand deadline.
 if(relay_demand_live(micros())){
  if(!rc9_publish())return;
 }else if(relay_pa||relay_discovery){
  relay_stop_pa();if(fault)return;
 }
#else
 if(!rc9_publish())return;
#endif
 if(relay_admission_locked&&!upstream_due&&relay_session.handle==None&&!peer.connecting&&peer.handle==None){
  if(relay_cap_dirty&&!rc9_cap_update(micros()))return;
  if(!relay_advertising&&rc9_server_source(micros()).admit_rc9){
   const int rc=ble_gap_ext_adv_start(1,0,0);if(!rc)relay_advertising=true;else relay_api(rc,R2Api::AdvStart);
  }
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
#endif
