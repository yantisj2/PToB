// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "gm7_monitor.hpp"
#include <cassert>
extern "C" {
#include "gm7_owner.h"
}
#include "announce.h"
#undef gm7_decode

static int64_t clock_us = 2000000;
int64_t esp_timer_get_time() { return clock_us; }

int main() {
    using namespace hv4::gm;
    r2_group_config group{};
    group.id = 0x0102030405060708ULL;
    group.epoch = 1;
    for (unsigned i = 0; i < 32; ++i)
        group.psk[i] = i;
    assert(init(group, 81, 97));
    auto feed = [](unsigned epoch) {
        sample(clock_us, 1797372518000000ULL + clock_us, (clock_us % 1000000) * 20,
               5000000, epoch);
        poll();
    };
    for (int i = 0; i <= 1200; ++i) {
        feed(1);
        assert(status().observing && status().eligible == (i == 1200) && !status().failed);
        clock_us += 50000;
    }
    feed(2);
    assert(!status().eligible && !status().dwell);
    gm7_packet packet{};
    assert(!gm7_decode(&packet, announce, sizeof announce, &group));
    uint8_t ad[GM7_TZ_MAX_AD_BYTES]{};
    assert(!gm7_tz_ad_encode(ad, sizeof ad, &packet, &group));
    const size_t size = gm7_tz_wire_size(packet.kind) + 4;
    receive(ad, size, nullptr, clock_us - 250001);
    ad[size - 1] ^= 1;
    receive(ad, size, nullptr, clock_us);
    poll();
    assert(!status().leader && !status().accepted);
    ad[size - 1] ^= 1;
    receive(ad, size, nullptr, clock_us);
    receive(ad, size, nullptr, clock_us);
    poll();
    assert(status().leader == packet.body.control.active && status().accepted == 1);
    uint8_t wire[GM7_TZ_MAX_AD_BYTES]{};
    assert(!cold_status(wire, sizeof wire, 0, status().boot));
    assert(!cold_status(wire, sizeof wire, status().leader, status().boot + 1));
    auto n = cold_status(wire, sizeof wire, status().leader, status().boot);
    gm7_packet cold{};
    assert(n == 186 && !gm7_tz_ad_decode(&cold, wire, n, &group));
    assert(cold.kind == GM7_STATUS && !cold.flags && cold.body.control.sender == 81);
    assert(cold.body.control.active == status().leader && !cold.body.control.source_valid_us);
    suspend();
    assert(!status().observing);
    clock_us += 250000;
    assert(!status().observing);
    clock_us += 5000000;
    poll();
    assert(!status().leader && !status().observing);
    sample(clock_us, 1797372518000000ULL, 30000000, 0, 2);
    poll();
    assert(!status().observing);
    sample(clock_us, 1797372518000000ULL, 0, 44000000, 2);
    poll();
    assert(!status().observing);
}
