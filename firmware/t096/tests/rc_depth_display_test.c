/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "rc_depth_display.h"
#include <assert.h>

#define TICKS(us) ((uint64_t)(us) * 16)

int main(void) {
  const uint64_t captured = TICKS(1000000);
  const uint64_t issued = 1000000000u;
  const uint64_t from_source = 300000000u;
  const uint64_t now_us = 5000000u;
  struct rc5_clock clock = {
      .map = {{.effective = captured, .anchor_tick = captured,
               .anchor_ns = issued + from_source, .continuous = true,
               .age_us = 400000u, .bound = RC5_UNKNOWN}},
      .head = 1, .count = 1, .root_boot = 1, .parent_boot = 2,
      .root_epoch = 3, .parent_epoch = 4, .hold_ticks = TICKS(750000)};
  struct rc5_state scope = {.bound = true, .root_boot = 1, .parent_boot = 2,
      .root_epoch = 3, .parent_epoch = 4, .context_until = captured + TICKS(1000000)};
  const uint64_t source_end = issued + 1000000000u;

  struct rc5_stamp stamp;
  assert(rc5_clock_capture(&clock, &scope, captured, &stamp));
  assert(stamp.state == RC5_HELD && stamp.bound == RC5_UNKNOWN);
  assert(!rc_depth_display_until(&clock, &scope, issued, source_end, 250000,
                                captured, captured, now_us));
  assert(rc_depth_display_until(&clock, &scope, issued, source_end, 500000,
                                captured, captured, now_us) == now_us + 99969);
  assert(rc_depth_display_until(&clock, &scope, issued, source_end, RC_DEPTH_DISPLAY_AGE_US,
                                captured, captured, now_us) == now_us + 349894);

  /* The original source, model or session expiry may win independently. */
  assert(rc_depth_display_until(&clock, &scope, issued, issued + 412345000,
                                750000, captured, captured, now_us) == now_us + 112232);
  assert(!rc_depth_display_until(&clock, &scope, issued, issued + from_source,
                                750000, captured, captured, now_us));
  assert(!rc_depth_display_until(&clock, &scope, issued + from_source + 1, source_end,
                                750000, captured, captured, now_us));
  scope.context_until = captured + TICKS(45000);
  assert(rc_depth_display_until(&clock, &scope, issued, source_end, 750000,
                                captured, captured, now_us) == now_us + 44999);
  clock.hold_ticks = TICKS(12000);
  assert(rc_depth_display_until(&clock, &scope, issued, source_end, 750000,
                                captured, captured, now_us) == now_us + 11999);

  /* Phase and rate change real expiry, so extrapolate the immutable map. */
  clock.map[0].ppb = -300000;
  uint64_t earlier = rc_depth_display_until(&clock, &scope, issued, issued + 301000000,
                                             750000, captured, captured, now_us);
  assert(earlier == now_us + 999);
  assert(!rc_depth_display_until(&clock, &scope, issued, source_end, 750000,
                                captured, captured, UINT64_MAX - 1));
  clock.map[0].continuous = false;
  assert(!rc_depth_display_until(&clock, &scope, issued, source_end, 750000,
                                captured, captured, now_us));
  clock.map[0].continuous = true;
  ++scope.parent_epoch;
  assert(!rc_depth_display_until(&clock, &scope, issued, source_end, 750000,
                                captured, captured, now_us));
}
