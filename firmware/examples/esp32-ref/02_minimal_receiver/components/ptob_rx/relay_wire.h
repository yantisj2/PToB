// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include "direct_wire.h"

enum { PTOB_RQ_BYTES = 216, PTOB_RELAY_LEASE_US = 360000000 };
typedef struct {
    uint64_t client, boot, nonce, challenge, sent_us;
    uint32_t sequence;
} PtobDemand;
typedef enum { RQ_INVALID, RQ_PENDING, RQ_READY } PtobReply;

// A complete SID 13 report can nominate a candidate. Only fresh admission grants a lease.
bool ptob_relay_locator(const PtobTrust *, uint64_t self, const uint8_t *ad, size_t len, PtobLocator *);
bool ptob_relay_request(const PtobTrust *, const PtobLocator *, PtobDemand *,
                        const uint8_t capability[PTOB_RQ_BYTES], uint8_t out[PTOB_RQ_BYTES]);
PtobReply ptob_relay_reply(const PtobTrust *, const PtobLocator *, const PtobDemand *,
                           const uint8_t wire[PTOB_RQ_BYTES], uint64_t now, PtobGmAnchor *);
bool ptob_rc7_read(const PtobTrust *, const PtobLocator *, const uint8_t *, size_t, PtobFrame *);
