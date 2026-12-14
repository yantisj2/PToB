/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include "rc_stream_quality.h"
#include "rc_boundary.h"

/* Observation only. The live history, leases, discipline and output owners
 * have no reference to this object. Stats are modulo 2^32 per RC run. */
enum { RC_TRIAL_275, RC_TRIAL_300, RC_TRIAL_COUNT };
/* Page 30e keeps the alternate endpoint for a paired comparison. */
static inline uint32_t rc_control_limit(unsigned i, uint32_t live_limit) {
  if (i == RC_TRIAL_275) return 275000u;
  return live_limit == RC5_LOCK_US ? RC1_HT1_LOCK_US : RC5_LOCK_US;
}
struct rc_age_stats {
  uint32_t version, live_limit, shadow_limit, samples;
  uint32_t observed_us, live_us, shadow_us, extra_us;
  uint32_t live_drops, shadow_drops, skipped, flags;
  uint32_t age_us, live_total, shadow_total, at_ms;
};
_Static_assert(sizeof(struct rc_age_stats) == 64, "diagnostic page");
struct rc_age_shadow {
  struct rc_stream_sample window;
  struct rc_age_stats stats;
  uint64_t last;
};

static inline void rc_age_sample(struct rc_age_shadow *s,
                                 const struct rc_stream_sample *live,
                                 uint64_t now, bool permitted, uint32_t age,
                                 uint32_t live_limit, uint32_t trial_limit) {
  struct rc_age_stats *d = &s->stats;
  bool actual = permitted && age < live_limit && rc_stream_settled(live);
  bool trial = permitted && age < trial_limit && rc_stream_settled(&s->window);
  uint64_t gap = now - s->last;
  if (d->version && gap <= 250000) {
    d->observed_us += gap;
    if (d->flags & 1) d->live_us += gap;
    if (d->flags & 2) d->shadow_us += gap;
    if ((d->flags & 3) == 2) d->extra_us += gap;
    if ((d->flags & 1) && !actual) ++d->live_drops;
    if ((d->flags & 2) && !trial) ++d->shadow_drops;
  } else if (d->version) {
    ++d->skipped;
  }
  s->last = now;
  d->version = 1;
  d->live_limit = live_limit;
  d->shadow_limit = trial_limit;
  ++d->samples;
  d->flags = actual | (trial << 1) | (permitted << 2);
  d->age_us = age;
  d->live_total = live->total;
  d->shadow_total = s->window.total;
  d->at_ms = now / 1000;
}
