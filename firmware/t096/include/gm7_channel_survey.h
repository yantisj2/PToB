/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* lead is the controller's modulo counter difference. A past deadline
 * wraps to a large value and must never arm the receive timer. */
static inline bool gm7_survey_has_lead(uint32_t lead, uint32_t minimum,
                                       uint32_t maximum) {
  return lead >= minimum && lead <= maximum;
}

static inline bool gm7_survey_clearance(uint64_t now, uint64_t nominal) {
  return nominal > now && nominal - now > 10000;
}

/* A source withdrawal retains the last local scope until re-election.
 * It is not a foreign incumbent. Preserve only the radio configuration,
 * never a grant, a clock fit or permission to transmit. */
static inline bool gm7_survey_local_scope(uint64_t active, uint64_t active_boot,
                                          uint64_t self, uint64_t boot,
                                          bool armed, bool incumbent) {
  return self && boot && active == self && active_boot == boot &&
         !armed && !incumbent;
}

/* Cold-start policy. Owned by a single worker, no controller calls.
 * A token identifies one uninterrupted cold dwell, never a mesh or a grant.
 * Call cancel on scope change, leader observation, standby or role exit.
 * Missing/aborted observations are never submitted as quiet samples. */
struct gm7_survey {
  uint64_t token;
  uint32_t split_ms, end_ms;
  bool second;
  uint8_t heard[2][37], busy[2][37];
  uint8_t phase[2][2][37];
};

static inline void gm7_survey_cancel(struct gm7_survey *s) {
  memset(s, 0, sizeof *s);
}

static inline void gm7_survey_begin(struct gm7_survey *s, uint64_t token) {
  gm7_survey_cancel(s);
  s->token = token;
  s->split_ms = 30000;
  s->end_ms = 60000;
}

static inline void gm7_survey_observe(struct gm7_survey *s, uint64_t token,
                                       uint32_t elapsed_us, unsigned channel,
                                       bool busy) {
  if (!token || token != s->token || elapsed_us / 1000 >= s->end_ms || channel >= 37)
    return;
  unsigned half = elapsed_us / 1000 >= s->split_ms;
  /* Use completed RX timestamps. Skipped requests give no coverage.
   * Track both 100 ms and 100 TU (102.4 ms), independently per half. */
  s->phase[half][0][channel] |= 1u << ((elapsed_us % 100000) / 12500);
  s->phase[half][1][channel] |= 1u << ((elapsed_us % 102400) / 12800);
  if (s->heard[half][channel] == UINT8_MAX)
    return;
  ++s->heard[half][channel];
  s->busy[half][channel] += busy;
}

static inline bool gm7_survey_covered(const struct gm7_survey *s, unsigned h, unsigned ch) {
  return s->heard[h][ch] >= 12 && __builtin_popcount(s->phase[h][0][ch]) >= 7 &&
         __builtin_popcount(s->phase[h][1][ch]) >= 7;
}

/* Extend a thin half in one-second increments, never the GM election.
 * A half ends after 90 s even if the radio is unavailable. */
static inline unsigned gm7_survey_coverage(const struct gm7_survey *s, unsigned h) {
  unsigned count = 0;
  for (unsigned i = 0; i < 37; ++i)
    count += gm7_survey_covered(s, h, i);
  return count;
}
static inline void gm7_survey_extend(struct gm7_survey *s, uint32_t ms) {
  if (ms >= s->split_ms && !s->second) {
    if (ms < 90000 && gm7_survey_coverage(s, 0) < 37) {
      s->split_ms = ms < 89000 ? ms + 1000 : 90000;
      s->end_ms = s->split_ms + 30000;
    } else {
      s->second = true;
    }
  }
  if (ms >= s->end_ms && ms < s->split_ms + 90000 &&
      gm7_survey_coverage(s, 1) < 37)
    s->end_ms = ms < s->split_ms + 89000 ? ms + 1000 : s->split_ms + 90000;
}

/* Prefer persistent interference over a single burst. Sparse channels stay
 * available. Return false without touching the caller's existing map for a
 * hot path, stale survey or insufficient evidence. Never wait for coverage. */
static inline bool gm7_survey_finish(struct gm7_survey *s, uint64_t token,
                                     bool cold, uint32_t elapsed_ms,
                                     uint8_t map[5]) {
  if (!cold) {
    gm7_survey_cancel(s);
    return false;
  }
  if (!token || s->token != token || elapsed_ms < s->end_ms)
    return false;
  uint16_t score[37] = {0};
  unsigned quietest = 1000;
  for (unsigned i = 0; i < 37; ++i) {
    unsigned minimum = 1000;
    for (unsigned h = 0; h < 2; ++h) {
      unsigned n = s->heard[h][i], bad = s->busy[h][i];
      unsigned rate = gm7_survey_covered(s,h,i) && bad >= 2 ? 1000 * bad / n : 0;
      if (rate < minimum)
        minimum = rate;
    }
    score[i] = minimum;
    if (gm7_survey_covered(s,0,i) && gm7_survey_covered(s,1,i) && minimum < quietest)
      quietest = minimum;
  }
  /* A persistently busy band can be missed by a per-channel threshold.
   * Require three consecutive well-sampled channels, each at least 6%
   * busy in both halves. Do not bridge BLE primary 38 between 10 and 11,
   * infer missing neighbours or penalize a sparse channel. */
  uint64_t supported = 0;
  for (unsigned i = 0; i < 37; ++i)
    if (score[i] >= 60 && s->heard[0][i] >= 24 && s->heard[1][i] >= 24)
      supported |= UINT64_C(1) << i;
  uint64_t starts = supported & (supported >> 1) & (supported >> 2);
  starts &= ~(UINT64_C(3) << 9);
  uint64_t band = starts | (starts << 1) | (starts << 2);
  for (unsigned i = 0; i < 37; ++i)
    if (score[i] < 125 && !(band & (UINT64_C(1) << i)))
      score[i] = 0;
  gm7_survey_cancel(s);
  uint8_t candidate[5] = {255,255,255,255,31};
  for (unsigned removed = 0; removed < 16; ++removed) {
    unsigned worst = 0;
    for (unsigned i = 1; i < 37; ++i)
      if (score[i] > score[worst])
        worst = i;
    /* Uniform congestion offers no evidence to narrow the hopping set. */
    if (!score[worst] || score[worst] < quietest + 50) {
      if (!removed)
        return false;
      break;
    }
    candidate[worst / 8] &= ~(1u << (worst % 8));
    score[worst] = 0;
  }
  memcpy(map, candidate, sizeof candidate);
  return true;
}
