/* Copyright (c) 2026 Jonathan Yantis. MIT.
 * This board has no independently measured receive phase calibration.
 * Do not import T096's empirical board/run-specific phase correction.
 */
#pragma once
#define RC_DIRECT_PPS_CORRECTION_NS 0
#ifdef MHAT_CONTROLLER_CHECK
#include <stdbool.h>
#include <stdint.h>
static inline bool r2_empirical_phase_ns(int64_t raw,int64_t *out){
    if(!out)return false;
    *out=raw;
    return true;
}
#endif
