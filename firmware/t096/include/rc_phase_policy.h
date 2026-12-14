/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Jonathan Yantis.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#define RC7_DEEP_HOLD_TICKS UINT64_C(12000000) /* RC2–RC4 local oscillator ticks at 16 MHz */
/* SID 12 remains the 16 Hz root. Each 32 Hz relay frame has four
 * half-width phases, including an empty root phase between GM events.
 * Retry backoff and the RF drift step limit retain their wall-clock units. */
#ifdef R2_RC_DIVERSITY
#define RC_RELAY_SID 14
#define RC_RELAY_PA_UNITS 25
#else
#define RC_RELAY_SID 12
#define RC_RELAY_PA_UNITS 50
#endif
#define RC_RELAY_PERIOD_TICKS (RC_RELAY_PA_UNITS * UINT64_C(20000))
#define RC_RELAY_PERIOD_NS (RC_RELAY_PA_UNITS * INT64_C(1250000))
#define RC_RELAY_SLOT_NS (RC_RELAY_PERIOD_NS / 4)
#define RC_PHASE_START_SPIN_US 2000u
#define RC_PHASE_START_LATE_TICKS UINT64_C(4000)
#define RC_PHASE_FRAME_TICKS UINT64_C(1000000)
#define RC_PHASE_RETRY_MAX_SHIFT 4u
/* Clip the local correction lifetime to its admitted session, including
 * when the hardware counter is close to UINT64_MAX. */
static inline uint64_t rc_map_hold_until(uint64_t effective, uint64_t discipline,
                                         uint64_t hold_ticks, uint64_t session_until) {
  uint64_t start = effective < discipline ? effective : discipline;
  if (start >= session_until || session_until - start <= hold_ticks)
    return session_until;
  return start + hold_ticks;
}
struct rc_phase_retry {
  uint64_t until;
  uint8_t shift;
};

static inline bool rc_phase_start_due(uint64_t target, uint64_t tick) {
  return tick >= target && tick - target <= RC_PHASE_START_LATE_TICKS;
}

/* Back off an illegal local transmission without delaying upstream receive.
 * One unsuccessful start can retry after one frame. Repeated failures reach
 * a one-second delay. A valid TX clears the penalty after a quiet interval. */
static inline void rc_phase_retry_failed(struct rc_phase_retry *retry,
                                         uint64_t tick) {
  uint64_t delay = RC_PHASE_FRAME_TICKS << retry->shift;
  retry->until = tick <= UINT64_MAX - delay ? tick + delay : UINT64_MAX;
  if (retry->shift < RC_PHASE_RETRY_MAX_SHIFT)
    ++retry->shift;
}

static inline void rc_phase_retry_valid(struct rc_phase_retry *retry,
                                        uint64_t tick) {
  if (retry->shift && tick >= retry->until &&
      tick - retry->until >= 16 * RC_PHASE_FRAME_TICKS)
    *retry = (struct rc_phase_retry){0};
}

/* Correct slow relative RF drift before consuming slot clearance. Keep a 250us
 * deadband, one fractional 8us step per >=62.5ms using the ticker remainder,
 * and never salvage an illegal/stale event. Numerical clock maps are separate.
 * This is an experimental bounded RF-placement servo, not a precision bound. */
static inline int rc_phase_step(int64_t error_ns, int64_t clearance_ns,
                                uint64_t tx, uint64_t now, uint64_t previous,
                                bool admitted) {
  if (!admitted || clearance_ns <= 250000 || now < tx || now-tx >= 1000000 ||
      (previous && (tx < previous || tx-previous < 1000000)) ||
      error_ns > clearance_ns || error_ns < -clearance_ns)
    return 0;
  return error_ns > 250000 ? 1 : error_ns < -250000 ? -1 : 0;
}
