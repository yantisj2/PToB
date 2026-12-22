// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "rc7_tx_reference.hpp"
#include <cassert>

using namespace v12;

int main() {
    for (const int rate : {-25000, 0, 25000}) {
        const G1ClockPrediction model{20000000, 1000000000, 0, double(rate), 0};
        constexpr uint64_t tx = 21000000;
        const auto raw = model.relative_at(tx);
        Rc7TxReference::Projection p;
        assert(Rc7TxReference::project(model, tx, 22000000, 1, false, 0, p));
        assert(p.raw_ns == raw && p.address20 == tx + 800);
        assert(p.emitted_ns == model.relative_at(p.address20) + EXPECTED_NS);
        assert(!Rc7TxReference::project(model, tx, tx + 799, 1, false, 0, p));
        // A legacy total is already relative to the programmed endpoint.
        assert(Rc7TxReference::project(model, tx, 22000000, 1, true, 50909, p));
        assert(p.emitted_ns == raw + 50909);
    }
}
