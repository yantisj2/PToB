// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "gm7_monitor.hpp"
#include "clock_pair.hpp"
#include "rc7_tx_estimate.hpp"
#include <cassert>
#include <cstring>

static int64_t now = 2000000;
int64_t esp_timer_get_time() { return now; }

// Synthetic received STATUS records. Exercise the production owner with HV4's
// actual source and election state. Keep the primary test clock untouched.
static void preference(gm7_owner o, uint8_t priority, bool preferred) {
    gm7_owner_clock(&o, nullptr, nullptr);
    auto &peer = o.peer[0];
    peer.used = true;
    peer.identity = 201;
    peer.boot = 301;
    peer.kind = GM7_STATUS;
    peer.flags = GM7_ELIGIBLE | GM7_CAPABLE;
    auto &c = peer.received.control;
    c.sender = peer.identity;
    c.boot = peer.boot;
    c.priority1 = priority;
    c.priority2 = 128;
    c.clock_class = 2;
    c.accuracy = 255;
    c.variance = 65535;
    const auto start = o.now;
    const auto utc = o.source.utc_us + start - o.source.sampled_us;
    auto update = [&](uint64_t elapsed, bool fresh=true) {
        auto source = o.source;
        source.sampled_us = source.pps_at = start + elapsed;
        source.utc_us = utc + elapsed;
        source.until_us = source.sampled_us + 1500000;
        if (fresh) {
            ++c.sequence;
            peer.received.control_until = source.until_us;
        }
        gm7_preparation prep{};
        gm7_owner_update(&o, &source, &prep, source.sampled_us);
    };
    if (!o.serving) {
        update(0);
        assert(o.initial_due == !preferred);
        peer.flags = GM7_CAPABLE;
        update(1);
        assert(o.initial_due); // Unqualified peers cannot veto election.
        return;
    }
    c.birth_us = o.scope.birth;
    c.founder = o.scope.founder;
    c.term = o.scope.term;
    c.active = o.scope.active;
    c.active_boot = o.scope.boot;
    c.timing_epoch = o.scope.timing_epoch;
    c.train_gen = o.scope.train;
    c.source_gen = c.capture_gen = c.shadow_gen = 1;
    peer.flags |= GM7_SHADOW;
    update(0);
    assert(o.nominee == peer.identity && !o.yield_ready);
    peer.flags |= GM7_HOT;
    c.hot = peer.identity;
    c.hot_boot = peer.boot;
    // STATUS misses can span several leases. No stale report can yield,
    // even after the preference timer matures. An explicit loss resets it.
    const auto original = o;
    for (unsigned i=1;i<=32;++i) {
        update(i*1000000ULL, i==1 || i==12 || i==22);
        assert(o.serving && !o.yield_ready);
    }
    gm7_packet stale{};
    assert(!gm7_owner_control(&o,&stale,o.now) && !(stale.flags & GM7_YIELD));
    const auto gap=o;
    update(33000000);
    assert(o.yield_ready==preferred);
    o=gap;
    peer.flags &= ~GM7_HOT;
    update(33000000);
    peer.flags |= GM7_HOT;
    update(34000000);
    assert(!o.yield_ready);
    o=gap;
    for (unsigned j=33;j<62;++j) update(j*1000000ULL,false);
    assert(!o.yield_ready);
    assert(!gm7_owner_control(&o,&stale,o.now) && !(stale.flags & GM7_YIELD));
    update(62000000);
    assert(o.yield_ready == preferred);
    if (preferred) {
        // The standby lease expires between the owner poll and packet assembly.
        o.source.until_us += 1000000;
        peer.received.control_until = o.now + 1;
        assert(!gm7_owner_control(&o,&stale,o.now+1) && !(stale.flags & GM7_YIELD));
    }
    o=gap;
    for (unsigned j=33;j<84;++j) update(j*1000000ULL,false);
    update(84000000);
    assert(!o.yield_ready);
    o=original;
    for (unsigned i = 1; i <= 31; ++i) {
        update(i * 1000000ULL);
        assert(o.serving && o.yield_ready == (preferred && i == 31));
    }
    gm7_packet packet{};
    assert(!gm7_owner_control(&o, &packet, o.now));
    assert(bool(packet.flags & GM7_YIELD) == preferred);
    update(31750000);
    assert(o.serving == !preferred);
}

