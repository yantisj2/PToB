// Synthetic callback schedules exercise native owners, not RF delivery.
#ifdef PTOB_N30
bool n30_fine_backend_selected(){return false;}
int n30_fine_backend_receive(v12::periodic_rx::Stamp&){return -1;}
#endif
unsigned owner_inject_at=0,scan_stop_action=0;
void server_late_connect();void server_disconnect();
void owner_inject(unsigned at){if(owner_inject_at==at){owner_inject_at=0;server_late_connect();}}
void server_scan_stop(){
 const auto action=scan_stop_action;scan_stop_action=0;
 if(action==4){v12::r2_stop();return;}
 if(action){if(action==2)v12::relay_admission_locked=false;server_late_connect();if(action==3)server_disconnect();}
}
bool tx_observation_fixture=false;
bool server_connected=false,server_slow=false,pa_active=false,ext_active[2]{};ble_addr_t child_address{0,{1,2,3,4,5,6}};
int server_find_rc=0,server_terminate_rc=0;uint8_t server_role=BLE_GAP_ROLE_SLAVE;
unsigned server_terminate_calls=0;
std::vector<uint8_t> pa_wire;bool estimate_queued=false;uint16_t estimate_event=0;uint8_t estimate_channel=12;
unsigned queue_advance_us=0,start_advance_us=0,stop_advance_us=0;bool queue_wrong_publication=false,queue_busy=false;
bool queue_drop_lock=false,start_drop_lock=false;
int pa_stop_rc=0,pa_data_rc=0,pa_marker_rc=0;
unsigned pa_data_calls=0;
bool tx_stop_denied=false;
namespace v12::periodic_tx {
bool tx_installed=false;std::vector<uint8_t> prepared;uint8_t bank=0;
uint8_t prepared_bank(){return bank;}
bool start(const uint8_t*,unsigned){return false;}
bool stop(){assert(!pa_active&&!ext_active[0]);if(tx_stop_denied)return false;tx_installed=false;return true;}
bool pop(Record&){return false;}Stats status(){Stats s;s.installed=s.armed=tx_installed;return s;}
bool payload_verified(const Record&){return false;}bool estimate_owner_active(){return tx_installed;}
EstimateQueue estimate_queue(){return queue_busy?EstimateQueue{2,1}:EstimateQueue{1,1};}
bool start_estimated(const uint8_t* p,unsigned n){assert(!tx_installed);if(!tx_estimate::validate(p,n))return false;prepared.assign(p,p+n);bank=0;tx_installed=true;return true;}
bool prepare_estimated_payload(const uint8_t* p,unsigned n){assert(tx_installed&&!queue_busy);if(!tx_estimate::validate(p,n))return false;prepared.assign(p,p+n);bank^=1;return true;}
bool pop_estimated(EstimateRecord& r){if(!estimate_queued)return false;estimate_queued=false;
 r={};r.estimated=true;r.tick20=fake_now*20-800;r.channel=estimate_channel;r.observed.selected.event=++estimate_event;
 if(tx_observation_fixture){r.stage=5;r.provenance=tx_estimate::Provenance::ProgrammedHalfSlotMean4AndCsa2;
   for(unsigned i=0;i<4;i++)r.projections20[i]=r.tick20-3+2*i;
   r.observed.before20=fake_now*20;r.anchor.before=fake_now*20-20;r.anchor.after=fake_now*20;
   r.observed.kind=0x12345;r.anchor.half_slots=0x12345;r.anchor.half_us=12;}
 std::memcpy(r.observed.selected.data,pa_wire.data(),190);return true;}
}
int ble_gap_ext_adv_active(unsigned i){return ext_active[i];}
int ble_gap_ext_adv_stop(unsigned i){ext_active[i]=false;if(i==1)owner_inject(1);return 0;}
int cap_remove_result=0;unsigned cap_removed=0;int ble_gap_ext_adv_remove(unsigned i){assert(!ext_active[i]);if(i==1){++cap_removed;return cap_remove_result;}return 0;}
unsigned discovery_configured=0,cap_sets=0;int cap_set_result=0;
uint64_t cap_set_completed_at=0;
int ble_gap_ext_adv_configure(unsigned i,const ble_gap_ext_adv_params* p,int8_t*,int(*)(ble_gap_event*,void*),void*){
 assert(i<2&&p->sid==12+i&&p->connectable==i);
 assert(p->itvl_min==160&&p->itvl_max==160); //100ms discovery,625us units
 discovery_configured|=1u<<i;if(i==1)owner_inject(2);return 0;}
int ble_gap_ext_adv_set_data(unsigned i,os_mbuf* b){os_mbuf_free_chain(b);if(i==1){++cap_sets;owner_inject(3);if(cap_set_completed_at)fake_now=cap_set_completed_at;return cap_set_result;}return pa_marker_rc;}
int ble_gap_ext_adv_start(unsigned i,int,unsigned){ext_active[i]=true;return 0;}
int ble_gap_periodic_adv_configure(unsigned i,const ble_gap_periodic_adv_params* p){assert(i==0&&p->itvl_min==50&&p->itvl_max==50);return 0;}
int ble_gap_periodic_adv_set_data(unsigned i,os_mbuf* b){assert(i==0&&b->bytes.size()==190);
 ++pa_data_calls;
 if(pa_data_rc){os_mbuf_free_chain(b);return pa_data_rc;}
 if(v12::periodic_tx::tx_installed)assert(b->bytes==v12::periodic_tx::prepared);pa_wire=b->bytes;os_mbuf_free_chain(b);
 if(pa_active){fake_now+=queue_advance_us;if(queue_drop_lock)fixture_parent_locked=false;if(queue_wrong_publication)++v12::relay_map.publication;}return 0;}
int ble_gap_periodic_adv_start(unsigned i){assert(i==0);pa_active=true;fake_now+=start_advance_us;if(start_drop_lock)fixture_parent_locked=false;return 0;}
int ble_gap_periodic_adv_stop(unsigned i){assert(i==0);fake_now+=stop_advance_us;if(pa_stop_rc)return pa_stop_rc;pa_active=false;return 0;}
void server_connect(){assert(ext_active[1]&&v12::relay_acl_available());server_connected=true;ext_active[1]=false;
 ble_gap_event e{};e.type=BLE_GAP_EVENT_CONNECT;e.connect.conn_handle=33;v12::relay_gap(&e,nullptr);assert(v12::relay_session.handle==33);}
rc7_control server_read(){os_mbuf b;ble_gatt_access_ctxt c{};c.op=BLE_GATT_ACCESS_OP_READ_CHR;c.om=&b;
 assert(!v12::relay_access(33,0,&c,nullptr));assert(b.bytes.size()==v12::relay_control_bytes());rc7_control out{};
 assert(!rc7_control_decode(&out,b.bytes.data(),b.bytes.size(),&v12::provision.group));return out;}
void server_request(const rc7_control& c,bool bad=false){os_mbuf b;b.bytes.resize(v12::relay_control_bytes());assert(!rc7_control_encode(b.bytes.data(),&c,&v12::provision.group));
 if(bad)b.bytes[RC_DYNAMIC_CONTROL_BYTES-1]^=1;ble_gatt_access_ctxt ctx{};ctx.om=&b;assert(!v12::relay_access(33,0,&ctx,nullptr));v12::relay_poll(fake_now,false);}
void server_unadmitted(){
 const auto admissions=v12::relay_admissions,generation=v12::relay_generation;const auto challenge=v12::relay_challenge;
 assert(v12::relay_session.handle==UINT16_MAX);
 for(const auto op:{BLE_GATT_ACCESS_OP_READ_CHR,BLE_GATT_ACCESS_OP_WRITE_CHR}){
   os_mbuf b;if(op==BLE_GATT_ACCESS_OP_WRITE_CHR)b.bytes.resize(v12::relay_control_bytes());
   ble_gatt_access_ctxt c{};c.op=op;c.om=&b;
   assert(v12::relay_access(33,0,&c,nullptr)==BLE_ATT_ERR_UNLIKELY);
   assert(b.bytes.size()==(op==BLE_GATT_ACCESS_OP_WRITE_CHR?unsigned(v12::relay_control_bytes()):0u));
 }
 assert(v12::relay_admissions==admissions&&v12::relay_challenge==challenge&&v12::relay_generation==generation);
}
void server_late_connect(){server_connected=true;ext_active[1]=false;
 ble_gap_event e{};e.type=BLE_GAP_EVENT_CONNECT;e.connect.conn_handle=33;v12::relay_gap(&e,nullptr);}
void server_disconnect(){ble_gap_event e{};e.type=BLE_GAP_EVENT_DISCONNECT;e.disconnect.conn.conn_handle=33;
 e.disconnect.conn.role=server_role;e.disconnect.conn.peer_id_addr=child_address;server_connected=false;v12::relay_gap(&e,nullptr);}
