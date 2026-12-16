/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include "rc_boundary.h"

#define RC_DEPTH_DISPLAY_AGE_US 750000u

/* Display permission for an already-selected continuous map. Work in
 * hardware time and keep the original signed source interval exclusive. */
static inline uint64_t rc_depth_display_until(const struct rc5_clock *clock,
    const struct rc5_state *scope, uint64_t issued, uint64_t expires,
    uint32_t age_limit, uint64_t discipline, uint64_t tick, uint64_t at_us) {
  struct rc5_stamp stamp;
  if (!discipline || tick < discipline || tick - discipline >= clock->hold_ticks ||
      tick >= scope->context_until || !rc5_clock_capture(clock, scope, tick, &stamp) ||
      !stamp.pll_tracking || stamp.age_us >= age_limit ||
      stamp.ns < issued || stamp.ns >= expires)
    return 0;

  uint64_t room = clock->hold_ticks - (tick - discipline);
  if (room > scope->context_until - tick)
    room = scope->context_until - tick;
  uint64_t until = (room - 1) / 16;
  /* The native servo allows 300 ppm rate error and up to 1 us of phase
   * slew per second. Use conservative elapsed and projected-source limits. */
  uint64_t age_room = (uint64_t)(age_limit - stamp.age_us - 1) * 9997 / 10000;
  uint64_t source_room = (expires - stamp.ns - 1) / 1001;
  if (until > age_room)
    until = age_room;
  if (until > source_room)
    until = source_room;

  /* Check the immutable map at the chosen endpoint as well as now. */
  struct rc5_stamp end;
  return until && at_us <= UINT64_MAX - until &&
      rc5_clock_capture(clock, scope, tick + until * 16, &end) &&
      end.generation == stamp.generation && end.pll_tracking &&
      end.age_us < age_limit && end.ns >= stamp.ns && end.ns < expires
      ? at_us + until : 0;
}
