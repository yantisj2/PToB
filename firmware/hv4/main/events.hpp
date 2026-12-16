// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
namespace hv4::gm {
struct Evidence {
    uint32_t coherent, rejected, missing;
    const char *epoch;
};
struct Event {
    uint64_t at, since;
    uint32_t sequence, before, after, cause, blockers, reason, failure, publications;
    uint32_t generation, coherent, rejected, pps_us, rmc_us, sample_us, poll_us, lag_us;
    char epoch[28];
};
struct History {
    uint32_t total, resets, losses, max_sample, max_poll;
    uint32_t regressions, backward_us;
};
History history();
Event event(uint32_t sequence);
}