rc7_control child_request(v12::Rc7Client& child,uint64_t id,uint32_t lease,bool bad=false){
 v12::relay_poll(fake_now,false);server_connect();const auto cap=server_read();
 assert(child.make_request(cap,id,id+100,child.sequence+1,fake_now,false));child.request.lease_us=lease;
 server_request(child.request,bad);rc7_control response{};
 if(server_connected){response=server_read();server_disconnect();}
 v12::relay_poll(fake_now,false);return response;
}
int main(int argc,char** argv){assert(argc==2);const std::string which=argv[1];
 tx_observation_fixture=which=="tx-observation"||which=="provisional-output";
 const auto* mac=v12::native_device_binding()->factory;assert(v12::r2_init(44,mac));assert(v12::r2_host_init());assert(v12::r2_host_sync());
 v12::mode=v12::R2Mode::Client;v12::relay_poll(fake_now,false);assert(discovery_configured==3&&!ext_active[1]&&!ext_active[0]&&!pa_active);
#if defined(PTOB_N30) || defined(PTOB_W12_BLE_RECOVERY)
 if(which=="rc7-cold-connect-budget"||which=="rc7-late-connect-refused"){
   constexpr uint64_t second=1000000;
   v12::G1AdmissionPolicy warm;
   warm.acquired();
   warm.started(100*second);warm.started(120*second);
   assert(!warm.allowed(132*second,false)&&warm.allowed(132*second,false,true));
   warm.started(132*second);
   assert(!warm.allowed(160*second-1,false,true)&&warm.allowed(160*second,false,true));
   warm.failed(160*second,8000000,0,false,5000000,true);
   assert(warm.retry_at==176*second);
   assert(v12::client.pending&&v12::client.start(fake_now));
   v12::Discovery d{};d.address=v12::canonical(211);d.sid=13;
   const auto start=fake_now;
   v12::connect(d,211,fake_now,true);
   assert(v12::peer.connecting&&v12::peer.attempt_until==start+v12::Rc7Client::ColdConnectUs);
   assert(v12::peer.exchange.until==v12::peer.attempt_until);
   const bool late=which=="rc7-late-connect-refused";
   fake_now=start+(late?v12::Rc7Client::ColdConnectUs:3*second);
   ble_gap_event e{};e.type=BLE_GAP_EVENT_CONNECT;e.connect.conn_handle=2;
   v12::gap(&e,conn_arg);
   assert(v12::peer.dead==late);
   if(!late)assert(v12::peer.exchange.until==fake_now+v12::Rc7Client::ExchangeUs);
   return 0;
 }
#endif
#ifdef PTOB_W12_BLE_RECOVERY
 if(which=="relay-receive-acquisition"){
   fake_now=5000000;
   constexpr uint64_t parent=11,parent_boot=22,root=33,root_boot=44;
   auto& state=v12::rc_client.receiver;
   state.path.source_epoch=9;state.path.depth=1;
   state.path.node[0]={root,root_boot,1,1,0,0};
   state.path.node[1]={parent,parent_boot,2,2,1,1};
   state.clock.bound=true;state.clock.admission.publication_floor=10;
   v12::rc_client.lease_until=fake_now+10000000;
   v12::rc_client.progress_at=fake_now-2000000;
   v12::rc_client.utc_known=true;
   v12::anchor={true,root,root_boot,1700000000000000,fake_now-2000000,fake_now-1800000,9,1,40000};
   v12::joined_peer=v12::sync_identity=parent;v12::joined_boot=parent_boot;
   v12::sync_capture_epoch=7;v12::synced=true;
   v12::parent_selection.target(parent,true);
   rc7_packet packet{};packet.origin={root,root_boot,9,1000000000,2650000000,1700000000000000000,1000000000,0,0};
   assert(!rc7_origin_sign(packet.proof,&packet.origin,&v12::provision.group));
   packet.sender=parent;packet.boot=parent_boot;packet.train=packet.epoch=2;packet.depth=packet.slot=1;
   const auto push=[&](uint32_t publication,uint32_t epoch,bool corrupt){
     packet.publication=publication;v12::Periodic row{};
     row.at=fake_now;row.identity=parent;row.signal_epoch=epoch;row.length=190;
     assert(!rc7_encode(row.bytes,&packet,&state.path,&v12::provision.group));
     if(corrupt)row.bytes[189]^=1;
     assert(v12::periodic.push(row));v12::periodic_poll(fake_now);
   };
   push(10,7,false);push(11,6,false);push(11,7,true);
   assert(!v12::relay_acquisition_reserved(fake_now));
   push(11,7,false);
   const auto observed=fake_now;
   assert(v12::relay_acquisition_reserved(fake_now)&&!v12::following(fake_now));
   assert(!v12::corrected_clock.accepted()&&v12::rc_client.progress_at==observed-2000000);
   ++fake_now;push(11,7,false);
   assert(v12::rc_client.report.last(7)==observed);
   assert(v12::relay_acquisition_reserved(observed+v12::Rc7Client::PeriodicSilenceUs-1));
   assert(!v12::relay_acquisition_reserved(observed+v12::Rc7Client::PeriodicSilenceUs));
   v12::rc_client.lease_until=fake_now;
   assert(!v12::relay_acquisition_reserved(fake_now)&&!v12::following(fake_now));
   puts("PASS BLE100 RC7 acquisition observes only a fresh authenticated owner and never extends clock or lease");return 0;
 }
 if(which=="cap-deadline-wake"){
   const auto start=fake_now;cap_set_result=0x207;
   for(unsigned n=0;n<3;++n){assert(!v12::relay_cap_update(fake_now)&&!v12::fault);fake_now+=100000;}
   assert(cap_removed==1);cap_set_completed_at=start+450000;
   assert(!v12::relay_cap_update(fake_now)&&!v12::fault&&cap_sets==4);
   fake_now=start+500000;cap_set_completed_at=0;
   assert(!v12::relay_cap_update(fake_now)&&v12::fault&&cap_sets==4&&cap_removed==1);return 0;
 }
 if(which.rfind("cap-data-return-",0)==0){
   const auto start=fake_now;v12::synced=true;v12::sync_handle=17;v12::sync_identity=123;
   v12::periodic_rx::installed=v12::periodic_rx::armed=true;v12::periodic_rx::capture_epoch=9;
   ext_active[0]=pa_active=true;cap_set_result=0x207;
   assert(!v12::relay_cap_update(fake_now)&&!v12::fault);
   fake_now=start+100000;cap_set_result=which=="cap-data-return-error"?BLE_HS_EINVAL:0;
   cap_set_completed_at=which=="cap-data-return-before"?start+499999:
     which=="cap-data-return-backwards"?start-1:which=="cap-data-return-late"?start+600000:start+500000;
   const bool accepted=v12::relay_cap_update(fake_now);
   if(which=="cap-data-return-before")assert(accepted&&!v12::fault&&!v12::relay_cap_dirty);
   else{
     assert(!accepted&&v12::fault&&v12::relay_cap_dirty&&!v12::relay_cap_at);
     assert(v12::first_error_rc==(which=="cap-data-return-error"?BLE_HS_EINVAL:0x207));
     assert(v12::relay_cap_retry.expired(fake_now));
   }
   assert(cap_sets==2&&!cap_removed&&v12::synced&&v12::sync_handle==17&&v12::sync_identity==123);
   assert(v12::periodic_rx::capture_epoch==9&&v12::periodic_rx::armed&&pa_active&&ext_active[0]);
   puts("PASS actual CAP return boundary preserves original recovery deadline and PA train");return 0;
 }
 if(which.rfind("connect-owner-",0)==0){
   assert(v12::client.start(fake_now));fake_now=1000010;
   rc7_path root{};root.source_epoch=9;root.node[0]={11,22,1,1,0,0};
   rc5_origin origin={11,22,9,1000000000,2650000000,1700000000000000000,1000000000,0,0};
   v12::G1ClockPrediction map{fake_now*20,1000010000,0,0,origin.utc_offset};
   assert(v12::relay_map.input(root,origin,nullptr,map,20000000,1,fake_now*20,0,v12::provision.identity,44,v12::provision.group,{},true));
   v12::relay_poll(fake_now,false);assert(v12::relay_admission_locked&&ext_active[1]);
   v12::scan=scan_active=true;
   scan_stop_action=which=="connect-owner-quarantine"?2:which=="connect-owner-closed"?3:which=="connect-owner-off"?4:1;
   if(which=="connect-owner-stop-error"){scan_cancel_error=BLE_HS_EINVAL;scan_stop_action=0;}
   v12::Discovery d{};d.address=v12::canonical(333);d.sid=12;d.props=1;d.at=fake_now;
   const auto nonce=v12::nonce;const auto incarnation=v12::incarnation;
   v12::connect(d,333,fake_now);
   if(which=="connect-owner-closed"){assert(connected==1&&v12::peer.connecting&&!v12::fault);return 0;}
   assert(!connected&&!v12::peer.connecting&&v12::nonce==nonce&&v12::incarnation==incarnation);
   if(scan_cancel_error){assert(v12::fault&&scan_active);return 0;}
   assert(!v12::fault);
   if(which=="connect-owner-off"){assert(v12::stop_pending||v12::closing||v12::client.stopping);return 0;}
   assert(!v12::relay_acl_available());v12::start_scan();assert(!scan_active);
   v12::scan=scan_active=true;server_slow=true;v12::active_poll(fake_now);assert(!scan_active&&!v12::fault);
   server_disconnect();assert(v12::relay_acl_available());
   fake_now+=200000;v12::connect(d,333,fake_now);assert(connected==1&&v12::peer.connecting&&!v12::fault);return 0;
 }
 if(which.rfind("cap-owner-",0)==0){
   assert(v12::client.start(fake_now));v12::relay_admission_locked=false;server_slow=true;
   v12::synced=true;v12::sync_handle=17;v12::sync_identity=123;
   v12::periodic_rx::installed=v12::periodic_rx::armed=true;v12::periodic_rx::capture_epoch=9;
   ext_active[0]=pa_active=true;cap_set_result=0x207;const auto start=fake_now;
   if(which=="cap-owner-configure"){
     assert(v12::relay_cap_retry.defer(0x207,start));v12::relay_cap_retry.removed();fake_now+=100000;owner_inject_at=2;
   }else if(which=="cap-owner-data"||which=="cap-owner-deadline"||which=="cap-owner-error"){
     for(unsigned n=0;n<2;++n){assert(!v12::relay_cap_update(fake_now));fake_now+=100000;}
     owner_inject_at=3;if(which=="cap-owner-error")cap_set_result=BLE_HS_EINVAL;
   }else if(which=="cap-owner-preexisting")server_late_connect();
   else{ext_active[1]=true;v12::relay_advertising=true;owner_inject_at=1;}
   const auto before=cap_sets;assert(!v12::relay_cap_update(fake_now));
   assert(v12::relay_quarantine_owned()&&!cap_removed);
   const auto drain=v12::relay_quarantine_until[0];assert(drain==fake_now+2000000);
   if(which=="cap-owner-error"){assert(v12::fault);return 0;}
   assert(!v12::fault&&cap_sets==before+(which=="cap-owner-data"||which=="cap-owner-deadline"));
   fake_now+=100000;assert(!v12::relay_cap_update(fake_now)&&v12::relay_quarantine_until[0]==drain&&!cap_removed);
   assert(v12::synced&&v12::sync_handle==17&&v12::periodic_rx::capture_epoch==9&&v12::periodic_rx::armed&&pa_active&&ext_active[0]);
   server_disconnect();assert(v12::relay_acl_available());
   if(which=="cap-owner-deadline"){
     fake_now=start+500000;const auto sets=cap_sets;
     assert(!v12::relay_cap_update(fake_now)&&v12::fault&&cap_sets==sets&&!cap_removed);
   }else{cap_set_result=0;assert(v12::relay_cap_update(fake_now)&&!v12::fault);}
   return 0;
 }
 if(which=="cap-data-restart"){
   cap_set_result=0x207;assert(!v12::relay_cap_update(fake_now)&&!v12::fault);
   v12::relay_close(fake_now);assert(!v12::relay_configured&&!v12::fault);
   fake_now+=600000;v12::relay_poll(fake_now,false);assert(v12::relay_configured&&!v12::relay_stopping);
   assert(!v12::relay_cap_update(fake_now)&&!v12::fault&&v12::setup_retries==2);return 0;
 }
 if(which=="cap-removed-close"){
   cap_remove_result=BLE_HS_EALREADY;v12::relay_close(fake_now);assert(!v12::relay_configured&&!v12::fault&&!v12::relay_owned());return 0;
 }
 if(which=="cap-data-recreate"||which=="cap-stale-advertising"){
   const auto start=fake_now;v12::synced=true;v12::sync_handle=17;v12::sync_identity=123;
   v12::periodic_rx::installed=v12::periodic_rx::armed=true;v12::periodic_rx::capture_epoch=9;
   ext_active[0]=pa_active=true;cap_set_result=0x207;
   // A delayed CAP completion may clear our flag after a later start.
   // The pinned SDK still rejects remove while its instance is active.
   if(which=="cap-stale-advertising"){ext_active[1]=true;v12::relay_advertising=false;}
   for(unsigned n=0;n<3;++n){assert(!v12::relay_cap_update(fake_now));assert(!v12::fault);fake_now+=100000;}
   assert(cap_removed==1&&cap_sets==3&&v12::relay_cap_dirty&&!v12::relay_cap_at);
   assert(v12::synced&&v12::sync_handle==17&&v12::sync_identity==123&&v12::periodic_rx::capture_epoch==9&&v12::periodic_rx::armed&&pa_active&&ext_active[0]);
   cap_set_result=0;assert(v12::relay_cap_update(fake_now)&&!v12::fault&&cap_sets==4&&v12::relay_cap_at==fake_now);
   assert(fake_now-start<500000&&v12::synced&&v12::periodic_rx::capture_epoch==9&&v12::periodic_rx::armed&&pa_active&&ext_active[0]);
   puts("PASS bounded stopped CAP recreation preserves upstream PA scope and downstream train");return 0;
 }
#endif
#ifdef R2_TZ_WIRE
 if(which=="tz-publisher"){
   fake_now=1000000;assert(r2_tz_observe(&v12::coarse_tz,{2,-300},fake_now,fake_now,R2_TZ_GM_PERIOD_US));
   assert(v12::relay_cap_update(fake_now));rc7_control a{},b{};
   assert(!rc7_control_decode(&a,v12::relay_cap,sizeof v12::relay_cap,&v12::provision.group));
   assert(a.tz.offset_min==-300);
   fake_now+=10000;assert(r2_tz_observe(&v12::coarse_tz,{2,-360},fake_now,fake_now,R2_TZ_GM_PERIOD_US));
   assert(v12::relay_cap_update(fake_now));assert(!rc7_control_decode(&b,v12::relay_cap,sizeof v12::relay_cap,&v12::provision.group));
   assert(b.tz.offset_min==-360&&b.next_challenge==a.next_challenge+1);a=b;
   assert(v12::relay_cap_update(fake_now));assert(v12::relay_challenge==a.next_challenge);
   assert(r2_tz_observe(&v12::coarse_tz,r2_tz_unknown(),fake_now,fake_now,R2_TZ_GM_PERIOD_US));
   assert(v12::relay_cap_update(fake_now));assert(!rc7_control_decode(&b,v12::relay_cap,sizeof v12::relay_cap,&v12::provision.group));
   assert(!b.tz.id&&b.next_challenge==a.next_challenge+1);
   v12::relay_challenge=UINT64_MAX-1;assert(r2_tz_observe(&v12::coarse_tz,{2,-300},fake_now,fake_now,R2_TZ_GM_PERIOD_US));
   assert(!v12::relay_cap_update(fake_now)&&v12::fault&&v12::relay_challenge==UINT64_MAX-1);
   puts("PASS actual relay publisher: ordered changed pair/unknown, unchanged token stability, overflow refusal; no timing authority");return 0;
 }
#endif
 if(which=="capture-budget"){
   const auto initial=v12::diagnostic_records.size();assert(initial==1&&v12::diagnostic_records.back().length==173&&v12::diagnostic_records.back().bytes[0]==4);
   for(unsigned i=0;i<70;++i){fake_now+=1000000;v12::relay_poll(fake_now,false);}
   assert(v12::diagnostic_records.size()==60&&!v12::relay_trace_remaining);
   v12::fixture_log_status.capture_active=true;v12::fixture_log_status.capture_id=1;
   fake_now+=1000000;v12::relay_poll(fake_now,false);assert(v12::diagnostic_records.size()==61&&v12::relay_trace_remaining==59);
   for(unsigned i=0;i<70;++i){fake_now+=1000000;v12::relay_poll(fake_now,false);}
   assert(v12::diagnostic_records.size()==120&&!v12::relay_trace_remaining);
   v12::fixture_log_status.capture_active=false;fake_now+=1000000;v12::relay_poll(fake_now,false);assert(v12::diagnostic_records.size()==120);
   v12::fixture_log_status.capture_active=true;v12::fixture_log_status.capture_id=2;
   fake_now+=1000000;v12::relay_poll(fake_now,false);assert(v12::diagnostic_records.size()==121&&v12::relay_trace_remaining==59);
   v12::r2_stop();step(6);assert(v12::r2_status().off_ack);puts("PASS bounded relay diagnostics reset only for a new finite capture");return 0;
 }
 if(which=="late-connect"||which=="late-connect-past-deadline"){
   v12::r2_stop();step(6);assert(!v12::relay_owned());const auto deadline=v12::client.stop_deadline_us;
   if(which=="late-connect-past-deadline")fake_now=deadline+1;
   server_connected=true;ble_gap_event e{};e.type=BLE_GAP_EVENT_CONNECT;e.connect.conn_handle=33;
   v12::relay_gap(&e,nullptr);assert(v12::fault&&v12::relay_quarantine_owned());
   v12::r2_host_poll();assert(!v12::relay_quarantine_owned()&&!server_connected);
   assert(v12::client.stop_deadline_us==deadline&&!v12::r2_status().off_ack);
   puts("PASS late incoming ACL tracked/drained with original deadline and sticky fault");return 0;
 }
 if(which=="pending"){
   assert(!v12::relay_admission_locked&&!v12::relay_admissions);
   server_unadmitted();
 }else{
   fake_now=1000010;rc7_path root{};root.source_epoch=9;root.node[0]={11,22,1,1,0,0};
   rc5_origin origin={11,22,9,1000000000,2650000000,1700000000000000000,1000000000,0,0};
   if(which=="queue-envelope-expiry")origin.expires=1100000000;
   if(which=="running-admission-permission-gap")origin.expires=1050000000;
   v12::G1ClockPrediction map{fake_now*20,1000010000,0,0,origin.utc_offset};
   const uint32_t inherited=which=="queue-inherited-expiry"?100000:0;
   const v12::Rc7ProvisionalPath provisional=which=="provisional-output"?
     v12::Rc7ProvisionalPath{1,v12::provision.identity,11,22,9,47000}:v12::Rc7ProvisionalPath{};
   assert(v12::relay_map.input(root,origin,nullptr,map,20000000,1,fake_now*20,inherited,v12::provision.identity,44,v12::provision.group,provisional,true));
#ifdef PTOB_W12_LORA_RX
   if(which=="slot-quality-gap"||which=="slot-acquisition-lost"){
     assert(v12::client.pending&&v12::client.start(fake_now));
     v12::joined_peer=v12::sync_identity=11;v12::joined_boot=22;
     v12::synced=true;v12::sync_handle=17;
     v12::anchor={true,11,22,1700000000000000,fake_now,fake_now+500000,9,1,500,
                  fake_now+10000000};
     v12::Rc7Client child;
     assert(!child_request(child,300,RC_DYNAMIC_LEASE_US).ready);
     assert(v12::relay_slots.scanning&&scan_active&&ext_active[1]&&!pa_active);
     const auto deadline=v12::relay_slots.scan_limit;
     const auto demand=v12::relay_demand_until();
     const auto refresh=[&](){
       fake_now+=20000;const uint64_t ns=fake_now*1000;
       origin.issued=ns;origin.expires=ns+1650000000;origin.frame=ns/62500000*62500000;
       map={fake_now*20,int64_t(ns),0,0,origin.utc_offset};
       assert(v12::relay_map.input(root,origin,nullptr,map,fake_now*20,1,fake_now*20,0,
         v12::provision.identity,44,v12::provision.group));
       v12::relay_poll(fake_now,false);
     };
     for(unsigned i=0;i<25;i++){
       refresh();
       // Keep the first slot selectable so this exercises the same train.
       rc_slots_seen(&v12::relay_slots,2,-40,fake_now);
     }
     fixture_parent_locked=false;v12::sync_terminating=which=="slot-acquisition-lost";
     refresh();
     assert(!v12::anchor.live(fake_now)&&v12::anchor.valid(fake_now));
     assert(!ext_active[1]&&!ext_active[0]&&!pa_active);
     assert(v12::relay_slots.scan_limit==deadline);
     if(v12::sync_terminating){
       assert(!v12::relay_demand_live(fake_now));
       assert(!v12::relay_slots.scanning&&v12::relay_slots.rollbacks==1&&!v12::relay_retained_slot);
       puts("PASS lost BLE acquisition cancels passive placement");
       return 0;
     }
     assert(v12::relay_demand_until()==demand);
     assert(v12::relay_slots.scanning&&scan_active&&!v12::relay_slots.rollbacks);
     while(fake_now<deadline&&v12::relay_slots.scanning){
       refresh();
       assert(!v12::fault&&!ext_active[1]&&!ext_active[0]&&!pa_active);
     }
     assert(v12::relay_slots.verified==1&&v12::relay_retained_slot&&!scan_active);
     fixture_parent_locked=true;
     refresh();
     assert(ext_active[1]&&v12::relay_demand_until()==demand);
     for(unsigned i=0;i<10&&!pa_active;i++)refresh();
     assert(pa_active&&ext_active[0]&&v12::relay_admissions==1);
     puts("PASS same-acquisition placement preserves original demand through a quality gap");
     return 0;
   }
#endif
   if(which.rfind("slot-",0)==0){
     assert(v12::client.pending&&v12::client.start(fake_now));
     auto& demand=v12::relay_children[0];demand.id=300;
     assert(rc5_demand_begin(&demand.demand,44,400,9,fake_now));
     assert(rc5_demand_accept(&demand.demand,44,400,9,1,360000000,fake_now));
     v12::relay_data_dirty=v12::relay_cap_dirty=true;
     uint8_t initial=0;uint32_t first_train=0;
     for(unsigned step_index=0;step_index<600;step_index++){
       fake_now+=20000;const uint64_t ns=fake_now*1000;
       origin.issued=ns;origin.expires=ns+1650000000;origin.frame=ns/62500000*62500000;
       map={fake_now*20,int64_t(ns),0,0,origin.utc_offset};
       assert(v12::relay_map.input(root,origin,nullptr,map,fake_now*20,1,fake_now*20,0,v12::provision.identity,44,v12::provision.group));
       if(v12::relay_slot_scanning()){
         rc7_control cap{};cap.type=RC7_CAPABILITY;cap.sender=100;cap.sender_boot=200;cap.publishing=true;
         cap.path=root;cap.path.depth=1;cap.path.node[1]={100,200,1,1,1,1};
         if(which=="slot-startup-t4"){
           v12::relay_slot_observe(cap,-40,fake_now);cap.path.node[1].slot=2;
           v12::relay_slot_observe(cap,-40,fake_now);
         }else if(v12::relay_retained_slot){
           cap.path.node[1].slot=v12::relay_retained_slot;
           if(which=="slot-startup-foreign")cap.path.node[0].boot++;
           v12::relay_slot_observe(cap,which=="slot-startup-weak"?-95:-40,fake_now);
         }
       }
       v12::relay_poll(fake_now,false);
       if(pa_active){
         if(!initial){initial=v12::relay_retained_slot;first_train=v12::relay_map.path.node[1].train;}
         estimate_queued=true;v12::relay_poll(fake_now,false);
       }
       assert(!v12::fault);
     }
     assert(v12::relay_slots.verified==2&&v12::relay_startup_checked&&pa_active);
     if(which=="slot-startup-t4"){
       assert(v12::relay_retained_slot<=2&&rc7_can_extend(&v12::relay_map.path));
     }
     else if(which=="slot-startup-weak"||which=="slot-startup-foreign"){
       assert(v12::relay_retained_slot==initial&&v12::relay_map.path.node[1].train==first_train);
     }else assert(v12::relay_retained_slot!=initial);
     v12::r2_stop();step(8);assert(v12::r2_status().off_ack);
     puts("PASS actual native bounded startup scan/recheck, T4, strength/root fences and one mover");return 0;
   }
   // The legacy owner cases seed an already completed placement/recheck; the
   // startup cases above exercise both scans through the production owner.
   rc_slots_init(&v12::relay_slots,v12::relay_map.path.node[1].slot,0);
   v12::relay_retained_slot=v12::relay_map.path.node[1].slot;v12::relay_startup_checked=true;
#ifdef PTOB_N30
   if(which=="n30-admission-short-gap"||which=="n30-admission-hard-loss"){
     assert(v12::client.pending&&v12::client.start(fake_now));
     v12::joined_peer=v12::sync_identity=11;v12::joined_boot=22;
     v12::synced=true;v12::sync_handle=17;
     v12::anchor={true,11,22,1700000000000000000,fake_now,fake_now+500000,9,1,500,
                  fake_now+10000000};
     v12::relay_poll(fake_now,false);server_connect();
     const auto original=v12::relay_session.until;
     const auto cap=server_read();
     v12::Rc7Client child;
     assert(child.make_request(cap,300,400,1,fake_now,false));
     fake_now+=20000;fixture_parent_locked=false;
     if(which=="n30-admission-hard-loss")v12::sync_cleanup_requested=true;
     v12::relay_poll(fake_now,false);
     assert(!ext_active[1]&&!v12::relay_admission_locked);
     if(which=="n30-admission-hard-loss"){
       assert(!server_connected&&v12::relay_admissions==0);
       return 0;
     }
     assert(server_connected&&v12::relay_session.until==original);
     const auto repeated=server_read();
     assert(repeated.type==RC7_CAPABILITY&&repeated.next_challenge==cap.next_challenge&&
            rc7_path_same(&repeated.path,&cap.path));
     server_request(child.request);
     const auto pending=server_read();
     assert(pending.type==RC7_RESPONSE&&pending.nonce==child.request.nonce&&
            !pending.ready&&rc7_path_empty(&pending.path)&&!pending.source_expires_ns&&
            !pending.root_hi_ns&&!pending.publication_floor&&v12::relay_admissions==1);
     fake_now=original-1;
     assert(server_read().nonce==child.request.nonce);
     fake_now=original;
     os_mbuf bytes;ble_gatt_access_ctxt access{};access.op=BLE_GATT_ACCESS_OP_READ_CHR;access.om=&bytes;
     assert(v12::relay_access(33,0,&access,nullptr)==BLE_ATT_ERR_UNLIKELY&&bytes.bytes.empty());
     v12::relay_poll(fake_now,false);
     assert(!server_connected&&v12::relay_admissions==1);
     return 0;
   }
#endif
   if(which=="lock-startup"){
     fixture_parent_locked=false;v12::relay_poll(fake_now,false);
     assert(!ext_active[0]&&!ext_active[1]&&!pa_active&&!v12::relay_admission_locked);
     assert(!v12::relay_map.live(fake_now*20)&&v12::relay_admissions==0);
     assert(v12::relay_map.input(root,origin,nullptr,map,20000001,1,fake_now*20,0,v12::provision.identity,44,v12::provision.group));
     fixture_parent_locked=true;v12::relay_poll(fake_now,false);
     assert(ext_active[1]&&!pa_active&&!ext_active[0]);
     v12::Rc7Client child;const auto response=child_request(child,300,80000);
     assert(!response.ready&&v12::relay_admissions==1);
     fake_now+=16000;v12::relay_poll(fake_now,false);assert(pa_active&&ext_active[0]);
     v12::r2_stop();step(6);assert(v12::r2_status().off_ack);
     puts("PASS startup and live-but-unlocked parent stay silent; lock enables admission before PA demand");return 0;
   }
   if(which=="demand-idle"){
     v12::relay_data_dirty=v12::relay_cap_dirty=true;v12::relay_poll(fake_now,false);
     fake_now+=16000;v12::relay_poll(fake_now,false);
     assert(!pa_active&&!ext_active[0]&&!v12::periodic_tx::tx_installed&&ext_active[1]);
     assert(v12::relay_admissions==0&&v12::relay_map.live(fake_now*20));
     server_connect();const auto cap=server_read();assert(!cap.publishing&&cap.path.depth==1);
     v12::r2_stop();step(6);assert(v12::r2_status().off_ack);
     puts("PASS live upstream map alone cannot start a relay stream; request discovery remains available");return 0;
   }
   if(which.rfind("demand-",0)==0){
     assert(v12::client.pending&&v12::client.start(fake_now));
     v12::relay_data_dirty=v12::relay_cap_dirty=true;v12::relay_poll(fake_now,false);
     const auto original=v12::relay_map.original20,phase=v12::relay_map.phase.original20();
     const auto upstream_map=v12::relay_map.map.tick;const auto scope_epoch=v12::periodic_rx::capture_epoch;
     v12::Rc7Client first_child,second_child;const auto admitted_at=fake_now;
     auto response=child_request(first_child,300,80000,which=="demand-bad-tag");
     if(which=="demand-bad-tag"){
       assert(!v12::relay_demand_live(fake_now)&&!pa_active&&!ext_active[0]&&ext_active[1]);
       assert(!v12::relay_admissions&&v12::relay_refused==1&&!v12::fault);
     }else{
       assert(!response.ready&&v12::relay_demand_live(fake_now)&&v12::relay_admissions==1);
#ifdef PTOB_W12_PORTRAIT
       assert(v12::packet_lamps.mask(fake_now)&(1u<<unsigned(w12::PacketLamp::JoinRx)));
       assert(!v12::relay_children[0].shown_grant_until);
       assert(!(v12::packet_lamps.mask(fake_now)&(1u<<unsigned(w12::PacketLamp::GrantTx))));
#endif
       if(which=="demand-start-expiry")start_advance_us=80000;
       if(which=="demand-start-lock-loss")start_drop_lock=true;
       fake_now+=16000;v12::relay_poll(fake_now,false);
       if(which=="demand-start-expiry"){
         assert(!pa_active&&!ext_active[0]&&!v12::periodic_tx::tx_installed&&!v12::fault);
       }else if(which=="demand-start-lock-loss"){
         assert(pa_active&&ext_active[0]&&v12::relay_data_dirty&&v12::relay_demand_live(fake_now));
         v12::relay_poll(fake_now,false);rc7_packet p{};
         assert(!rc7_decode(&p,pa_wire.data(),190,&v12::relay_map.path,&v12::provision.group)&&!p.count);
         assert(!v12::relay_map.ready(fake_now*20)&&pa_active&&!v12::fault);
       }else{
         assert(pa_active&&ext_active[0]&&v12::periodic_tx::tx_installed);
         estimate_queued=true;v12::relay_poll(fake_now,false);assert(v12::relay_map.ready(fake_now*20));
         const auto train=v12::relay_map.path.node[1].train,publication=v12::relay_map.publication;
         if(which=="demand-activate"){
           response=child_request(first_child,300,80000);assert(response.ready&&first_child.bind(response,fake_now,fake_now*20));
#ifdef PTOB_W12_PORTRAIT
           assert(v12::packet_lamps.mask(fake_now)&(1u<<unsigned(w12::PacketLamp::JoinRx)));
           assert(v12::packet_lamps.mask(fake_now)&(1u<<unsigned(w12::PacketLamp::GrantTx)));
           assert(v12::relay_children[0].shown_grant_until==fake_now+80000);
#endif
           assert(v12::relay_map.path.node[1].train==train&&v12::relay_map.publication==publication);
         }else if(which=="demand-multiple"){
           child_request(second_child,500,160000);assert(v12::relay_admissions==2);
           fake_now=admitted_at+80000;v12::relay_poll(fake_now,false);
           assert(pa_active&&v12::relay_demand_live(fake_now)&&v12::relay_map.path.node[1].train==train);
           fake_now=admitted_at+176000;v12::relay_poll(fake_now,false);
           assert(!pa_active&&!ext_active[0]&&!v12::periodic_tx::tx_installed);
         }else if(which=="demand-renewal"){
           fake_now=admitted_at+60000;response=child_request(first_child,300,80000);assert(response.ready);
           fake_now=admitted_at+80000;v12::relay_poll(fake_now,false);
           assert(pa_active&&v12::relay_map.path.node[1].train==train&&v12::relay_map.publication==publication);
           fake_now=admitted_at+140000;v12::relay_poll(fake_now,false);
           assert(!pa_active&&!ext_active[0]&&!v12::periodic_tx::tx_installed);
         }else{
           fake_now=admitted_at+79999;v12::relay_poll(fake_now,false);assert(pa_active);
           if(which=="demand-queue-expiry"){
             queue_advance_us=2;v12::relay_data_dirty=true;v12::relay_poll(fake_now,false);
           }else{
             fake_now=admitted_at+80000;estimate_queued=true;
             if(which=="demand-stop-failure")pa_stop_rc=BLE_HS_EBUSY;
             if(which=="demand-hook-failure")tx_stop_denied=true;
             if(which=="demand-stop-deadline")stop_advance_us=2000000;
             if(which=="demand-late-expiry")fake_now+=2000000;
             v12::relay_poll(fake_now,false);
           }
           if(which=="demand-stop-failure"||which=="demand-hook-failure"||which=="demand-stop-deadline"||which=="demand-late-expiry"){
             assert(v12::fault);
             if(which=="demand-stop-failure")assert(pa_active&&v12::api_errors==1);
             if(which=="demand-hook-failure")assert(v12::periodic_tx::tx_installed);
             puts("PASS failed or late demand drain retains a hard fault and owned resources");return 0;
           }
           assert(!pa_active&&!ext_active[0]&&!v12::periodic_tx::tx_installed&&!estimate_queued);
           assert(v12::relay_map.valid&&v12::relay_map.path.node[1].train==train+1&&!v12::relay_map.publication);
           assert(!v12::relay_map.ready(fake_now*20)&&!v12::relay_map.sent[0].publication);
           v12::relay_poll(fake_now,false);assert(ext_active[1]);server_connect();const auto idle=server_read();
           assert(!idle.publishing&&idle.path.depth==1);server_disconnect();v12::relay_poll(fake_now,false);
           if(which=="demand-restart"){
             response=child_request(first_child,300,80000);assert(!response.ready);
             fake_now=(v12::relay_start20+19)/20;v12::relay_poll(fake_now,false);
             assert(pa_active&&v12::relay_map.path.node[1].train==train+1&&!v12::relay_map.ready(fake_now*20));
             estimate_queued=true;v12::relay_poll(fake_now,false);assert(v12::relay_map.ready(fake_now*20));
           }
         }
       }
     }
     assert(v12::relay_map.original20==original&&v12::relay_map.phase.original20()==phase&&v12::relay_map.map.tick==upstream_map);
     assert(v12::periodic_rx::capture_epoch==scope_epoch&&v12::client.running&&!v12::client.stopping&&!v12::closing&&!v12::fault);
     v12::r2_stop();step(6);assert(v12::r2_status().off_ack&&!v12::relay_demand_live(fake_now));
     puts("PASS authenticated demand controls only downstream publication; idle discovery/upstream history remain; original stop gate holds");return 0;
   }
   // Existing radio/queue/fault cases model a stream with already admitted
   // downstream demand. Actual request-driven activation is checked above.
   v12::relay_children[0].id=301;v12::relay_children[0].demand.local_boot=44;
   v12::relay_children[0].demand.deadline=fake_now+RC_DYNAMIC_LEASE_US;
   v12::relay_data_dirty=v12::relay_cap_dirty=true;v12::relay_poll(fake_now,false);fake_now+=16000;v12::relay_poll(fake_now,false);
   assert(pa_active&&ext_active[0]&&v12::periodic_tx::tx_installed);estimate_queued=true;v12::relay_poll(fake_now,false);
   assert(v12::relay_map.ready(fake_now*20)&&v12::relay_selected==1);
#ifdef PTOB_N30
   if(which=="n30-admission-ready-loss"){
     assert(v12::client.pending&&v12::client.start(fake_now));
     v12::joined_peer=v12::sync_identity=11;v12::joined_boot=22;
     v12::synced=true;v12::sync_handle=17;
     v12::anchor={true,11,22,1700000000000000000,fake_now,fake_now+500000,9,1,500,
                  fake_now+10000000};
     v12::Rc7Client child;server_connect();const auto cap=server_read();
     assert(child.make_request(cap,300,400,1,fake_now,false));
     server_request(child.request);
     assert(server_read().ready&&v12::relay_session.timed_reply);
     fake_now+=20000;fixture_parent_locked=false;v12::relay_poll(fake_now,false);
     assert(!server_connected&&v12::relay_admissions==1&&pa_active);
     server_unadmitted();
     return 0;
   }
#endif
#ifdef PTOB_W12_BLE_RECOVERY
   if(which.rfind("running-admission-",0)==0){
     v12::Rc7Client child;server_connect();const auto cap=server_read();
     assert(child.make_request(cap,300,400,1,fake_now,false));
     const auto deadline=v12::relay_session.until;
     const bool permission_gap=which=="running-admission-permission-gap";
     if(permission_gap){
       fake_now=origin.expires/1000;
       assert(!v12::relay_map.live(fake_now*20));
     }
     v12::relay_map.sent[0]={};v12::relay_map.sent[1]={};
     server_request(child.request);
     assert(server_read().type==RC7_CAPABILITY&&!v12::relay_admissions);
     assert(v12::relay_session.until==deadline&&pa_active);
     if(which=="running-admission-recovered"||permission_gap){
       fake_now+=62500;
       if(permission_gap){
         const uint64_t ns=fake_now*1000;
         origin.issued=ns;origin.expires=ns+1650000000;origin.frame=ns/62500000*62500000;
         map={fake_now*20,int64_t(ns),0,0,origin.utc_offset};
         assert(v12::relay_map.input(root,origin,nullptr,map,fake_now*20,1,fake_now*20,0,
           v12::provision.identity,44,v12::provision.group));
         // Queue the fresh original before supplying its TX observation.
         v12::relay_data_dirty=true;v12::relay_poll(fake_now,false);fake_now+=40;
       }
       estimate_queued=true;v12::relay_poll(fake_now,false);
       v12::relay_poll(fake_now,false);
       assert(server_read().ready&&v12::relay_admissions==1);
     }else{
       fake_now+=625000;v12::relay_poll(fake_now,false);
       const auto pending=server_read();
       assert(pending.type==RC7_RESPONSE&&!pending.ready&&v12::relay_admissions==1);
       assert(!pending.root_hi_ns&&!pending.source_expires_ns);
     }
     assert(v12::relay_session.until==deadline&&pa_active);
     assert(child.pending_backoff()==1000000&&child.pending_backoff()==2000000);
     assert(child.pending_backoff()==4000000&&child.pending_backoff()==8000000&&child.pending_backoff()==8000000);
     auto replacement=cap;++replacement.sender_boot;++replacement.next_challenge;
     assert(child.make_request(replacement,300,400,2,fake_now,false)&&child.pending_backoff()==1000000);
     puts("PASS bounded live-train admission deferral and per-peer-boot PENDING retry");return 0;
   }
#endif
   if(which=="tx-observation"||which=="provisional-output"){
     auto count=[](){unsigned n=0;for(const auto& q:v12::diagnostic_records)if(q.kind==23)++n;return n;};
     auto last=[]()->const v12::Report&{for(auto q=v12::diagnostic_records.rbegin();q!=v12::diagnostic_records.rend();++q)if(q->kind==23)return *q;assert(false);return v12::diagnostic_records[0];};
     auto le=[](const uint8_t* p,unsigned n){uint64_t x=0;for(unsigned i=0;i<n;i++)x|=uint64_t(p[i])<<(8*i);return x;};
     assert(!count()); // No selected-success evidence outside an actualcapture.
     v12::fixture_log_status.capture_active=true;v12::fixture_log_status.capture_id=11;
     for(unsigned i=0;i<15;i++){fake_now+=100;estimate_queued=true;v12::relay_poll(fake_now,false);}
     assert(estimate_event==16&&count()==1);const auto q=last();const auto correction=v12::relay_map.sent[0];
     assert(q.length==184&&q.bytes[0]==1&&q.bytes[1]==2&&q.bytes[2]==12&&q.bytes[3]==5);
     assert(le(q.bytes+4,2)==16&&le(q.bytes+8,4)==correction.publication&&le(q.bytes+12,4)==correction.generation);
     assert(le(q.bytes+44,8)==v12::provision.identity&&le(q.bytes+52,8)==44&&le(q.bytes+60,8)==11&&le(q.bytes+68,8)==22);
     assert(le(q.bytes+76,8)==fake_now*20-800&&le(q.bytes+84,8)==fake_now*20&&le(q.bytes+92,8)==fake_now*20-20&&le(q.bytes+100,8)==fake_now*20);
     assert(le(q.bytes+108,8)==correction.tx_ns&&le(q.bytes+116,8)==fake_now*20&&le(q.bytes+28,4)==0x12345&&le(q.bytes+40,4)==UINT32_MAX);
     assert(le(q.bytes+124,8)==map.tick&&le(q.bytes+148,8)==v12::relay_map.original20&&le(q.bytes+164,8)==origin.issued&&le(q.bytes+172,8)==origin.expires);
     for(unsigned i=0;i<16*60;i++){fake_now+=100;estimate_queued=true;v12::relay_poll(fake_now,false);}
     assert(count()==60&&!v12::relay_tx_capture_left);
     v12::fixture_log_status.capture_id=12;
     for(unsigned i=0;i<16;i++){fake_now+=100;estimate_queued=true;v12::relay_poll(fake_now,false);}
     assert(count()==61&&v12::relay_tx_capture_left==59);
     v12::fixture_log_status.capture_active=false;
     for(unsigned i=0;i<16;i++){fake_now+=100;estimate_queued=true;v12::relay_poll(fake_now,false);}
     assert(count()==61&&v12::relay_tx_capture_left==59);
     unsigned companions=0;
     for(const auto& row:v12::diagnostic_records)if(row.kind==24){
       ++companions;assert(row.length==160&&row.bytes[0]==4);
       for(unsigned i=0;i<4;i++)assert(le(row.bytes+128+8*i,8)==le(row.bytes+56,8)-3+2*i);
       assert(le(row.bytes+124,4)==uint32_t(map.receiver_phase_ns));
       const unsigned offset=which=="provisional-output"?47000:0;
       const unsigned applied=offset?offset:40000;
       assert(le(row.bytes+64,8)+applied==le(row.bytes+72,8)&&le(row.bytes+20,4)==offset&&le(row.bytes+80,8)==unsigned(offset!=0));
       assert(le(row.bytes+96,8)==le(row.bytes+56,8)+800&&le(row.bytes+104,8)==le(row.bytes+64,8)+40000);
       assert(le(row.bytes+112,4)==40000&&le(row.bytes+116,4)==applied-40000&&le(row.bytes+120,4)==applied);
       assert(le(row.bytes+24,8)==v12::provision.identity&&le(row.bytes+32,8)==44);
       assert(le(row.bytes+88,8)==11||le(row.bytes+88,8)==12);
     }
     assert(companions==count());
     assert(!v12::fault&&pa_active&&v12::relay_map.ready(fake_now*20));
     v12::r2_stop();step(6);assert(v12::r2_status().off_ack);
     puts("PASS actualproduction successfulTXobservation: exactfrozen correction/source/publisher/event/cookie/bracket; event1of16; captureonly60budget/pernewcapture reset; noRF/timinggatechange; originalstop");return 0;
   }

   if(which.rfind("hold-",0)==0){
     assert(v12::client.pending&&v12::client.start(fake_now));
#ifdef PTOB_W12_LORA_RX
     v12::joined_peer=v12::sync_identity=11;v12::joined_boot=22;
     v12::synced=true;v12::sync_handle=17;
     v12::anchor={true,11,22,1700000000000000,fake_now,fake_now+500000,9,1,500,
                  fake_now+90000000};
#endif
     const auto original=v12::relay_map.original20,upstream_map=v12::relay_map.map.tick;
     const auto epoch=v12::periodic_rx::capture_epoch,train=v12::relay_map.path.node[1].train;
     const auto demand=v12::relay_demand_until(),lost_at=fake_now;
     if(which=="hold-withdrawal"){
       const auto path=v12::relay_map.path;
       v12::changed_scope(fake_now,v12::G1Reason::PeriodicScope,false,v12::G1ParentReason::Manual);
       assert(v12::final_notice.deadline && !v12::relay_map.valid);
       v12::relay_close(fake_now);assert(pa_active && !v12::fault && v12::final_notice.queued);
       rc7_receiver bound{};bound.path=path;bound.clock.bound=true;bound.clock.context_until=UINT64_MAX;
       assert(withdrawal_receive(pa_wire.data(),pa_wire.size(),&bound,1,&v12::provision.group));
       const auto limit=v12::final_notice.deadline;
       fake_now=limit;v12::relay_close(fake_now);
       assert(!pa_active&&!v12::final_notice.deadline&&!v12::fault);
       puts("PASS manual scope retirement withdrew local authority, queued authenticated terminal PA on old train, released it at original bounded notice deadline");return 0;
     }
     if(which=="hold-drain-deadline"||which=="hold-inflight-admission"||
        which=="hold-inflight-ready"){
       server_connect();server_slow=true;
     }
     const auto session_until=v12::relay_session.until;
     if(which=="hold-queue-loss"){queue_drop_lock=true;v12::relay_data_dirty=true;}
     else fixture_parent_locked=false;
     v12::relay_poll(fake_now,false);
     if(which=="hold-queue-loss"){
       assert(v12::relay_data_dirty);v12::relay_poll(fake_now,false);
     }
     assert(pa_active&&ext_active[0]&&v12::periodic_tx::tx_installed);
#ifdef PTOB_W12_LORA_RX
     assert(!v12::relay_admission_locked&&!ext_active[1]);
#else
     assert(v12::relay_admission_locked);
#endif
     assert(v12::relay_demand_until()==demand&&!v12::fault);
     assert(!v12::relay_map.ready(fake_now*20)&&!v12::relay_map.sent[0].publication);
     rc7_packet standby{};assert(!rc7_decode(&standby,pa_wire.data(),190,&v12::relay_map.path,&v12::provision.group)&&!standby.count);
     const auto deadline=v12::relay_hold.deadline();assert(deadline==lost_at+30000000);
     assert(v12::relay_map.path.node[1].train==train&&v12::relay_map.original20==original&&
       v12::relay_map.map.tick==upstream_map&&v12::periodic_rx::capture_epoch==epoch&&v12::client.running);
     auto recover=[&](){
       map.tick=fake_now*20;map.epoch=fake_now*1000;origin.issued=uint64_t(map.epoch);origin.expires=origin.issued+1650000000;
       assert(v12::relay_map.input(root,origin,nullptr,map,fake_now*20,1,fake_now*20,0,v12::provision.identity,44,v12::provision.group));
       fixture_parent_locked=true;v12::relay_data_dirty=true;v12::relay_poll(fake_now,false);
     };
     if(which=="hold-transient"){
       fake_now+=1000000;recover();assert(pa_active&&ext_active[0]&&v12::relay_demand_until()==demand);
       fake_now+=40;estimate_queued=true;v12::relay_poll(fake_now,false);assert(v12::relay_map.ready(fake_now*20));
       assert(v12::relay_map.path.node[1].train==train);
#ifdef PTOB_W12_LORA_RX
       assert(!v12::relay_hold.deadline());
#else
       assert(v12::relay_hold.deadline()==deadline);
#endif
     }else if(which=="hold-inflight-admission"||which=="hold-inflight-ready"){
       assert(!v12::relay_session.terminating&&v12::relay_session.until==session_until);
       const auto cap=server_read();
       v12::Rc7Client child;
       assert(child.make_request(cap,500,600,1,fake_now,false));
       auto saw_reply=[](uint8_t stage){
         for(const auto& row:v12::diagnostic_records)
           if(row.kind==26&&row.bytes[1]==stage)return true;
         return false;
       };
       v12::fixture_log_status.capture_active=true;
       server_request(child.request);
       assert(!v12::relay_session.replied&&server_read().type==RC7_CAPABILITY);
#if defined(PTOB_W12_BLE_RECOVERY) && defined(PTOB_W12_LORA_RX)
       const auto request_until=v12::relay_session.request_until;
       assert(request_until==lost_at+900000&&request_until<session_until);
#else
       const auto request_until=session_until-200000;
#endif
#ifdef PTOB_W12_LORA_RX
       v12::anchor.until=session_until;
#endif
       if(which=="hold-inflight-ready"){
         fake_now+=300000;
         recover();
         fake_now+=40;estimate_queued=true;v12::relay_poll(fake_now,false);
         fake_now+=100;v12::relay_poll(fake_now,false);
         const auto ready=server_read();
         assert(ready.type==RC7_RESPONSE&&ready.ready&&ready.nonce==child.request.nonce);
         assert(ready.source_expires_ns==origin.expires&&v12::relay_session.until==session_until);
         assert(saw_reply(1)&&saw_reply(2));
         puts("PASS fresh correction replaces CAP with READY on the original authenticated ACL");
         return 0;
       }
       fake_now+=250000;
       v12::relay_poll(fake_now,false);
       assert(server_read().type==RC7_CAPABILITY);
       fake_now=request_until;
       v12::relay_poll(fake_now,false);
       const auto pending=server_read();
       assert(pending.type==RC7_RESPONSE&&!pending.ready&&rc7_path_empty(&pending.path));
       assert(pending.challenge==child.request.challenge&&pending.nonce==child.request.nonce);
       assert(!pending.source_expires_ns&&!v12::relay_map.ready(fake_now*20));
       assert(saw_reply(1)&&saw_reply(3));
       assert(!v12::relay_session.terminating&&v12::relay_session.until==session_until);
       v12::synced=false;
       v12::relay_poll(fake_now,false);
       assert(v12::relay_session.terminating&&v12::relay_session.until==session_until);
       puts("PASS same-PA permission loss retains exact ACL, returns authenticated PENDING and closes on PA loss");
       return 0;
     }else if(which=="hold-management"){
       v12::Rc7Client child;const auto reply=child_request(child,500,80000);
       assert(!reply.ready&&v12::relay_admissions==1&&pa_active&&!v12::relay_map.ready(fake_now*20));
       assert(v12::relay_demand_until()==demand&&v12::relay_hold.deadline()==deadline);
     }else if(which=="hold-lease-expiry"){
       v12::relay_children[0].demand.deadline=fake_now+80000;
       fake_now+=80000;v12::relay_poll(fake_now,false);
       assert(!pa_active&&!ext_active[0]&&!v12::periodic_tx::tx_installed&&!v12::relay_demand_live(fake_now));
     }else if(which=="hold-scope"){
       v12::relay_fence();v12::relay_poll(fake_now,false);
       assert(!pa_active&&!ext_active[0]&&!ext_active[1]&&!v12::relay_demand_live(fake_now)&&!v12::relay_hold.deadline());
     }else if(which=="hold-drain-deadline"){
       // Quality hold never extends the independently admitted two-second ACL.
       const auto until=v12::relay_session.until;fake_now=until;v12::relay_poll(fake_now,false);
       const auto drain=v12::relay_session.drain;assert(drain==until+2000000&&drain<deadline);
       fake_now=drain-1;v12::relay_poll(fake_now,false);assert(!v12::fault&&v12::relay_session.drain==drain);
       fake_now=drain;v12::relay_poll(fake_now,false);assert(v12::fault&&v12::relay_session.drain==drain);
       puts("PASS radio hold retains the original independent ACL drain deadline and late fault");return 0;
     }else if(which=="hold-expiry"||which=="hold-flapping"){
       auto expiry=deadline;
#ifdef PTOB_W12_LORA_RX
       constexpr unsigned recoveries=35;
#else
       constexpr unsigned recoveries=29;
#endif
       if(which=="hold-flapping")for(unsigned i=0;i<recoveries;i++){
         fake_now=lost_at+(i+1)*1000000;recover();fixture_parent_locked=false;v12::relay_poll(fake_now,false);
#ifdef PTOB_W12_LORA_RX
         expiry=fake_now+v12::Rc7RelayHold::HoldUs;
#endif
         assert(pa_active&&v12::relay_hold.deadline()==expiry&&v12::relay_demand_until()==demand);
       }
       fake_now=expiry-1;v12::relay_poll(fake_now,false);assert(pa_active);
       fake_now=expiry;v12::relay_poll(fake_now,false);
       assert(!pa_active&&!ext_active[0]&&!ext_active[1]&&!v12::periodic_tx::tx_installed);
       assert(!v12::relay_demand_live(fake_now)&&v12::relay_map.path.node[1].train==train+1);
     }
     v12::r2_stop();step(6);assert(v12::r2_status().off_ack);
     assert(!v12::relay_hold.deadline());
     puts("PASS bounded downstream hold retains train/demand, withdraws timing, and preserves hard expiry/stop/scope gates");return 0;
   }
   if(which=="incoming-capacity"){
     assert(v12::client.pending&&v12::client.start(fake_now));
     // The first admitted slave still owns its original deadline. A distinct
     // second handle must enter worker quarantine, without replacing it.
     v12::relay_session.handle=34;v12::relay_session.address=child_address;
     v12::relay_session.until=fake_now+1000000;
     const auto original=v12::relay_session.until;server_late_connect();
     assert(!v12::fault&&v12::relay_quarantined[0]==33&&v12::relay_session.handle==34);
     assert(v12::relay_session.until==original&&v12::relay_admission_overlaps==1);
     const auto deadline=v12::relay_quarantine_until[0];fake_now+=1000;server_late_connect();
     assert(!v12::fault&&v12::relay_quarantine_until[0]==deadline&&v12::relay_session.until==original);
     server_disconnect();assert(!v12::relay_quarantine_owned()&&v12::relay_session.handle==34);
     puts("PASS distinct incoming slave capacity is refused without replacing the admitted owner");return 0;
   }
   if(which=="duplicate-active"){
     assert(v12::client.pending&&v12::client.start(fake_now));server_connect();
     const auto generation=v12::relay_generation;const auto challenge=v12::relay_challenge;
     const auto until=v12::relay_session.until;const auto errors=v12::api_errors;
     fake_now+=1000;server_late_connect();
     assert(!v12::fault&&v12::api_errors==errors&&v12::relay_session.handle==33);
     assert(v12::relay_generation==generation&&v12::relay_challenge==challenge&&v12::relay_session.until==until);
     assert(!v12::relay_quarantine_owned());server_disconnect();
     puts("PASS exact duplicate incoming CONNECT cannot create a second owner, challenge or lifetime");return 0;
   }
   if(which.rfind("overlap-",0)==0){
     // An active upstream admission is followed by a delayed successful slave
     // ACL after CAP stop. The existing periodic train must remain owned.
     assert(v12::client.pending&&v12::client.start(fake_now));
     v12::relay_pause_cap();assert(!ext_active[1]);v12::peer.connecting=true;
     v12::peer.identity=55;v12::peer.incarnation=1;v12::peer.attempt_until=fake_now+2000000;
     const auto errors=v12::api_errors;const auto admissions=v12::relay_admissions;
     if(which=="overlap-alias"){v12::peer.connecting=false;v12::peer.handle=33;}
     if(which=="overlap-invalid-descriptor")server_find_rc=BLE_HS_ENOTCONN;
     if(which=="overlap-wrong-role")server_role=BLE_GAP_ROLE_MASTER;
     if(which=="overlap-client-stopped")v12::client.running=false;
     if(which=="overlap-client-stopping")v12::client.stop(fake_now);
     if(which=="overlap-stop-pending")v12::stop_pending=true;
     const bool hard=which=="overlap-alias"||which=="overlap-invalid-descriptor"||which=="overlap-wrong-role"||
       which=="overlap-client-stopped"||which=="overlap-client-stopping"||which=="overlap-stop-pending";
     server_late_connect();const auto deadline=v12::relay_quarantine_until[0];
     assert(v12::relay_quarantined[0]==33&&deadline==fake_now+2000000);
     const auto& witness=v12::diagnostic_records.back();
     assert(witness.kind==22&&witness.length==64&&witness.bytes[0]==1&&witness.bytes[1]==1&&witness.handle==33);
     assert(witness.bytes[2]==uint8_t(hard?3:2));
     assert(witness.bytes[27]==uint8_t(which=="overlap-client-stopped"?8:which=="overlap-client-stopping"?11:which=="overlap-stop-pending"?13:9));
     assert(r2_group_get(witness.bytes+32,8)==deadline&&r2_group_get(witness.bytes+56,8)==55);
     assert((r2_group_get(witness.bytes+14,2)&(3u<<12))==(3u<<12)); // Newly quarantined, original deadline.
     if(which=="overlap-invalid-descriptor")assert(r2_group_get(witness.bytes+6,4)==BLE_HS_ENOTCONN&&witness.bytes[3]==255);
     else assert(r2_group_get(witness.bytes+6,4)==0&&witness.bytes[3]==server_role);
     assert(!v12::relay_acl_available());server_unadmitted();
     if(hard){
       assert(v12::fault&&v12::api_errors==errors+1&&v12::first_fault_site==2);
       assert(!v12::relay_admission_overlaps&&!v12::relay_admissions);
       puts("PASS malformed or aliased incoming owner remains a hard fault with no admission");return 0;
     }
     assert(!v12::fault&&v12::api_errors==errors&&v12::relay_admission_overlaps==1&&
       v12::relay_refused==1&&v12::relay_admissions==admissions);
     if(which=="overlap-fast"||which=="overlap-enotconn"){
       if(which=="overlap-enotconn")server_terminate_rc=BLE_HS_ENOTCONN;
       v12::relay_poll(fake_now,true);
       assert(!v12::fault&&v12::api_errors==errors&&!v12::relay_quarantine_owned()&&!server_connected);
       assert(server_terminate_calls==1&&!ext_active[1]&&pa_active&&ext_active[0]);
       assert(v12::relay_quarantine_until[0]==0&&v12::relay_acl_available());
       v12::peer={};v12::relay_poll(fake_now,false);assert(ext_active[1]);
     }else{
       server_slow=true;v12::relay_poll(fake_now,true);
       assert(server_terminate_calls==1&&v12::relay_quarantine_sent[0]&&v12::relay_quarantine_owned());
       // Upstream completion alone cannot restart CAP or another outgoing ACL.
       v12::peer={};v12::relay_poll(fake_now,false);assert(!ext_active[1]);
       const auto calls=connected;v12::Discovery d{};d.address=v12::canonical(55);d.at=fake_now;
       v12::connect(d,55,fake_now);assert(connected==calls&&!v12::peer.connecting&&!ext_active[1]);
       server_unadmitted();assert(v12::relay_quarantine_until[0]==deadline);
       if(which=="overlap-duplicate"){
         fake_now+=1000;server_late_connect();
         assert(!v12::fault&&v12::api_errors==errors&&v12::relay_admission_overlaps==1);
         assert(v12::relay_quarantine_until[0]==deadline&&server_terminate_calls==1);
         server_unadmitted();server_disconnect();v12::relay_poll(fake_now,false);
         puts("PASS duplicate quarantined CONNECT preserves original owner and deadline without authority");return 0;
       }
       fake_now=deadline-1;
       // Keep the parent physically fresh while testing the independent ACL
       // deadline. A stale source must now stop the downstream advertisements.
       const auto ns=fake_now*1000;origin.issued=ns;origin.expires=ns+1650000000;origin.frame=ns/62500000*62500000;
       map={fake_now*20,int64_t(ns),0,0,origin.utc_offset};
       assert(v12::relay_map.input(root,origin,nullptr,map,fake_now*20,1,fake_now*20,0,v12::provision.identity,44,v12::provision.group));
       v12::relay_poll(fake_now,false);
       assert(!v12::fault&&v12::api_errors==errors&&v12::relay_quarantine_owned()&&
         v12::relay_quarantine_until[0]==deadline&&server_terminate_calls==1&&!ext_active[1]);
       if(which=="overlap-deadline"||which=="overlap-late-disconnect"){
         fake_now=deadline;
         if(which=="overlap-late-disconnect")server_disconnect();else v12::relay_poll(fake_now,false);
         assert(v12::fault&&v12::api_errors==errors+1&&v12::relay_quarantine_timeouts==1);
         assert(v12::first_error_api==v12::R2Api::Disconnect&&v12::first_error_rc==BLE_HS_ETIMEOUT);
         if(which=="overlap-deadline"){
           assert(v12::relay_quarantine_owned()&&v12::relay_quarantine_until[0]==deadline);
           v12::relay_poll(fake_now,false);assert(v12::relay_quarantine_timeouts==1);
           server_disconnect();assert(!v12::relay_quarantine_owned()&&v12::relay_quarantine_timeouts==1);
         }
         server_unadmitted();puts("PASS original incoming ACL 2s deadline is strict with one timeout and retained fault");return 0;
       }
       assert(which=="overlap-slow");server_disconnect();v12::relay_poll(fake_now,false);
       assert(!v12::relay_quarantine_owned()&&v12::relay_acl_available()&&ext_active[1]);
     }
     assert(!v12::fault&&v12::api_errors==errors&&pa_active&&ext_active[0]&&v12::periodic_tx::tx_installed);
     assert(v12::relay_admissions==admissions&&!v12::relay_quarantine_timeouts);
     v12::r2_stop();step(6);assert(v12::r2_status().off_ack);
     assert(v12::client.completed_us<v12::client.stop_deadline_us);
     puts("PASS healthy upstream overlap denied authority and drained in sole worker without interrupting PA");return 0;
   }
   if(which=="queue-trace"){
     const auto attempts=v12::relay_queue_diagnostic.attempts,queued=v12::relay_queue_diagnostic.queued;
     queue_busy=true;v12::relay_data_dirty=true;fake_now+=2000;v12::relay_poll(fake_now,false);
     fake_now+=100000;v12::relay_poll(fake_now,false);
     const auto& q=v12::relay_queue_diagnostic;
     assert(q.busy==2&&q.max_busy_us==100000&&q.prepared==2&&q.current==1&&q.queued==queued);
     queue_busy=false;queue_advance_us=10000;v12::relay_poll(fake_now,false);
     assert(q.attempts==attempts+3&&q.queued==queued+1&&q.last_us==10000&&q.max_us==10000&&!q.busy_since);
     fake_now+=1000000;v12::relay_poll(fake_now,false);const auto& row=v12::diagnostic_records.back();
     assert(row.length==173&&row.bytes[0]==4);
     assert(r2_group_get(row.bytes+109+7*4,4)==100000&&r2_group_get(row.bytes+109+8*4,4)==2);
     assert(!v12::relay_map.ready(fake_now*20)&&pa_active&&ext_active[0]&&ext_active[1]);v12::r2_stop();step(6);assert(v12::r2_status().off_ack);
     puts("PASS bounded worker queue trace distinguishes BUSY duration from successful public API latency without extending source");return 0;
   }
   if(which=="context-withdraw"){
     v12::relay_fence();v12::relay_poll(fake_now,false);
     assert(!pa_active&&!ext_active[0]&&!v12::periodic_tx::tx_installed&&!v12::relay_map.valid);
     v12::r2_stop();step(6);assert(v12::r2_status().off_ack);
     puts("PASS full scope withdrawal still stops PA and restores TX owner");return 0;
   }
   if(which=="queue-local-expiry"||which=="queue-inherited-expiry"||which=="queue-envelope-expiry"||which=="queue-invariant"){
     const auto train=v12::relay_map.path.node[1].train;
     if(which=="queue-local-expiry")fake_now=1499999;
     else if(which=="queue-inherited-expiry")fake_now=1399999;
     else if(which=="queue-envelope-expiry")fake_now=1099999;
     queue_wrong_publication=which=="queue-invariant";queue_advance_us=2;
     assert(v12::relay_map.live(fake_now*20));v12::relay_data_dirty=true;v12::relay_poll(fake_now,false);
     assert(v12::api_errors==0&&v12::fault==queue_wrong_publication);
     if(queue_wrong_publication)assert(!pa_active&&!ext_active[0]&&!v12::periodic_tx::tx_installed&&!v12::relay_map.valid);
     else{
       assert(pa_active&&ext_active[0]&&ext_active[1]&&v12::periodic_tx::tx_installed&&v12::relay_map.valid);
       assert(!v12::relay_map.live(fake_now*20)&&!v12::relay_map.ready(fake_now*20)&&!v12::relay_map.sent[0].publication);
       assert(v12::relay_map.publication&&v12::relay_map.path.node[1].train==train&&v12::relay_demand_live(fake_now));
       assert(v12::relay_data_dirty);v12::relay_poll(fake_now,false);
       rc7_packet standby{};assert(!rc7_decode(&standby,pa_wire.data(),190,&v12::relay_map.path,&v12::provision.group)&&!standby.count);
       map.tick=fake_now*20;map.epoch=fake_now*1000;origin.expires=uint64_t(map.epoch)+1000000000;
       assert(v12::relay_map.input(root,origin,nullptr,map,fake_now*20,1,fake_now*20,0,v12::provision.identity,44,v12::provision.group));
       v12::relay_data_dirty=true;v12::relay_poll(fake_now,false);assert(ext_active[1]&&pa_active);
       assert(v12::relay_map.path.node[1].train==train);
       assert(!v12::relay_map.ready(fake_now*20));fake_now+=40;estimate_queued=true;v12::relay_poll(fake_now,false);
       assert(v12::relay_map.ready(fake_now*20)&&v12::relay_map.path.node[1].train==train);
     }
     v12::r2_stop();step(6);assert(!v12::relay_owned()&&v12::client.completed_us<v12::client.stop_deadline_us);
     puts("PASS source expiry withdraws timing while retaining train/demand; fresh input restores timing; invariant failure stays hard fault");return 0;
   }
   if(which=="warm-budget-publisher"){
     const auto train=v12::relay_map.path.node[1].train;const auto calls=connected;
     const auto demand=v12::relay_demand_until();
     v12::admission_policy.acquired();v12::admission_policy.started(fake_now);v12::admission_policy.failed(fake_now,20000000);
     v12::active_poll(fake_now);
     assert(pa_active&&ext_active[0]&&ext_active[1]&&v12::periodic_tx::tx_installed);
     assert(v12::relay_map.path.node[1].train==train&&v12::relay_demand_until()==demand&&!v12::peer.connecting&&connected==calls&&!v12::fault);
     v12::r2_stop();step(6);assert(v12::r2_status().off_ack);
     puts("PASS warm retry budget does not pause capability advertising, PA publisher or retained demand");return 0;
   }
   server_connect();auto cap=server_read();assert(cap.publishing&&cap.path.depth==1);
   v12::Rc7Client child;assert(child.make_request(cap,300,400,9,fake_now,false));
   if(which=="small-mtu"){small_mtu=true;os_mbuf b;ble_gatt_access_ctxt c{};c.op=0;c.om=&b;assert(v12::relay_access(33,0,&c,nullptr));small_mtu=false;}
   if(which=="offset"){os_mbuf b;ble_gatt_access_ctxt c{};c.op=0;c.om=&b;c.offset=1;assert(v12::relay_access(33,0,&c,nullptr));}
   server_request(child.request,which=="bad-tag");
   if(which=="bad-tag"){assert(v12::relay_refused==1&&v12::relay_session.handle==UINT16_MAX&&!v12::fault);}
   else {const auto response=server_read();assert(response.ready&&response.path.depth==1&&response.publication_floor);
     assert(child.bind(response,fake_now,fake_now*20));assert(v12::relay_admissions==1);
     assert(child.lease_until==fake_now+response.lease_us);
     assert(child.renew_at==fake_now+response.lease_us/2);
     assert(!child.admission_due(child.renew_at-1,false,true));
     assert(child.admission_due(child.renew_at,false,true));
     if(which=="upstream-due"||which=="upstream-yield"){
       const auto lease=v12::relay_demand_until();
       if(which=="upstream-due"){
         v12::relay_poll(fake_now,true);
         assert(server_connected&&!v12::relay_session.terminating);
         assert(server_read().ready&&v12::relay_demand_until()==lease);
       }
       v12::relay_poll(fake_now,true,true);
       assert(!ext_active[1]&&!server_connected&&pa_active&&ext_active[0]);
       assert(v12::relay_demand_until()==lease);
     }
     if(which=="expired-source"){
       const auto train=v12::relay_map.path.node[1].train;fake_now+=500000;v12::relay_poll(fake_now,false);
       assert(pa_active&&ext_active[0]&&!ext_active[1]&&v12::relay_map.valid&&!v12::relay_map.ready(fake_now*20));
       assert(v12::relay_map.path.node[1].train==train&&v12::relay_demand_live(fake_now));
     }
     if(which=="late-drain"){server_slow=true;v12::r2_stop();step();const auto deadline=v12::close_until;fake_now=deadline+1;v12::r2_host_poll();assert(v12::fault&&!v12::snap.off_ack);puts("PASS native server late drain retained fault");return 0;}
   }
 }
 v12::r2_stop();step(6);assert(!v12::relay_owned()&&!pa_active&&!ext_active[0]&&!ext_active[1]&&v12::r2_status().off_ack);
 assert(v12::client.completed_us<v12::client.stop_deadline_us);
 puts("PASS native RC7 server callback/worker owner fixture");
}
