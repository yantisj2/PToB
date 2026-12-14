/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

/* Offline cold-start policy. Owned by a single worker, no controller calls.
 * A token identifies one uninterrupted cold dwell, never a mesh or a grant.
 * Call cancel on scope change, leader observation, standby or role exit.
 * Missing/aborted observations are never submitted as quiet samples. */
struct gm7_survey {
  uint64_t token;
  uint8_t heard[2][37], busy[2][37];
};

static inline void gm7_survey_cancel(struct gm7_survey *s) {
  memset(s, 0, sizeof *s);
}

static inline void gm7_survey_begin(struct gm7_survey *s, uint64_t token) {
  gm7_survey_cancel(s);
  s->token = token;
}

static inline void gm7_survey_observe(struct gm7_survey *s, uint64_t token,
                                       uint32_t elapsed_ms, unsigned channel,
                                       bool busy) {
  if (!token || token != s->token || elapsed_ms >= 60000 || channel >= 37)
    return;
  unsigned half = elapsed_ms / 30000;
  if (s->heard[half][channel] == UINT8_MAX)
    return;
  ++s->heard[half][channel];
  s->busy[half][channel] += busy;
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
  if (!token || s->token != token || elapsed_ms < 60000)
    return false;
  uint16_t score[37] = {0};
  unsigned quietest = 1000;
  for (unsigned i = 0; i < 37; ++i) {
    unsigned minimum = 1000;
    for (unsigned h = 0; h < 2; ++h) {
      unsigned n = s->heard[h][i], bad = s->busy[h][i];
      unsigned rate = n >= 12 && bad >= 2 ? 1000 * bad / n : 0;
      if (rate < minimum)
        minimum = rate;
    }
    score[i] = minimum;
    if (s->heard[0][i] >= 12 && s->heard[1][i] >= 12 && minimum < quietest)
      quietest = minimum;
  }
  gm7_survey_cancel(s);
  uint8_t candidate[5] = {255,255,255,255,31};
  for (unsigned removed = 0; removed < 16; ++removed) {
    unsigned worst = 0;
    for (unsigned i = 1; i < 37; ++i)
      if (score[i] > score[worst])
        worst = i;
    /* Uniform congestion offers no evidence to narrow the hopping set. */
    if (score[worst] < 125 || score[worst] < quietest + 50) {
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
