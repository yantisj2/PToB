/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* Owner observations only. Neither hypothesis controls RF, admission or UTC. */
struct rc_recovery_stats {
  uint32_t version, samples, established, refusals, one, two, one_tx, two_tx;
  uint32_t last_one_us, last_two_us, lost_raw, lost_history, hard_fences, flags;
  uint32_t reserved[2];
};
_Static_assert(sizeof(struct rc_recovery_stats)==64,"diagnostic page");
struct rc_recovery_shadow {
  struct rc_recovery_stats stats;
  uint64_t original, outage, active;
  uint8_t fresh, witnessed;
  bool established, instantaneous;
};

static inline void rc_recovery_fence(struct rc_recovery_shadow *s) {
  if (s->established) ++s->stats.hard_fences;
  s->original = s->outage = s->active = 0;
  s->fresh = s->witnessed = 0;
  s->established = s->instantaneous = false;
  s->stats.flags = 0;
}

/* Scope includes the original lease and train-retention deadlines. An
 * ordinary count-zero observation fails instantaneous without redefining
 * scope. An unmatched nonempty original cannot change discipline-original. */
static inline void rc_recovery_observe(struct rc_recovery_shadow *s, uint64_t tick,
    uint64_t original, uint64_t committed, bool scope, bool settled, bool instantaneous) {
  s->stats.version = 1;
  ++s->stats.samples;
  if (!scope || !original || original > committed || committed > tick ||
      (s->original && original < s->original)) {
    rc_recovery_fence(s);
    return;
  }
  if (!s->established) return;
  s->instantaneous = instantaneous;
  if (settled) {
    s->outage = s->active = 0;
    s->fresh = s->witnessed = 0;
    s->original = original;
  } else if (!s->outage || !instantaneous) {
    if (!s->outage) {
      s->outage = tick;
      if (instantaneous) ++s->stats.lost_history;
      else ++s->stats.lost_raw;
    }
    s->fresh = s->witnessed = 0;
    s->original = original;
    ++s->stats.refusals;
  } else if (original > s->original) {
    s->original = original;
    s->active = committed;
    if (s->fresh < 2) ++s->fresh;
    if (s->fresh == 1) ++s->stats.one;
    if (s->fresh == 2 && !(s->witnessed & 4)) {
      ++s->stats.two;
      s->witnessed |= 4;
    }
  }
  s->stats.flags = (uint32_t)s->established | ((uint32_t)instantaneous << 1) |
                    ((uint32_t)(s->fresh >= 1) << 2) | ((uint32_t)(s->fresh >= 2) << 3);
}

/* Only the existing physical TX association establishes a train. A warm
 * hypothesis additionally needs a TX after that qualified original's commit. */
static inline void rc_recovery_tx(struct rc_recovery_shadow *s, uint64_t tick,
    uint64_t original, bool published, bool qualified) {
  if (published) {
    if (!s->established) ++s->stats.established;
    s->established = true;
    s->original = original;
    return;
  }
  if (!qualified || !s->established || !s->outage || !s->instantaneous ||
      !s->fresh || tick <= s->active || tick < s->outage) return;
  uint64_t delay = (tick - s->outage) / 16;
  if (!(s->witnessed & 1)) {
    s->witnessed |= 1;
    ++s->stats.one_tx;
    s->stats.last_one_us = delay > UINT32_MAX ? UINT32_MAX : (uint32_t)delay;
  }
  if (s->fresh >= 2 && !(s->witnessed & 2)) {
    s->witnessed |= 2;
    ++s->stats.two_tx;
    s->stats.last_two_us = delay > UINT32_MAX ? UINT32_MAX : (uint32_t)delay;
  }
}
