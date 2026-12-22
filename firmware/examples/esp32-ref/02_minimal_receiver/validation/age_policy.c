// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Host regression for the Example 02 correction-age gate.
// Inputs represent already authenticated, uniquely matched observations.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>

enum {
    ORDINARY_US = 250000,
    ONE_RELAY_US = 300000,
    TRACK_US = 375000,
    TRAIN_US = 8000000,
    FRAME_US = 62500
};

#include "tracking.h"

int main(void)
{
    const uint64_t end = 10000000;
    for (unsigned depth = 0; depth <= 2; ++depth) {
        PtobTracking g = {0};
        const uint32_t acquire = depth == 1 ? ONE_RELAY_US : ORDINARY_US;
        assert(!ptob_tracking_map(&g, depth, 0, 0, acquire, end, true, true));
        assert(ptob_tracking_map(&g, depth, 0, 0, acquire - 1, end, true, true));
        assert(!ptob_tracking_current(&g, acquire));
        g = (PtobTracking){0};
        for (uint64_t t = 0; t <= TRAIN_US; t += FRAME_US) {
            assert(ptob_tracking_map(&g, depth, t, 0, t + FRAME_US, end, true, true));
            assert(g.settled == (t == TRAIN_US));
        }
        const uint64_t rx = TRAIN_US + FRAME_US;
        const uint32_t upstream = depth ? 200000 : 0;
        const uint64_t expiry = rx + TRACK_US - upstream;
        const PtobTracking trained = g;
        if (depth) {
            // Two local frame intervals plus the upstream age at transmission.
            const uint64_t now = rx + 2 * FRAME_US;
            PtobTracking trial = trained;
            assert(ptob_tracking_map(&trial, depth, rx, 175001, now, end, true, true)); // 300001
            assert(trial.settled && trial.until == now + 74999);
            trial = trained;
            assert(ptob_tracking_map(&trial, depth, rx, 249999, now, end, true, true)); // 374999
            assert(ptob_tracking_current(&trial, now) && !ptob_tracking_current(&trial, now + 1));
            trial = trained;
            assert(!ptob_tracking_map(&trial, depth, rx, 250000, now, end, true, true)); // 375000
            assert(trial.until == trained.until && trial.original == trained.original);
            trial = (PtobTracking){0};
            assert(!ptob_tracking_map(&trial, depth, rx, 175001, now, end, true, true));
        }
        assert(ptob_tracking_map(&g, depth, rx, upstream, rx + FRAME_US, end, true, true));
        assert(!ptob_tracking_map(&g, depth, rx, 0, rx + FRAME_US, end, true, true));
        assert(ptob_tracking_current(&g, expiry - 1));
        assert(!ptob_tracking_current(&g, expiry));
        assert(
            !ptob_tracking_map(&g, depth, rx + FRAME_US, 0, expiry + FRAME_US + acquire, end, true, true));
        assert(!g.settled);
        g = trained;
        const uint64_t early = rx + FRAME_US + 1;
        assert(ptob_tracking_map(&g, depth, rx, upstream, early - 1, early, true, true));
        assert(!ptob_tracking_current(&g, early));
        assert(ptob_tracking_map(&g, depth, rx + FRAME_US, 0, early, end, true, true));
        assert(!g.settled);
        g = trained;
        assert(!ptob_tracking_map(&g, depth, rx, 0, rx + FRAME_US, end, false, true));
        assert(!ptob_tracking_current(&g, rx + FRAME_US));
        g = trained;
        assert(ptob_tracking_map(&g, depth, rx, 0, rx + FRAME_US, end, true, false));
        assert(!g.settled && g.until == rx + acquire);
    }
    puts("PASS receiver age policy: acquisition, training, accumulated age and expiry");
}
