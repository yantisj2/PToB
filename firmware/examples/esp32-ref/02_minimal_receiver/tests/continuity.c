// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Accelerated, decoded event streams. No BLE stack or hardware is simulated.
#include "receiver_clock.h"
#include "ref_timebase.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <inttypes.h>

static void publication(void)
{
    RefClock old;
    const uint64_t fit = REF_MS_TICKS(10), commit = fit + REF_MS_TICKS(2);
    assert(ref_clock_begin(&old, REF_CLOCK_HZ, 0, 1000000000, REF_MS_TICKS(100)));
    RefClock next = old;
    assert(ref_clock_adjust(&next, fit, -50000, 0, 0));
    RefClockReading a, b;
    assert(ref_clock_read(&old, commit, &a));
    assert(ptob_clock_commit(&old, &next, commit));
    assert(ref_clock_read(&next, commit, &b) && b.time_ns == a.time_ns);
    assert(ref_clock_read(&next, commit + 1, &b) && b.time_ns > a.time_ns);
    assert(!ptob_clock_commit(&old, &next, next.valid_until_tick));
}

static void stream(unsigned depth, unsigned hours, int drift)
{
    const uint64_t offset = UINT64_C(1794000000000000000);
    const uint64_t count = hours ? (uint64_t)hours * 3600 * 16 : 320;
    const uint64_t renew = depth ? 180000000 : 20000000;
    PtobAdmission a = {.root = 10,
                       .boot = 30,
                       .at_us = 1000000,
                       .epoch = 1,
                       .train = 2,
                       .utc_ns = (depth ? 0 : offset) + 1000000000,
                       .uncertainty_us = 30000,
                       .depth = depth,
                       .session_until_us = 1000000 + 2 * renew};
    PtobReceiverClock rx;
    ptob_clock_begin(&rx, PTOB_RX_REFINED, &a);
    RefClock published = {0};
    int64_t previous = 0;
    uint64_t tracked = 0;
    for (uint64_t i = 0; i < count; i++) {
        const uint64_t us = 1000000 + i * 62500;
        const uint64_t remote = us * 1000;
        const uint64_t tick = us * REF_TICKS_PER_US;
        const int64_t change = (int64_t)(i * 62500) * drift * REF_TICKS_PER_US / 1000000;
        const uint64_t local = (uint64_t)((int64_t)tick + change);
        const uint64_t delay = 1000 + (i * 271) % 3000;
        const uint64_t available = local + delay * REF_TICKS_PER_US;
        if (us - a.at_us >= renew) {
            a.at_us = us;
            a.utc_ns = (depth ? 0 : offset) + remote;
            a.session_until_us = us + 2 * renew;
            const uint64_t old = rx.permission_us;
            ptob_clock_refresh(&rx, &a);
            assert(old == rx.permission_us);
        }
        PtobFrame f = {.created_ns = remote - 100000000,
                       .expires_ns = remote + 1200000000,
                       .utc_offset_ns = offset,
                       .boot = 30,
                       .epoch = 1,
                       .train = 2,
                       .publication = (uint32_t)i + 1,
                       .capture_epoch = 1,
                       .count = i != 0};
        if (i)
            f.correction[0] = (PtobCorrection){.publication = (uint32_t)i,
                                               .event = (uint16_t)(i - 1),
                                               .channel = 17,
                                               .ticks = (remote - 62500000) * 2 / 125,
                                               .tx_ns = remote - 62500000,
                                               .inherited_us = depth * 60000};
        const PtobCapture c = {local, (uint16_t)i, 17};
        assert(ptob_clock_packet(&rx, &f, c, available, us + delay));
        assert(rx.pairs == i);
        if (i >= 2) {
            const uint64_t commit = available + REF_MS_TICKS(2);
            RefClock next;
            RefClockReading r;
            assert(ptob_clock_output(&rx, commit, 0, 0, &next, &r));
            assert(ptob_clock_commit(&published, &next, commit));
            assert(ref_clock_read(&next, commit, &r) && r.time_ns > previous);
            previous = r.time_ns;
            published = next;
            assert(!ref_clock_read(&next, next.valid_until_tick, &r));
        }
        if (rx.tracking.settled) ++tracked;
        if (i > 150) assert(rx.tracking.settled);
    }
    assert(abs(rx.clock.rate_ppb + drift * 1000) < 100);
    printf("PASS %u MHz depth=%u drift=%d ppm reports=%" PRIu64 " settled=%" PRIu64 "\n",
           REF_CLOCK_HZ / 1000000, depth, drift, count, tracked);
}

int main(int argc, char **argv)
{
    publication();
    unsigned hours = argc > 1 ? (unsigned)atoi(argv[1]) : 0;
    for (unsigned i = 0; i <= 2; ++i)
        stream(i, hours, i == 1 ? -20 : 20);
    for (unsigned i = 0; i < 1000; ++i) {
        PtobTracking g = {0};
        for (uint64_t at = 0; at <= PTOB_TRAIN_US; at += 62500)
            assert(ptob_tracking_map(&g, 1, at, 100000, at + 62500, at + 1000000, true, true));
        assert(g.settled);
        const uint64_t expiry = g.until;
        assert(!ptob_tracking_current(&g, expiry));
        assert(ptob_tracking_map(&g, 1, expiry, 100000, expiry + 62500, expiry + 1000000, true, true));
        assert(!g.settled);
    }
    puts("PASS 1000 tracking loss/reacquisition cycles and delayed clock publication");
}
