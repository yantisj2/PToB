// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "tracking.h"

uint32_t ptob_tracking_limit(const PtobTracking *g, unsigned depth, uint64_t now)
{
    if (g->settled && ptob_tracking_current(g, now)) return PTOB_TRACK_US;
    return depth == 1 ? PTOB_RC1_US : PTOB_ACQUIRE_US;
}

// All times here are conservative microseconds in one monotonic lifetime.
// The caller clears the gate on withdrawal, loss of PLL or scope change.
bool ptob_tracking_current(const PtobTracking *g, uint64_t now)
{
    return now >= g->effective && now < g->until;
}

// 'until' is the earliest independent permission deadline for this pair.
// Only a new mapped original can enter here. A renewal never calls this.
bool ptob_tracking_map(PtobTracking *g, unsigned depth, uint64_t original, uint32_t inherited, uint64_t now,
                       uint64_t until, bool trained, bool stream_ok)
{
    if (!trained || (g->settled && !stream_ok)) *g = (PtobTracking){0};
    if (!trained || now < original || now >= until ||
        (g->until && (original <= g->original || now < g->effective)))
        return false;
    if (!ptob_tracking_current(g, now)) *g = (PtobTracking){0};
    const uint32_t acquire = depth == 1 ? PTOB_RC1_US : PTOB_ACQUIRE_US;
    const uint32_t limit = g->settled ? PTOB_TRACK_US : acquire;
    if (inherited >= limit || now - original >= limit - inherited) return false;

    const uint64_t since = g->until ? g->since : now;
    const bool settled = stream_ok && now - since >= PTOB_TRAIN_US;
    const uint64_t budget = (settled ? PTOB_TRACK_US : acquire) - inherited;
    if (original > UINT64_MAX - budget) return false;
    const uint64_t expires = original + budget;
    *g = (PtobTracking){since, original, now, expires < until ? expires : until, settled};
    return true;
}
