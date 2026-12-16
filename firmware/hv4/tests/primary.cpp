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
    auto update = [&](uint64_t elapsed) {
        auto source = o.source;
        source.sampled_us = source.pps_at = start + elapsed;
        source.utc_us = utc + elapsed;
        source.until_us = source.sampled_us + 1500000;
        ++c.sequence;
        peer.received.control_until = source.until_us;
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
    using namespace hv4::gm;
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
