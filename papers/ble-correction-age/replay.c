// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Offline, receiver-only replay. No radio, admission, authentication or output.
#include <inttypes.h>
#include <stdio.h>
#include "rc_boundary.h"

int main(void) {
    struct rc5_state state = {.bound = true, .context_until = UINT64_MAX};
    struct rc5_clock clock = {0};
    struct rc5_rate_fit fit = {0};
    struct rc5_rate rate = {.uncertainty_ppb = RC5_UNKNOWN, .capture_ns = RC5_UNKNOWN,
                            .link_bound = RC5_UNKNOWN, .bias_bound_ns = RC5_UNKNOWN};
    struct rc5_map frozen[16] = {0};
    uint64_t rx, tx, at;
    unsigned n = 0;
    while (scanf("%" SCNu64 " %" SCNu64 " %" SCNu64, &rx, &tx, &at) == 3) {
        // Score before offering this event to the fitter.
        if (n >= 48) {
            for (unsigned i = 0; i < 16; ++i) {
                const struct rc5_map *m = &frozen[i];
                uint64_t ns, elapsed;
                if (!m->continuous || !rc5_map_project(m, rx, &ns, &elapsed))
                    continue;
                if ((uint64_t)m->age_us + elapsed / 1000 >= 500000)
                    continue;
                printf("W %" PRIu64 " %" PRIu64 " %" PRId64 "\n",
                       m->effective, (rx - m->effective) / 16, (int64_t)ns - (int64_t)tx);
            }
        }
        state.reference = (struct rc5_reference){.rx = rx, .parent_tx_ns = tx,
            .completed_at = at, .valid = true, .bound = RC5_UNKNOWN};
        if (rc5_rate_add(&fit, &state.reference) &&
            rc5_clock_discipline(&clock, &state, &fit, &rate)) {
            frozen[n % 16] = clock.map[(clock.head + 3) % 4];
            if (frozen[n % 16].continuous)
                printf("M %" PRIu64 "\n", at);
        }
        ++n;
    }
    return !feof(stdin) || !n || clock.step_fences;
}
