// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "../qualification_time.hpp"
#include <cassert>

int main() {
    ptob::QualificationTime gate;
    gate.sample(0, true);
    // More transitions than the N30 eight-event journal can retain.
    for (unsigned i = 0; i < 30; ++i) {
        gate.sample(i * 100 + 95, false);
        gate.sample(i * 100 + 100, true);
    }
    assert(gate.at == 3000 && gate.down == 150 && gate.losses == 30);
    assert(gate.qualified && gate.max_gap == 95);
    gate.sample(3000, false);
    gate.sample(3010, false);
    assert(gate.down == 160 && gate.losses == 31);
    gate.sample(3001, true);
    assert(gate.max_gap == UINT64_MAX && !gate.qualified && gate.at == 3010);
}
