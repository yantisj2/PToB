// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// One continuous segment. Inputs ordered by commit or reference edge tick.
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include "rc_boundary.h"

#define SECOND UINT64_C(16000000)
struct model {
    struct rc5_clock clock;
    struct rc5_rate_fit fit;
};
struct event {
    uint64_t tick, rx, ns;
    unsigned age, burst;
    char type;
};

static bool update(struct model *m, const struct event *e) {
    struct rc5_state s = {.bound = true, .context_until = UINT64_MAX,
        .reference = {.rx = e->rx, .parent_tx_ns = e->ns, .completed_at = e->tick,
                      .age_us = e->age, .valid = true, .bound = RC5_UNKNOWN}};
    struct rc5_rate rate = {.uncertainty_ppb = RC5_UNKNOWN, .capture_ns = RC5_UNKNOWN,
                            .link_bound = RC5_UNKNOWN, .bias_bound_ns = RC5_UNKNOWN};
    return rc5_rate_add(&m->fit, &s.reference) &&
           rc5_clock_discipline(&m->clock, &s, &m->fit, &rate);
}

static const struct rc5_map *current(const struct model *m) {
    return &m->clock.map[(m->clock.head + 3) % 4];
}

static void score(struct model apply, struct model skip, const struct event *e,
                  size_t count, unsigned age) {
    uint64_t end = e->tick + SECOND;
    uint64_t peak[2] = {0};
    unsigned seen = 0, missing = 0, invalid = 0;
    struct model *branch[] = {&apply, &skip};
    for (size_t j = 1; j < count && e[j].tick <= end; ++j) {
        if (e[j].type == 'U') {
            for (int k = 0; k < 2; ++k)
                if (!update(branch[k], e+j) || !current(branch[k])->continuous)
                    invalid = 1;
        } else if (e[j].type == 'X') {
            ++missing;
        } else {
            ++seen;
            for (int k = 0; k < 2; ++k) {
                uint64_t ns, elapsed;
                if (!rc5_map_project(current(branch[k]), e[j].tick, &ns, &elapsed)) {
                    invalid = 1;
                    continue;
                }
                uint64_t error = ns > e[j].ns ? ns - e[j].ns : e[j].ns - ns;
                if (error > peak[k]) peak[k] = error;
            }
        }
    }
    printf("%" PRIu64 " %u %u %u %u %u %" PRIu64 " %" PRIu64 "\n",
           e->tick, age, e->burst, seen, missing,
           invalid || e[count-1].tick < end, peak[0], peak[1]);
}

int main(void) {
    size_t n = 0, capacity = 1024;
    struct event *events = malloc(capacity * sizeof(*events));
    if (!events) return 1;
    struct event e;
    while (scanf(" %c %" SCNu64 " %" SCNu64 " %" SCNu64 " %u %u",
                 &e.type, &e.tick, &e.rx, &e.ns, &e.age, &e.burst) == 6) {
        if (n == capacity) {
            capacity *= 2;
            struct event *next = realloc(events, capacity * sizeof(*events));
            if (!next) { free(events); return 1; }
            events = next;
        }
        events[n++] = e;
    }
    if (!feof(stdin) || !n) { free(events); return 1; }
    struct model live = {0};
    unsigned inputs = 0;
    for (size_t i = 0; i < n; ++i) {
        if (events[i].type != 'U') continue;
        struct model prior = live;
        bool ok = update(&live, events+i);
        if (++inputs <= 48) continue;
        if (!ok || !current(&live)->continuous || !current(&prior)->continuous) {
            fprintf(stderr, "Unusable update at %" PRIu64 "\n", events[i].tick);
            free(events);
            return 2;
        }
        score(live, prior, events+i, n-i, current(&live)->age_us);
    }
    free(events);
    return 0;
}
