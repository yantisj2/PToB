// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Included in the serialized NimBLE worker. Only one of the RC and GM
// paths may own sets 0/1, the admission ACL or the controller probe.
namespace primary {
using hv4::gm::owner;
using hv4::gm::failure;
bool draining=false, exclusive=false, configured[2]{}, periodic_on=false;
bool exposed=false, completed=false;
uint64_t submitted=0, ended=0, last_update=0;
uint32_t publication=0;
int64_t offset=0;
uint64_t frame=0;
r2_relay_correction previous{};
hv4::gm::TxPhase tx_phase;

bool live_source(){
    return timely() && gm7_owner_output(&owner,micros());
}
bool owned(){return configured[0]||configured[1];}
void stop(){
    if(periodic_on){
        int rc=ble_gap_periodic_adv_stop(0);
        if(rc && rc!=BLE_HS_EALREADY){fault=true;return;}
        periodic_on=false;
    }
    if(configured[0] && !periodic_tx::stop()){fault=true;return;}
    for(unsigned i=0;i<2;++i)if(configured[i]){
        if(ble_gap_ext_adv_active(i)){
            int rc=ble_gap_ext_adv_stop(i);
            if(rc && rc!=BLE_HS_EALREADY){fault=true;continue;}
        }
        int rc=ble_gap_ext_adv_remove(i);
        if(!rc||rc==BLE_HS_ENOENT||rc==BLE_HS_EALREADY)configured[i]=false;
        else fault=true;
    }
}
int connection(ble_gap_event* e,void*){
    if(e->type==BLE_GAP_EVENT_CONNECT && !e->connect.status){
        const auto h=e->connect.conn_handle;
        ble_gap_conn_desc d{};
        if(!exclusive||!live_source()||peer.handle!=None||incarnation==UINT32_MAX||ble_gap_conn_find(h,&d)){
            ble_gap_terminate(h,BLE_ERR_REM_USER_CONN_TERM);
            return 0;
        }
        peer={};
        peer.handle=h;
        peer.incarnation=++incarnation;
        peer.address=d.peer_ota_addr;
        peer.request_at=micros();
        peer.exchange.until=peer.gatt_until=peer.request_at+1500000;
        peer.stage=1;
        peer.selection_reported=true;
    }else if(e->type==BLE_GAP_EVENT_DISCONNECT && e->disconnect.conn.conn_handle==peer.handle){
        peer={};
    }
    return 0;
}
W12_STACK_FRAME void reply(uint64_t now){
    if(peer.handle==None||peer.dead||peer.terminating||!peer.ready||peer.close_at)return;
    Incoming row{};
    if(!incoming.pop(row)||row.incarnation!=peer.incarnation)return;
    r2_join_record r{};
    if(row.length!=R2_GROUP_JOIN_BYTES||row.at>now||now-row.at>500000||
       r2_group_join_decode(&r,row.bytes,row.length,&provision.group)||
       !same_address(peer.address,canonical(r.sender))||r.receiver!=provision.identity||
       sequence==UINT64_MAX){failure=21;peer.dead=true;return;}
    auto& x=peer.exchange;
    if(r.kind==R2_JOIN_REQUEST && !peer.identity){
        if(nonce==UINT64_MAX||r2_group_join_begin(&x,true,provision.identity,r.sender,boot_id,++nonce,now)){
            failure=22;peer.dead=true;return;
        }
        peer.identity=r.sender;
    }
    if(!peer.identity||r2_group_join_receive(&x,&r,now)){failure=23;peer.dead=true;return;}
    x.control=false;
    r2_join_record out{};
#ifdef R2_TZ_WIRE
    if(now>=owner.source.sampled_us && now<owner.source.until_us)
        out.tz={2,hv4::central_minutes(owner.source.utc_us+(now-owner.source.sampled_us))};
    if(!r2_tz_valid(out.tz))out.tz=r2_tz_unknown();
#endif
    out.sender=provision.identity;out.receiver=peer.identity;
    out.sender_boot=boot_id;out.receiver_boot=x.peer_boot;
    out.client_nonce=x.remote_nonce;out.server_nonce=x.nonce;
    out.sequence=++sequence;out.created_us=now;out.echo_us=r.created_us;
    std::memcpy(out.name,provision.name,25);
    if(r.kind==R2_JOIN_REQUEST){
        out.kind=R2_JOIN_CHALLENGE;x.challenge_at=now;
    }else if(r.kind==R2_JOIN_PROOF && x.proved && live_source()){
        out.kind=R2_JOIN_ACCEPT;
        out.root=provision.identity;out.root_boot=boot_id;
        out.source_epoch=owner.scope.timing_epoch;out.publication=owner.scope.train;
        out.utc_us=owner.source.utc_us+(now-owner.source.sampled_us);
        out.remaining_us=uint32_t(owner.source.until_us-now);
        out.source_flags=1;out.source_bound_us=provision.map_bound_us;
    }else{peer.dead=true;return;}
    uint8_t bytes[R2_GROUP_JOIN_BYTES];
    const auto generation=peer.incarnation;
    if(r2_group_join_encode(bytes,&out,&provision.group)||!live_source()||
       ble_gattc_write_no_rsp_flat(peer.handle,peer.value,bytes,sizeof bytes)){
        failure=24;if(peer.incarnation==generation)peer.dead=true;return;
    }
    mark_lamp(PacketLamp::JoinRx,now);
    mark_lamp(PacketLamp::JoinTx,now);
    if(out.kind==R2_JOIN_ACCEPT){
        inc(hv4::gm::joins);
        if(peer.incarnation==generation)peer.close_at=now+100000;
    }
}
bool data(unsigned set,const uint8_t* bytes,size_t length,bool pa=false){
    auto* mb=ble_hs_mbuf_from_flat(bytes,length);
    return mb && !(pa?ble_gap_periodic_adv_set_data(set,mb):ble_gap_ext_adv_set_data(set,mb));
}
W12_STACK_FRAME bool publish(const periodic_tx::EstimateRecord* record){
    uint64_t tick=0;
    int64_t utc=0;
    auto fail=[](uint32_t stage){failure=stage;return false;};
    if(!clock_reference_read(&tick))return fail(40);
    if(!hv4::gm::project(tick,utc))return fail(41);
    if(!live_source())return fail(42);
    const auto now=micros();
    const auto& s=owner.scope;
    const uint64_t ids[4]={provision.identity};
    if(!record){
        offset=(utc/1000000000-100)*1000000000;
        frame=uint64_t(utc-offset)-500000000;
        publication=0;previous={};tx_phase.reset();
    }
    if(publication==UINT32_MAX||utc<=offset||now>=owner.source.until_us)return fail(43);
    r2_relay_packet packet{};
    const auto local=uint64_t(utc-offset);
    uint64_t created=local;
    int64_t tx_utc=0;
    int32_t adjustment=0;
    if(record){
        const auto& sel=record->observed.selected;
        const auto address=record->tick20+Rc7TxReference::AddressDelta20;
        if(!record->estimated||address>tick||tick-address>4000000||
           tx_estimate::publication(sel.data)!=publication||
           !hv4::gm::project(address,tx_utc))return true; // wait for a fresh event
        // Only the primary's estimated ADDRESS timestamp receives this term.
        // RC relay and client calibration remain independent.
        static_assert(HV4_GM_TX_RESIDUAL_NS>=0 && HV4_GM_TX_RESIDUAL_NS<=10000);
        adjustment=tx_phase.update(s.train,sel.event,record->observed.kind,record->tick20);
        const auto ns=uint64_t(tx_utc-offset+HV4_GM_TX_RESIDUAL_NS+adjustment);
        if(ns<frame||ns>=local)return true;
        packet.correction[0]={publication,sel.event,record->channel,(ns*2+62)/125,s.train};
        packet.count=1;
        created=packet.correction[0].ticks*125/2;
        if(previous.ticks && previous.ticks<packet.correction[0].ticks &&
           created-previous.ticks*125/2<150000000){
            packet.correction[1]=previous;
            ++packet.count;
            created=previous.ticks*125/2;
        }
    }
    const auto expires=std::min<uint64_t>(created+1650000000,local+(owner.source.until_us-now)*1000);
    packet.origin={0,1,boot_id,s.timing_epoch,created,expires,frame,offset,0,0};
    packet.route={0,0,0,0,boot_id,s.train,publication+1,s.capture_gen,s.train,UINT32_MAX};
    uint8_t bytes[190],proof[32];
    if(r2_group_origin_sign3(proof,&packet.origin,&provision.group,ids))return fail(44);
    if(r2_group_relay_encode3(bytes,&packet,proof,&provision.group,ids))return fail(45);
    if(!live_source())return fail(46);
    if(record && !periodic_tx::prepare_estimated_payload(bytes,sizeof bytes))return fail(47);
    if(!data(0,bytes,sizeof bytes,true))return fail(48);
    if(!record && !periodic_tx::start_estimated(bytes,sizeof bytes))return fail(49);
    if(record)timing_lamps(true,record->observed.selected.data[7]!=0,now);
    if(record){
        hv4::gm::TxObservation row{};
        row.programmed=record->tick20;
        row.adjustment=adjustment;
        row.samples=tx_phase.samples();
        row.utc=tx_utc;
        row.wire=packet.correction[0].ticks*125/2;
        row.train=s.train;
        row.publication=publication;
        row.cookie=record->observed.kind;
        row.event=record->observed.selected.event;
        row.channel=record->channel;
        row.width=uint32_t(record->anchor.after-record->anchor.before);
        for(unsigned i=0;i<4;++i){
            const auto v=record->projections20[i];
            row.projection[i]=v>=row.programmed?int32_t(v-row.programmed):-int32_t(row.programmed-v);
        }
        hv4::gm::observe_tx(row);
    }
    previous=packet.correction[0];
    ++publication;
    inc(hv4::gm::publications);
    last_update=now;
    return true;
}
bool start(){
    for(unsigned i=0;i<2;++i){
        ble_gap_ext_adv_params a{};
        a.own_addr_type=BLE_OWN_ADDR_RANDOM;
        a.itvl_min=a.itvl_max=i?80:160;
        a.primary_phy=a.secondary_phy=BLE_HCI_LE_PHY_1M;
        a.sid=i?11:12;
        a.connectable=i;
        int8_t power=127;
        if(ble_gap_ext_adv_configure(i,&a,&power,connection,nullptr))return false;
        configured[i]=true;
        if(ble_gap_ext_adv_set_addr(i,&own_address))return false;
    }
    ble_gap_periodic_adv_params p{};
    p.itvl_min=p.itvl_max=50;
    uint8_t locator[25]={24,255,'G','1',1};
    r2_group_put(locator+5,provision.group.id,8);
    r2_group_put(locator+13,provision.group.epoch,4);
    r2_group_put(locator+17,provision.identity,8);
    const uint8_t marker[]={2,1,6};
    failure=12;
    if(ble_gap_periodic_adv_configure(0,&p)||!data(1,locator,sizeof locator)||
       !data(0,marker,sizeof marker))return false;
    failure=13;
    if(!publish(nullptr)||!live_source()||ble_gap_periodic_adv_start(0))return false;
    periodic_on=true;
    failure=14;
    if(ble_gap_ext_adv_start(0,0,0))return false;
    failure=0;
    return true;
}
W12_STACK_FRAME bool pump(uint64_t now){
    if(!owned()){failure=11;return start();}
    periodic_tx::EstimateRecord record{};
    for(unsigned i=0;i<4 && periodic_tx::pop_estimated(record);++i){
        if(record.estimated && !publish(&record))return false;
    }
    if(periodic_tx::status().fault||now>last_update+500000){failure=16;return false;}
    if(peer.handle==None && !ble_gap_ext_adv_active(1) && live_source()){
        const int rc=ble_gap_ext_adv_start(1,0,0);
        if(rc && rc!=BLE_HS_EALREADY){failure=17;return false;}
    }
    gatt_poll(micros());
    reply(micros());
    return true;
}
}
