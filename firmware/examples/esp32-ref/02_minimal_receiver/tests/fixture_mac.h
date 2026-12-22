// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include "fixture.h"
#include <string.h>

bool ptob_rx_hmac(const uint8_t key[32], const uint8_t *data, size_t len, uint8_t mac[32])
{
    if (memcmp(key, TEST_KEY, sizeof TEST_KEY)) return false;
    for (unsigned i = 0; i < sizeof MACS / sizeof MACS[0]; ++i) {
        if (len == MACS[i].len && !memcmp(data, MACS[i].input, len)) {
            memcpy(mac, MACS[i].mac, 32);
            return true;
        }
    }
    return false; // Reject unknown input, including mutations of a signed record.
}
