/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "lora_ram_fixture.h"

/* Run the same executable for both initial modes. No designated transmitter. */
int main(int argc, char **argv)
{
    assert(argc == 2);
    bool rc = atoi(argv[1]) != 0;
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
