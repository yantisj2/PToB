/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include "lora_passive_schedule.h"

/* Explicit header, preamble 12 and 8 header symbols. Engineering prior
 * only, before board-specific calibration. No Nordic radio residual. */
#define SX1262_MR_DELAY_NS 49664000u
#define SX1262_LR_DELAY_NS 99328000u
#define SX1262_GAP_MS ((uint32_t)((LP_BEAT_US+LP_CADENCE_BOUND_US+LP_PENDING_US)/1000))

/* Called once before opening the radio, or with a drained OFF owner.
 * lp_radio_setting is the codec's shared schedule and correction word. */
static inline void sx1262_profile(bool mr){
 __atomic_store_n(&lp_radio_setting,mr?SX1262_MR_DELAY_NS+1:0,__ATOMIC_RELAXED);
}
