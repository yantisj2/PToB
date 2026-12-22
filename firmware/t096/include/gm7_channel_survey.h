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

/* Seven bins means at most one unset bit in the eight-bit mask. */
static inline bool gm7_phase_complete(uint8_t bins) {
  unsigned missing = (uint8_t)~bins;
  return !(missing & (missing - 1u));
}

static inline bool gm7_survey_covered(const struct gm7_survey *s, unsigned h, unsigned ch) {
  return s->heard[h][ch] >= 12 && gm7_phase_complete(s->phase[h][0][ch]) &&
         gm7_phase_complete(s->phase[h][1][ch]);
}

/* After the initial sweeps, give priority to incomplete phase coverage.
 * Resume balanced sampling when every channel is covered. Keep the
 * same stride and retry vetoed requests.
 * Return 37 when no channel needs another measurement in this half. */
static inline unsigned gm7_survey_next(const struct gm7_survey *s, unsigned half,
                                       unsigned first, unsigned covered) {
  if (half > 1 || first >= 37)
    return 37;
  unsigned ch = first, spare = 37;
  do {
    /* Only channels covered before the split can still be classified.
     * A pending first-half sample can complete after the split. */
    if (!half || gm7_survey_covered(s, 0, ch)) {
      if (covered < 37 && !gm7_survey_covered(s, half, ch))
        return ch;
      if (spare == 37 && s->heard[half][ch] < 48)
        spare = ch;
    }
    ch = (ch + 13) % 37;
  } while (ch != first);
  return spare;
}

/* Give each half time for narrow and broad interference evidence. Only
 * a local cold start waits. A scope change cancels the survey immediately. */
#define GM7_SURVEY_HALF_MS 120000u
static inline bool gm7_survey_enough(const struct gm7_survey *s, unsigned h) {
  for (unsigned i = 0; i < 37; ++i)
    if (s->heard[h][i] < 32 || !gm7_survey_covered(s,h,i))
      return false;
  return true;
}

static inline void gm7_survey_extend(struct gm7_survey *s, uint32_t ms) {
  if (!s->second && ms >= s->split_ms) {
    if (ms < GM7_SURVEY_HALF_MS && !gm7_survey_enough(s,0)) {
      s->split_ms = (ms / 1000 + 1) * 1000;
      s->end_ms = s->split_ms + 30000;
    } else {
      s->second = true;
    }
  }
  if (ms >= s->end_ms && ms < s->split_ms + GM7_SURVEY_HALF_MS &&
      !gm7_survey_enough(s,1))
    s->end_ms = (ms / 1000 + 1) * 1000;
}

/* Across 16 MHz a strong interferer may be nearly invisible on one or
 * two frequencies. Require complete observations throughout the window
 * and activity on at least three distinct channels in EACH half. */
static inline unsigned gm7_band_rate(const struct gm7_survey *s, unsigned start) {
  unsigned lower = 1000;
  if (start < 11 && start + 8 > 11)
    return 0; /* primary channel 38 */
  for (unsigned h = 0; h < 2; ++h) {
    unsigned hits = 0, samples = 0, active = 0;
    for (unsigned i = start; i < start + 8; ++i) {
      if (s->heard[h][i] < 24 || !gm7_survey_covered(s,h,i))
        return 0;
      samples += s->heard[h][i];
      hits += s->busy[h][i];
      active += s->busy[h][i] >= 2;
    }
    if (active < 3)
      return 0;
    unsigned rate = 1000 * hits / samples;
    if (rate < lower)
      lower = rate;
  }
  return lower;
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
  uint64_t supported = 0, strong = 0;
  for (unsigned i = 0; i < 37; ++i) {
    if (score[i] >= 60 && s->heard[0][i] >= 24 && s->heard[1][i] >= 24) {
      supported |= UINT64_C(1) << i;
      /* For just two neighbours require stronger evidence on each,
       * including at least four busy readings in each half. */
      if (score[i] >= 80 && s->busy[0][i] >= 4 && s->busy[1][i] >= 4)
        strong |= UINT64_C(1) << i;
    }
  }
  uint64_t starts = supported & (supported >> 1) & (supported >> 2);
  starts &= ~(UINT64_C(3) << 9);
  uint64_t band = starts | (starts << 1) | (starts << 2);
  uint64_t pairs = strong & (strong >> 1) & ~(UINT64_C(1) << 10);
  band |= pairs | (pairs << 1);
  for (unsigned i = 0; i < 37; ++i)
    if (score[i] < 125 && !(band & (UINT64_C(1) << i)))
      score[i] = 0;
  /* Select up to two disjoint windows. Keep the existing global
   * removal cap, per-channel ranking and quiet-channel contrast. */
  unsigned previous = 37;
  for (unsigned pass = 0; pass < 2; ++pass) {
    unsigned best = 0, start = 0;
    for (unsigned i = 0; i <= 29; ++i) {
      if (i + 8 > previous && i < previous + 8)
        continue;
      unsigned rate = gm7_band_rate(s,i);
      if (rate > best) {
        best = rate;
        start = i;
      }
    }
    if (best < quietest + 50)
      break;
    for (unsigned i = start; i < start + 8; ++i)
      if (score[i] < best)
        score[i] = best;
    previous = start;
  }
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
