/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Main owns admission and polling. Protect the log worker's completion callback
 * and all accesses to this state with the same critical section. */
struct ptob_restart {
    uint64_t nonce, request_us;
    bool prepared, completed;
};

static inline bool ptob_restart_request(struct ptob_restart *r, uint64_t nonce,
                                        uint64_t now, bool ready)
{
    if (!r->prepared || r->nonce || !nonce || !ready) return false;
    r->nonce = nonce;
    r->request_us = now;
    r->completed = false;
    return true;
}

static inline void ptob_restart_frame(struct ptob_restart *r, uint64_t nonce, uint64_t request)
{
    if (nonce && nonce == r->nonce && request == r->request_us) r->completed = true;
}

static inline bool ptob_restart_poll(struct ptob_restart *r, uint64_t now,
                                     bool ready, bool tx_done)
{
    if (!r->nonce) return false;
    bool live = ready && now >= r->request_us && now - r->request_us < 1500000;
    if (live && !(r->completed && tx_done)) return false;
    r->nonce = 0;
    r->prepared = false;
    return live;
}
