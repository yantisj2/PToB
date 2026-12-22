// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
namespace primary {
bool fence(void*){return exposed;}
int completion(ble_gap_event* e,void*){
    // NimBLE maps both duration and event-count limits to ETIMEOUT.
    // Require the controller's event count as well as the terminal reason.
    if(e->type==BLE_GAP_EVENT_ADV_COMPLETE && exposed &&
       e->adv_complete.instance==GmSet && e->adv_complete.num_ext_adv_events==1 &&
       e->adv_complete.reason==BLE_HS_ETIMEOUT){
        completed=true;
        ended=micros();
    }
    return 0;
}
void prepare(uint64_t now){
    auto& p=hv4::gm::preparation;
    p={};
    uint64_t tick=0,utc=0;
    int64_t local=0;
    const auto& s=owner.scope;
    const auto original=corrected_clock.original20();
    if(exclusive||!synced||rc_bound()||!current_parent_time(now)||
       s.active!=anchor.root||s.boot!=anchor.boot||s.timing_epoch!=anchor.source_epoch||
       s.train!=anchor.publication||!original||!clock_reference_read(&tick)||tick<original||
       tick-original>=30000000||!corrected_clock.deliver(tick,now,utc)||
       !hv4::gm::project(tick,local))return;
    p.scope=s;
    p.map_valid=p.fit_valid=true;
    p.shadow_gen=sync_capture_epoch;
    p.correction_age_us=(tick-original)/20;
    static uint64_t last;
    if(original>last && now>p.correction_age_us){
        last=original;
        gm7_owner_contact(&owner,s.active,s.boot,now-p.correction_age_us,now);
    }
    const auto delta=local/1000-int64_t(utc);
    if(delta< -1000||delta>1000){p.health_lost=true;return;}
    p.phase_available=true;
    p.phase_enclosure_us=2000;
    if(owner.selected.yield_utc_us && owner.selected.yield_utc_us+1000000>utc &&
       owner.selected.yield_utc_us<utc+1000000 && now>1002000){
        const auto due=now+owner.selected.yield_utc_us-utc;
        p.yield_phase_valid=true;
        p.yield_sequence=owner.selected.sequence;
        p.yield_before_us=due-2000;p.yield_after_us=due+2000;
    }
}
void retire(){
    if(exposed)gm7_owner_reservation_failed(&owner,true,micros());
    exposed=completed=false;
    stop();
    if(!draining){
        exclusive=false;
        hv4::gm::suspend();
    }
}
void listen(){
    Discovery d{};
    for(unsigned i=0;i<16 && discoveries.pop(d);++i){
        gm7_packet packet{};
        if(d.sid==14 && !gm7_ad_decode(&packet,d.bytes,d.length,&provision.group) &&
           same_address(d.address,canonical(packet.body.control.sender)))
            hv4::gm::receive(d.bytes,d.length,d.address.val,d.at);
    }
    if(!scan)start_scan(true);
}
}
W12_STACK_FRAME void gm_air_poll(uint64_t now){
    using namespace primary;
    if(!timely()||exposed||now<gm_next||ble_gap_ext_adv_active(GmSet))return;
    const bool first=exclusive && !owner.serving && !owner.event.valid &&
                     (owner.initial_due||owner.takeover_due);
    if(!exclusive && !owner.event.valid && (!current_parent_time(now)||peer.handle!=None||
       owner.scope.active!=anchor.root||owner.scope.boot!=anchor.boot||
       peer.connecting||sync_pending))return;
    gm_next=now+30000;
    if(!gm_configured){
        ble_gap_ext_adv_params a{};
        a.own_addr_type=BLE_OWN_ADDR_RANDOM;
        a.itvl_min=a.itvl_max=64;
        a.channel_map=1;a.primary_phy=BLE_HCI_LE_PHY_1M;
        a.secondary_phy=BLE_HCI_LE_PHY_2M;a.sid=14;
        int8_t power=127;
        if(ble_gap_ext_adv_configure(GmSet,&a,&power,completion,nullptr)){inc(gm_errors);return;}
        gm_configured=true;
        if(ble_gap_ext_adv_set_addr(GmSet,&own_address)){fault=true;return;}
    }
    uint8_t bytes[GM7_TZ_MAX_AD_BYTES];
    size_t length=0;
    if(first){
        const auto at=micros();
        gm7_owner_reservation_guard(&owner,fence,nullptr);
        if(gm7_owner_reserve(&owner,at+4000,at+64000,at)){failure=31;return;}
        gm7_packet packet{};
        if(gm7_owner_planned_control(&owner,&packet,micros())||
           hv4::gm::encode_control(bytes,sizeof bytes,packet,owner.group)){
            gm7_owner_reservation_cancel(&owner,micros());failure=32;return;
        }
        length=gm7_wire_size(packet.kind)+4;
    }else length=hv4::gm::cold_status(bytes,sizeof bytes,anchor.root,anchor.boot);
    if(!length||!data(GmSet,bytes,length)){
        if(first)gm7_owner_reservation_cancel(&owner,micros());
        inc(gm_errors);return;
    }
    if(first){
        const auto before=micros();
        if(before<owner.reserved_nominal)esp_rom_delay_us(owner.reserved_nominal-before);
        submitted=micros();
        if(submitted>owner.reserved_nominal+2000||!timely()){
            gm7_owner_reservation_cancel(&owner,micros());failure=33;return;
        }
        exposed=true;completed=false;
    }
    if(ble_gap_ext_adv_start(GmSet,10,1)){
        exposed=false;
        if(first)gm7_owner_reservation_cancel(&owner,micros());
        inc(gm_errors);return;
    }
    inc(gm_queued);
    gm_next=now+(owner.serving||first||owner.event.valid?237000:457000);
}
W12_STACK_FRAME bool gm_primary_poll(){
    using namespace primary;
    if(exclusive)listen();
    prepare(micros());
    hv4::gm::poll();
    auto now=micros();
    if(exposed && (completed||!owner.reserved||now>=owner.reserved_end)){
        if(!completed||gm7_owner_reservation_commit(&owner,submitted,ended,now)){
            gm7_owner_reservation_failed(&owner,true,now);
            failure=34;
        }
        exposed=completed=false;
    }
    if(!exclusive){
        if(!owner.takeover_due&&!owner.initial_due)return false;
        portENTER_CRITICAL(&mux);
        if(!parent_diagnostic.pending() && gm_requested && parent_diagnostic.admit(0,now,true))
            draining=true;
        portEXIT_CRITICAL(&mux);
        return true;
    }
    if(owner.serving && (!live_source()||!pump(now)))
        gm7_owner_withdraw(&owner,GM7_R_RESOURCE,micros());
    if(!owner.serving){
        stop();
        if(peer.handle!=None)terminate_peer(micros());
        if(!owner.reserved&&!owner.takeover_due&&!owner.initial_due&&!owner.event.valid){
            portENTER_CRITICAL(&mux);
            if(!parent_diagnostic.pending())parent_diagnostic.admit(0,now,true);
            portEXIT_CRITICAL(&mux);
            return true;
        }
    }
    gm_air_poll(micros());
    return true;
}
