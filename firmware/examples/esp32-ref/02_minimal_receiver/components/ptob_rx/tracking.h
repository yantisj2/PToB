// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { PTOB_ACQUIRE_US = 250000, PTOB_RC1_US = 300000, PTOB_TRACK_US = 375000, PTOB_TRAIN_US = 8000000 };
typedef struct {
    uint64_t since, original, effective, until;
    bool settled;
} PtobTracking;

bool ptob_tracking_current(const PtobTracking *, uint64_t now);
uint32_t ptob_tracking_limit(const PtobTracking *, unsigned depth, uint64_t now);
bool ptob_tracking_map(PtobTracking *, unsigned depth, uint64_t original, uint32_t inherited, uint64_t now,
                       uint64_t until, bool trained, bool stream_ok);
