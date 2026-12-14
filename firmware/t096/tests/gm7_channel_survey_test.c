/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "gm7_channel_survey.h"
#include <assert.h>

static void observe(struct gm7_survey *s, unsigned ch, unsigned n, unsigned bad) {
  for (unsigned j = 0; j < n; ++j)
    for (unsigned half = 0; half < 2; ++half)
      gm7_survey_observe(s, 7, 30000000 * half + j * 12800, ch, j < bad);
}
int main(void) {
  assert(gm7_survey_local_scope(9, 21, 9, 21, false, false));
  assert(!gm7_survey_local_scope(0, 0, 0, 0, false, false));
  assert(!gm7_survey_local_scope(8, 21, 9, 21, false, false));
  assert(!gm7_survey_local_scope(9, 20, 9, 21, false, false));
  assert(!gm7_survey_local_scope(9, 21, 9, 21, true, false));
  assert(!gm7_survey_local_scope(9, 21, 9, 21, false, true));
  /* nRF52840 RTC at 32768 Hz. 1400 us of HFXO startup precedes the
   * passive yield. Both immediate and deferred preparations are valid. */
  assert(gm7_survey_has_lead(54, 4, 54));
  assert(gm7_survey_has_lead(9, 4, 54));
  assert(!gm7_survey_has_lead(3, 4, 54));
  assert(!gm7_survey_has_lead(0xffffff, 4, 54));
  assert(!gm7_survey_clearance(10000, 9999));
  assert(!gm7_survey_clearance(10000, 20000));
  assert(gm7_survey_clearance(10000, 20001));
  assert(!gm7_survey_clearance(UINT64_MAX-1, UINT64_MAX));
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
    gm7_survey_observe(&s, 6, j + 30000000, 1, true);
    gm7_survey_observe(&s, 7, j + 60000000, 1, true);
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
  for (unsigned period=100000; period<=102400; period+=2400) {
    gm7_survey_begin(&s,7);
    for (unsigned i=0;i<50;++i)
      gm7_survey_observe(&s,7,i*period,1,false);
    assert(!gm7_survey_covered(&s,0,1));
    gm7_survey_extend(&s,30000);
    assert(s.split_ms==31000 && s.end_ms==61000);
    gm7_survey_extend(&s,90000);
    assert(s.end_ms<=180000);
  }
  gm7_survey_begin(&s, 9);
  for (unsigned j = 0; j < 2; ++j)
    for (unsigned ch = 0; ch < 37; ++ch)
      for (unsigned i = 0; i < 300; ++i)
        gm7_survey_observe(&s, 9, j * 30000000 + i * 12800, ch, i < 50 + ch);
  assert(gm7_survey_finish(&s, 9, true, 60000, map));
  assert(map[0] == 255 && map[1] == 255 && map[2] == 31 && !map[3] && !map[4]);
}
