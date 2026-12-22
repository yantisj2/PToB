// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>

namespace ptob {
// Single main-loop owner. Attribute each interval to the preceding observation.
// Never derive permission from these totals. A reader must also verify boot,
// lineage and observation gaps before scoring a window.
struct QualificationTime {
    uint64_t at = 0, down = 0, max_gap = 0;
    uint32_t losses = 0;
    bool qualified = false, initialized = false;

    void sample(uint64_t now, bool ready) {
        if (initialized) {
            if (now < at) {
                max_gap = UINT64_MAX;
                return;
            }
            const auto elapsed = now - at;
            if (elapsed > max_gap) max_gap = elapsed;
            if (!qualified) down += elapsed;
            else if (!ready && losses != UINT32_MAX) ++losses;
        }
        initialized = true;
        qualified = ready;
        at = now;
    }
};
}
