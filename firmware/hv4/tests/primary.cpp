// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "gm7_monitor.hpp"
#include "clock_pair.hpp"
#include "rc7_tx_estimate.hpp"
#include <cassert>
#include <cstring>

static int64_t now = 2000000;
int64_t esp_timer_get_time() { return now; }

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
    assert(gm7_owner_reserve(&owner, now + 4000, now + 64001, now));
    assert(!gm7_owner_reserve(&owner, now + 4000, now + 64000, now));
    gm7_packet packet{};
    assert(!gm7_owner_planned_control(&owner, &packet, now));
    assert(packet.kind == GM7_ANNOUNCE && packet.body.control.priority1 == 64);
    assert(!gm7_owner_output(&owner, now));
    assert(gm7_owner_reservation_commit(&owner, now + 4000, now + 20000, now));
    assert(!gm7_owner_reservation_commit(&owner, now + 4000, now + 20000, now + 20000));
    now += 20000;
    poll();
    assert(status().serving && !owner.first_announce_start && !owner.first_announce_end);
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
