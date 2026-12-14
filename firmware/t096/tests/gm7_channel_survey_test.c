/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "gm7_channel_survey.h"
#include <assert.h>

static void observe(struct gm7_survey *s, unsigned ch, unsigned n, unsigned bad) {
  for (unsigned j = 0; j < n; ++j)
    for (unsigned half = 0; half < 2; ++half)
      gm7_survey_observe(s, 7, 30000 * half + j, ch, j < bad);
}
int main(void) {
  /* nRF52840 RTC at 32768 Hz. 1400 us of HFXO startup precedes the
   * passive yield. Both immediate and deferred preparations are valid. */
  assert(gm7_survey_has_lead(54, 4, 54));
  assert(gm7_survey_has_lead(9, 4, 54));
  assert(!gm7_survey_has_lead(3, 4, 54));
  assert(!gm7_survey_has_lead(0xffffff, 4, 54));
  struct gm7_survey s;
  const uint8_t existing[] = {0xc0,15,0xc0,255,31};
  uint8_t map[5];
  memcpy(map, existing, 5);
  gm7_survey_begin(&s, 7);
  observe(&s, 4, 16, 4);
  assert(!gm7_survey_finish(&s, 7, false, 60000, map));
  assert(!s.token && !memcmp(map, existing, 5));
  gm7_survey_begin(&s, 7);
  observe(&s, 37, 16, 16);
  observe(&s, 5, 11, 11);
  observe(&s, 6, 17, 2);
  for (unsigned j = 0; j < 32; ++j) {
    gm7_survey_observe(&s, 7, j, 1, true);
    gm7_survey_observe(&s, 6, j + 30000, 1, true);
    gm7_survey_observe(&s, 7, j + 60000, 1, true);
  }
  assert(!gm7_survey_finish(&s, 7, true, 60000, map));
  assert(!memcmp(map, existing, 5));
  gm7_survey_begin(&s, 7);
  for (unsigned i = 0; i < 37; ++i)
    observe(&s, i, 16, 4);
  assert(!gm7_survey_finish(&s, 7, true, 60000, map));
  assert(!memcmp(map, existing, 5));
  gm7_survey_begin(&s, 7);
  observe(&s, 0, 16, 0);
  observe(&s, 36, 16, 2);
  assert(!gm7_survey_finish(&s, 7, true, 59999, map));
  assert(!gm7_survey_finish(&s, 8, true, 60000, map));
  assert(gm7_survey_finish(&s, 7, true, 60000, map));
  assert(map[4] == 15 && map[0] == 255);
  assert(!gm7_survey_finish(&s, 7, true, 60000, map));
  gm7_survey_begin(&s, 7);
  observe(&s, 0, 32, 0);
  for (unsigned i = 9; i <= 11; ++i)
    observe(&s, i, 32, 2);
  for (unsigned i = 28; i <= 30; ++i)
    observe(&s, i, 32, 2);
  observe(&s, 34, 32, 2);
  assert(gm7_survey_finish(&s, 7, true, 60000, map));
  assert(map[1] == 255 && map[3] == 0x8f && map[4] == 31);
  gm7_survey_begin(&s, 9);
  for (unsigned j = 0; j < 2; ++j)
    for (unsigned ch = 0; ch < 37; ++ch)
      for (unsigned i = 0; i < 300; ++i)
        gm7_survey_observe(&s, 9, j * 30000 + i, ch, i < 50 + ch);
  assert(gm7_survey_finish(&s, 9, true, 60000, map));
  assert(map[0] == 255 && map[1] == 255 && map[2] == 31 && !map[3] && !map[4]);
}
