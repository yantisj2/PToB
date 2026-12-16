/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
 * Offline arithmetic for docs/multi-master-mesh.md. No RF or clock model.
 * Compile from the repository root with a C11 compiler, without NDEBUG.
 */
#ifdef NDEBUG
#error "This check requires assertions"
#endif
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

#define R2_RC_AUTO 1
#define R2_RC_PROFILE 1
#define R2_TZ_WIRE 1
#include "../firmware/t096/include/rc_slots.h"
#include "../firmware/t096/protocol/gm7_schedule.h"
#include "../firmware/t096/protocol/rc_dynamic.h"

/* Absolute phase numbers are local to one overlap area. The RC7 path
 * validator still sees logical positions relative to its own root. */
static bool route(int base, const int *tx, unsigned hops) {
    unsigned used = 1u << base;
    int parent = 0;
    for (unsigned i = 0; i < hops; ++i) {
        int slot = (tx[i] + 4 - base) % 4;
        if ((used & (1u << tx[i])) || slot > rc_slots_publish_max(i + 1) ||
            !rc7_phase_legal(i + 1, parent, slot))
            return false;
        used |= 1u << tx[i];
        parent = slot;
    }
    return true;
}

static void placements(void) {
    /* Two GMs, one bridge and one child, all mutually audible. */
    unsigned tried = 0, shared = 0;
    for (int a = 0; a < 4; ++a) {
        for (int b = a + 1; b < 4; ++b) {
            unsigned count = 0;
            for (int x = 0; x < 4; ++x) {
                if (x == a || x == b)
                    continue;
                int y = 6 - a - b - x; /* Remaining phase in {0,1,2,3}. */
                int tail[] = {x, y};
                ++tried;
                if (route(a, tail, 2) && route(b, tail, 2)) {
                    printf("roots %d,%d -> fixed bridge %d -> child %d\n", a, b, x, y);
                    ++count;
                }
            }
            assert(count == (unsigned)(b - a != 2));
            shared += count;
        }
    }
    assert(tried == 12 && shared == 4);
    assert(route(0, (int[]){2, 3}, 2) && route(1, (int[]){2, 3}, 2));
    assert(route(0, (int[]){1, 2, 3}, 3)); /* B becomes an RC1. */
    assert(!route(0, (int[]){1, 2, 3, 1}, 4)); /* No spatial reuse here. */

    /* Three roots and one free phase. Which of the three can anchor TX? */
    unsigned anchors = 0;
    for (int x = 0; x < 4; ++x) {
        unsigned usable = 0;
        for (int a = 0; a < 4; ++a)
            if (a != x && route(a, &x, 1))
                ++usable;
        assert(usable == 2);
        anchors += usable;
    }
    printf("shared layouts %u/%u, three-root anchor choices %u/12\n",
           shared, tried, anchors);
}

enum {
    period = GM7_FRAME_US, beat = RC5_FRAME_NS / 1000,
    step = RC7_PHASE_NS / 1000, guard = 3000,
    control = GM7_JOB_AIRTIME_US + GM7_JOB_LATENESS_US
};
_Static_assert(4 * step == beat && 4 * beat == period, "ordinary 16 Hz grid");

/* Optimistic next-event correction at every hop. There is no processing
 * delay, loss, phase error, renewal gap or extra wait for a servo update.
 * A TX at the next phase inherits the age of the older input original. */
static void age_budget(void) {
    int from_a = beat + rc7_phase_steps(0, 2) * step;
    int from_b = beat + rc7_phase_steps(0, 1) * step;
    int bridge_tx = from_a > from_b ? from_a : from_b;
    int direct_leaf = bridge_tx + beat;
    int child_tx = direct_leaf + rc7_phase_steps(2, 3) * step;
    int child_leaf = child_tx + beat;
    int limit = RC5_LOCK_US;
    assert(direct_leaf + beat < limit);
    assert(child_tx < limit);
    assert(child_leaf < limit && child_leaf + beat > limit);
    assert(child_leaf + step == limit);
    printf("ideal oldest age (us): X TX %d, X client %d, Y TX %d, Y client %d\n",
           bridge_tx, direct_leaf, child_tx, child_leaf);
    printf("Y client time below %d us before next update: %d/%d us\n",
           limit, limit - child_leaf, beat);
}

/* Signed interval separation around the 250 ms wrap, in microseconds.
 * A negative result means overlapping reservations in this model. */
struct interval { int lo, hi; };
static int gap(struct interval a, struct interval b) {
    int nearest = period;
    for (int shift = -period; shift <= period; shift += period) {
        int left = a.lo - (b.hi + shift), right = b.lo + shift - a.hi;
        int distance = left > right ? left : right;
        if (distance < nearest)
            nearest = distance;
    }
    return nearest;
}

static void calendar(void) {
    /* Fill all 16 precision centers. Reserve one control opportunity per
     * gap even when a pair will skip it. Only STATUS has +/-250 us jitter. */
    struct interval rf[16], job[16];
    for (int i = 0; i < 16; ++i) {
        int t = i * step, start = t + 5812, jitter = i % 4 == 2 ? 250 : 0;
        rf[i] = (struct interval){t - guard, t + guard};
        job[i] = (struct interval){start - jitter, start + control + jitter};
    }
    /* A straight superposition of existing diagnostic and relay windows. */
    struct interval diag = {GM7_SECONDARY_US, GM7_SECONDARY_US + control};
    assert(gap(diag, rf[3]) < 0);
    int minimum = period;
    for (int i = 0; i < 16; ++i) {
        for (int j = 0; j < 16; ++j) {
            int distance = gap(rf[i], job[j]);
            if (distance < minimum)
                minimum = distance;
            if (i != j) {
                assert(gap(job[i], job[j]) > 0);
                assert(gap(rf[i], rf[j]) > 0);
            }
        }
    }
    assert(minimum == 2562);
    /* The nominal layout cannot guarantee two independent +/-2 ms errors. */
    assert(minimum < 2 * 2000);
    printf("nominal RF/control gap %d us, after 4 ms relative shift %d us\n",
           minimum, minimum - 4000);
}

int main(void) {
    placements();
    age_budget();
    calendar();
    printf("compiler ABI sizes in bytes: receiver %zu, fit %zu, clock %zu\n",
           sizeof(struct rc7_receiver), sizeof(struct rc5_rate_fit),
           sizeof(struct rc5_clock));
    return EXIT_SUCCESS;
}
