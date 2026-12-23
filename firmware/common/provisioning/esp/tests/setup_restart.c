/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "../setup_restart.h"
#include <assert.h>

int main(void)
{
    struct ptob_restart r = {0};
    assert(!ptob_restart_request(&r, 5, 20, true));
    r.prepared = true;
    assert(!ptob_restart_request(&r, 0, 20, true));
    assert(!ptob_restart_request(&r, 5, 20, false));
    assert(ptob_restart_request(&r, 5, 20, true));
    assert(!ptob_restart_request(&r, 6, 21, true));
    ptob_restart_frame(&r, 5, 19);
    ptob_restart_frame(&r, 4, 20);
    assert(!ptob_restart_poll(&r, 22, true, true));
    ptob_restart_frame(&r, 5, 20);
    assert(!ptob_restart_poll(&r, 23, true, false));
    assert(ptob_restart_poll(&r, 24, true, true));
    assert(!ptob_restart_poll(&r, 25, true, true));
    for (int i = 0; i < 3; ++i) {
        r.prepared = true;
        assert(ptob_restart_request(&r, 5, 20, true));
        ptob_restart_frame(&r, 5, 20);
        uint64_t now = i == 0 ? 1500020 : i == 1 ? 19 : 25;
        assert(!ptob_restart_poll(&r, now, i != 2, true));
        assert(!r.nonce && !r.prepared);
    }
    return 0;
}