int main() {
    static_assert(hv4::central_minutes(1772956799999999ULL)==-360);
    static_assert(hv4::central_minutes(1772956800000000ULL)==-300);
    static_assert(hv4::central_minutes(1793516399999999ULL)==-300);
    static_assert(hv4::central_minutes(1793516400000000ULL)==-360);
    static_assert(hv4::central_minutes(1836460799999999ULL)==-360);
    static_assert(hv4::central_minutes(1836460800000000ULL)==-300);
    static_assert(hv4::central_minutes(1857020399999999ULL)==-300);
    static_assert(hv4::central_minutes(1857020400000000ULL)==-360);
    using namespace hv4::gm;
    TxPhase ph;
    assert(!ph.update(1,65535,0x0fffffff-99,500));
    assert(ph.update(1,0,100,1250502)==-50);
    assert(ph.update(1,2,500,3750498)==100);
    assert(!ph.update(1,3,700,5000600) && ph.samples()==1);
    assert(!ph.update(2,4,900,6250600) && ph.samples()==1);
    assert(!ph.update(2,5,1101,7500600) && ph.samples()==1);
    assert(!ph.update(2,10,2101,13750600) && ph.samples()==1);
    ph.reset();
    for(unsigned i=0;i<100;++i){
        const auto ns=ph.update(1,i,i*200,100+1250000ULL*i+i%2*4);
        if(i>=31)assert(ns==(i%2?-100:100) && ph.samples()==32);
    }
    assert(!ph.update(1,100,0x10000000,125000100) && !ph.samples());
    assert(!tx_observation(0).sequence);
    for(unsigned i=1;i<=18;++i){
        TxObservation row{};
        row.publication=i+100;
        observe_tx(row);
        assert(tx_observation(0).sequence==i);
    }
    assert(!tx_observation(2).sequence && tx_observation(3).publication==103);
    assert(tx_observation(18).publication==118 && !tx_observation(19).sequence);
    r2_group_config group{};
    group.id = 17;
    group.epoch = 1;
    for (unsigned i = 0; i < 32; ++i) group.psk[i] = i;
    assert(init(group, 81, 97));
    constexpr int64_t base = 1797372518000000000LL;
    for (unsigned i = 0; i <= 1900; ++i) {
        ptob_gps::Affine<20000000>::Model fit{};
        fit.valid = true;
        fit.origin = fit.last_tick = now * 20 - 200000;
        fit.available = fit.origin + 100;
        model(fit, now * 20, base + now * 1000);
        sample(now, base / 1000 + now, 200000, 5000000, 1);
        poll();
        int64_t projected;
        assert(!project(fit.available, projected));
        assert(project(now * 20 + 800, projected) && projected == base + now * 1000 + 40000);
        assert(status().eligible == (i >= 1200) && !status().serving);
        now += 50000;
    }
    assert(owner.initial_due);
    preference(owner, 128, true);  // T096 / HT1
    preference(owner, 254, false); // M-HAT
    assert(gm7_owner_reserve(&owner, now + 4000, now + 64001, now));
    assert(!gm7_owner_reserve(&owner, now + 4000, now + 64000, now));
    gm7_packet packet{};
    assert(!gm7_owner_planned_control(&owner, &packet, now));
    assert(packet.kind == GM7_ANNOUNCE && packet.body.control.priority1 == 192);
    uint8_t wire[GM7_TZ_MAX_AD_BYTES]{};
    assert(!encode_control(wire,sizeof wire,packet,group));
    gm7_packet decoded{};
    assert(!gm7_ad_decode(&decoded,wire,gm7_wire_size(packet.kind)+4,&group));
    assert(decoded.body.control.tz.id==2 && decoded.body.control.tz.offset_min==-360);
    assert(!gm7_owner_output(&owner, now));
    assert(gm7_owner_reservation_commit(&owner, now + 4000, now + 20000, now));
    assert(!gm7_owner_reservation_commit(&owner, now + 4000, now + 20000, now + 20000));
    now += 20000;
    poll();
    assert(status().serving && !owner.first_announce_start && !owner.first_announce_end);
    preference(owner, 128, true);  // T096 / HT1
    preference(owner, 254, false); // M-HAT
    sample(now, 0, 30000000, 0, 1);
    poll();
    assert(!status().serving && !gm7_owner_output(&owner, now));

    auto h=history();
    assert(h.losses==1 && h.resets==1);
    auto lost=event(h.total);
    assert(lost.before&8 && !(lost.after&8) && lost.cause&64);
    for(unsigned i=0;i<40;i++){
        now+=50000;
        sample(now,base/1000+now,1000,2000,2);
        poll();
        now+=50000;
        sample(now,0,1000,UINT64_MAX,3,{0,i,10,"NO_FIX"});
        poll();
    }
    assert(!event(h.total).sequence && history().resets==41);
    auto last=event(history().total);
    assert(last.cause==(10|32|128) && last.rejected==39 && last.rmc_us==UINT32_MAX);
    // Repeated interruptions just short of qualification must never add
    // together. Then recover using one uninterrupted interval, same boot.
    for(unsigned cycle=0;cycle<4;cycle++){
        for(unsigned i=0;i<1200;++i){
            now+=50000;
            sample(now,base/1000+now,1000,2000,4+cycle);
            poll();
            assert(!status().eligible && status().observing);
        }
        if(cycle!=3){
            now+=50000;
            sample(now,0,1000,UINT64_MAX,5+cycle,{0,cycle,10,"RMC_OUTSIDE_PPS_WINDOW"});
            poll();
            assert(!status().observing && !status().eligible);
        }
    }
    now+=50000;
    sample(now,base/1000+now,1000,2000,7);
    poll();
    assert(status().eligible && history().resets==44);
    // Preempt between the old software timestamp and the hardware latch.
    // An unpaired 8 ms delay can push the next projection into the past.
    now+=50000;
    sample(now,base/1000+now+8000,1000,2000,7);
    now+=8000;
    poll();
    now+=42000;
    poll();
    now+=2000;
    sample(now,base/1000+now,1000,2000,7);
    poll();
    assert(!status().observing && history().backward_us==6000);
    assert(event(history().total).cause==4096);
    PairStats stats{};
    unsigned reads=0;
    auto pair=paired_read([](){return uint64_t(now);},[&](){
        now+=reads++ ? 2 : 8000;
        return uint64_t(now-1)*20;
    },stats);
    assert(pair.at*20==pair.tick && stats.worst_us==8000 && stats.retries==1);
    sample(pair.at,base/1000+pair.tick/20,1000,2000,7);
    poll();
    assert(status().observing);
    auto bad=paired_read([](){return uint64_t(now);},[](){now+=100;return uint64_t(now)*20;},stats);
    assert(!bad.tick && stats.refused==1 && stats.retries==4);
    // Same PPS stream and valid fix. Vary only RMC consumption time.
    ptob_gps::Shadow shadow;
    for(unsigned i=1;i<=44;++i){
        const auto tick=uint64_t(i)*20000000;
        shadow.edge(uint32_t(uint64_t(i)*80000000),i,tick,100,tick+100,true);
        shadow.release(tick+200);
        ptob_gnss::Rmc sentence{};
        sentence.valid=sentence.fix=true;
        sentence.second=1700000000+i;
        auto gen=shadow.epoch;
        auto lag=i==40 ? 18000001 : i==39 ? 18000000 : 17200000;
        bool ok=shadow.rmc(sentence,tick+lag);
        assert(ok==(i!=40));
        if(i==40){
            assert(shadow.epoch==gen+1 && !shadow.coherent);
            assert(!std::strcmp(shadow.last_break,"RMC_OUTSIDE_PPS_WINDOW"));
            assert(!shadow.view(tick+lag+1).valid);
        }
        if(i==39 || i==43)assert(shadow.view(tick+lag+1).valid);
    }
    // Root timing envelopes must never be accepted as a different scope,
    // as RC7, or with a finite precision claim.
    uint8_t ad[190] = {189,255,255,255,'G','R',3,0,50};
    for (auto n : {10,14,30,38,90,98,108,116,120,124,128}) ad[n] = 1;
    r2_group_put(ad+132, UINT32_MAX, 4);
    v12::tx_estimate::BankPool banks{};
    assert(banks.prepare(ad, sizeof ad));
    banks.current = banks.prepared;
    ad[7] = 1;
    assert(!banks.prepare(ad, sizeof ad));
    ad[120] = 2;
    ad[132] = 0;
    assert(!banks.prepare(ad, sizeof ad));
    ad[132] = 255;
    ad[38] = 2;
    assert(!banks.prepare(ad, sizeof ad));
    ad[38] = 1;
    assert(banks.prepare(ad, sizeof ad));
}
