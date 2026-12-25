/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "runtime.h"
struct ps_runtime r2_runtime;
#include "lora_ram_fixture.h"

/* Run the same executable for both initial modes. No designated transmitter. */
int main(int argc, char **argv)
{
    assert(argc == 2);
    unsigned scenario = atoi(argv[1]);
    bool rc = scenario == 1;
    if (scenario >= 2) {
        r2_runtime.lora_profile = scenario == 10 ? 11 : scenario >= 6 ? (scenario % 2 ? 10 : 9) : 0;
        r2_runtime.role = scenario == 5 ? 2 : 1;
        r2_runtime.lora = scenario == 4 ? 3 : (scenario == 3 || scenario == 6 || scenario == 7) ? 1 : 2;
        assert(!ps_transmitter(&r2_runtime, 2, 0, 1));
        assert(!ps_transmitter(&r2_runtime, 2, 22, 0));
        r2_lora_init(2, 22, ps_transmitter(&r2_runtime, 2, 22, test_group.id), &test_group);
        const bool tx = scenario == 2 || scenario >= 8;
        const unsigned schedule = !tx || scenario == 10 ? 11 : scenario == 9 ? 10 : scenario == 8 ? 9 : 12;
        assert(LP_SCHEDULE == schedule && scan.automatic == !tx);
        if (schedule == 12) assert(LP_SELECTOR == 8 && lp_delay_ns() == 0);
        if (schedule == 11) assert(lp_delay_ns() == R2_LORA_HF_DELAY_NS);
        if (schedule == 10) assert(lp_delay_ns() == R2_LORA_SR_DELAY_NS);
        if (schedule == 9) assert(lp_delay_ns() == R2_LORA_MR_DELAY_NS);
        assert(transmitter == tx);
        assert(!!(atomic_get(&flags)&REQUESTED) == (scenario != 4));
        r2_lora_control(true, true, RC8_SELECT_NONE);
        step();
        assert(!txs);
        return 0;
    }
    r2_lora_init(2, 22, 0, &test_group);
    assert(!transmitter && !transmitter_factory);
    step();
    assert(!owner.active);
    for (unsigned i = 0; i < 3; i++, rc = !rc) {
        r2_lora_control(rc, true, RC8_SELECT_NONE);
        step();
        assert(owner.active && owner.listening && !transmitter && !txs);
        if (rc) assert(r2_lora_mode_request(true) == -EACCES);
        r2_lora_control(rc, false, RC8_SELECT_NONE);
        for (unsigned n = 0; n < 50 && owner.active; ++n) step();
        assert(!owner.active && !atomic_get(&faulted));
    }
    return 0;
}
