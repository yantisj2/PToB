/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "group_join.h"
#include <assert.h>
#include <stdio.h>

static void admission(void) {
  struct r2_join_record j = {.kind = R2_JOIN_ACCEPT,
                             .sender = 1,
                             .receiver = 2,
                             .sender_boot = 3,
                             .receiver_boot = 4,
                             .client_nonce = 5,
                             .server_nonce = 6,
                             .sequence = 7,
                             .name = "synthetic",
                             .root = 1,
                             .root_boot = 3,
                             .source_epoch = 1,
                             .publication = 1,
                             .source_flags = 1,
                             .source_bound_us = 1,
                             .utc_us = 1791500000000000,
                             .remaining_us = 1500000};
  struct r2_join_time out;
  for (int delta = -1; delta <= 1; delta++) {
    /* 100 ms RTT contributes 50 ms half-round plus 264 us drift/quantization.
     */
    assert(r2_group_join_time(&out, &j, 1, 100001, 49736 + delta) ==
           (delta < 0));
    if (delta < 0)
      assert(out.uncertainty_us == 99999);
    assert(r2_group_join_time(&out, &j, 1, 1001, 50000 + delta) ==
           (delta <= 0));
    j.source_bound_us = 50000 + delta;
    assert(r2_group_join_time(&out, &j, 1, 1001, 1) == (delta <= 0));
    j.source_bound_us = 1;
    /* The default uncertainty gate closes before the independent RTT limit. */
    assert(!r2_group_join_time(&out, &j, 1, 250001 + delta, 50000));
#ifdef OWNER
    assert(r2_group_join_rc_time(&out, &j, 1, 250001 + delta, 50000) ==
           (delta < 0));
#elif defined(SUBSET)
    assert(r2_group_join_time_limit(&out, &j, 1, 250001 + delta, 50000,
                                    200000) == (delta < 0));
    assert(r2_group_join_time_limit(&out, &j, 1, 1001, 1, 200000 + delta) ==
           (delta <= 0));
#endif
#if defined(OWNER) || defined(SUBSET)
    if (delta < 0) {
#ifdef SUBSET
      assert(r2_group_join_time_limit(&out, &j, 1, 250000, 50000, 200000));
#endif
      assert(out.uncertainty_us == 175564);
    }
#endif
    j.remaining_us = 1000 + 500 + 66 + delta;
    assert(r2_group_join_time(&out, &j, 1, 1001, 500) == (delta > 0));
    if (delta > 0)
      assert(out.until == 1002);
    j.remaining_us = 1500000;
    struct r2_join_time anchor = {.utc_us = j.utc_us, .uncertainty_us = 99800};
    uint64_t upper,
        deadline = r2_group_anchor_deadline(100, anchor.uncertainty_us);
    assert(deadline == 75000100);
    assert(r2_group_coarse_upper(&anchor, 100, deadline + delta, &upper) ==
           (delta < 0));
  }
}
#ifdef OWNER
#include "rc_depth_display.h"
#include "rc_phase_policy.h"

static struct rc5_clock local_clock;
static struct rc5_state timing;
static struct rc5_origin current_origin;
static uint64_t discipline_at, parent_count0_at;
static struct { bool valid; } fit = {true};
static bool parent_known = true, holdover_expired;
#include "precision_map.inc"

static void renewal(void) {
  struct rc5_admission a = {.parent_boot = 1, .root_boot = 2, .root_epoch = 3,
      .parent_train = 4, .parent_epoch = 5, .now_tick = 16,
      .root_lo_ns = 999999999, .root_hi_ns = 1000000000,
      .root_expires_ns = 2000000000};
  assert(rc5_bind(&timing, &a));
  discipline_at = a.now_tick;
  current_origin.expires = a.root_expires_ns;
  local_clock = (struct rc5_clock){.count = 1, .head = 1,
      .parent_boot = 1, .root_boot = 2, .root_epoch = 3, .parent_epoch = 5,
      .hold_ticks = RC7_DEEP_HOLD_TICKS,
      .map = {{.effective = 16, .anchor_tick = 16, .anchor_ns = 1000000000,
               .generation = 1, .continuous = true}}};
  struct rc5_stamp stamp;
  assert(precision_map_at(16, &stamp));
  for (int d = -1; d <= 1; d++) {
    timing.context_until = 1600;
    assert(precision_map_at(1600 + d, &stamp) == (d < 0));
    timing.context_until = 16000;
    current_origin.expires = 1000000000 + 1000 + d;
    assert(precision_map_at(32, &stamp) == (d > 0));
    current_origin.expires = a.root_expires_ns;
  }
  const uint64_t stale = discipline_at + 16 * rc5_lock_limit(&timing);
  a.now_tick = stale;
  a.publication_floor = 9;
  assert(rc5_bind(&timing, &a));
  assert(precision_map_at(stale - 16, &stamp));
  assert(!precision_map_at(stale, &stamp) && stamp.state == RC5_HELD);
  assert(rc_depth_display_until(&local_clock, &timing, 1, current_origin.expires,
      RC_DEPTH_DISPLAY_AGE_US, discipline_at, stale, 1) > 1);
  assert(!precision_map_at(stale, &stamp));
  a.now_tick = discipline_at + local_clock.hold_ticks;
  assert(rc5_bind(&timing, &a));
  assert(!rc5_clock_capture(&local_clock, &timing, a.now_tick, &stamp));
}

static void check_map(struct rc5_state *s, unsigned limit) {
  assert(rc5_lock_limit(s) == limit);
  struct rc5_clock c = {.count = 1, .head = 1, .hold_ticks = RC_FIELD_HOLD_TICKS};
  c.map[0] = (struct rc5_map){.effective = 16,
                              .anchor_tick = 16,
                              .anchor_ns = 1000000000,
                              .generation = 1,
                              .age_us = 200000,
                              .continuous = true};
  struct rc5_stamp stamp;
  for (int d = -1; d <= 1; d++) {
    assert(rc5_clock_capture(&c, s, 16 + (limit - 200000 + d) * 16, &stamp));
    assert(stamp.age_us == limit + d &&
           stamp.state == (d < 0 ? RC5_LOCKED : RC5_HELD));
    c.hold_ticks = RC_FIELD_HOLD_TICKS;
    assert(rc5_clock_capture(&c, s, 16 + c.hold_ticks + d, &stamp) == (d < 0));
    c.hold_ticks = RC7_DEEP_HOLD_TICKS;
    assert(rc5_clock_capture(&c, s, 16 + c.hold_ticks + d, &stamp) == (d < 0));
  }
}
static void clocks(void) {
  struct rc5_state s = {
      .bound = true, .self = 1, .routes = {.dynamic = true, .count = 2}};
#ifdef R2_MHAT
  check_map(&s, 300000);
#else
  check_map(&s, 250000);
  s.continuity = true;
  check_map(&s, 375000);
#ifdef R2_HT1
  s.self = 2;
  s.routes.count = 3;
  s.routes.node[1].depth = 1;
  s.routes.node[1].transmitter = true;
  s.routes.node[2].parent = 1;
  check_map(&s, 500000);
  s.self = 3;
  s.routes.count = 4;
  s.routes.node[2].depth = 2;
  s.routes.node[2].transmitter = true;
  s.routes.node[3].parent = 2;
  check_map(&s, 625000);
#endif
#endif
}
#endif
int main(void) {
  admission();
#ifdef OWNER
  clocks();
  renewal();
#endif
  return 0;
}
