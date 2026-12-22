/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#ifndef PTOB_HT1_LAYOUT_H
#define PTOB_HT1_LAYOUT_H

#include <stdbool.h>
/* UI worker owns the active scan geometry. A turn never changes storage. */
extern bool ht1_portrait;
#define HT1_WIDTH (ht1_portrait?80u:160u)
#define HT1_HEIGHT (ht1_portrait?160u:80u)

/* Ten same-size SPI strips in both orientations. The digital/PPS surfaces
 * are fenced separately from background strips. */
enum {
 HT1_BAND_ROWS = 8, HT1_TIME_Y = 16, HT1_TIME_W = 80, HT1_TIME_H = 32,
 HT1_DIAL_Y = 16, HT1_DIAL_H = 62, HT1_PULSE_X = 66, HT1_PULSE_Y = 19,
 HT1_SAVER_PULSE_Y = 4, HT1_MAP_H = 64,
 HT1_BATTERY_X = 136, HT1_BATTERY_Y = 4, HT1_BATTERY_W = 16, HT1_BATTERY_H = 7,
 HT1_WATCH_BARS_X = 56, HT1_WATCH_BARS_BOTTOM = 76, HT1_SAVER_BARS_BOTTOM = 69
};

static inline unsigned ht1_saver_x(unsigned position)
{
 return ht1_portrait?3u:3u + 37u * (position % 3u);
}
static inline unsigned ht1_pulse_x(bool saver, unsigned position)
{
 return saver ? ht1_saver_x(position) + 62u : HT1_PULSE_X;
}
static inline unsigned ht1_saver_offset(unsigned position)
{
 return ht1_portrait?40u*(position%3u):0;
}
static inline unsigned ht1_dial_top(bool saver,unsigned position)
{
 return saver?HT1_DIAL_Y+ht1_saver_offset(position):ht1_portrait?54:HT1_DIAL_Y;
}
static inline unsigned ht1_pulse_y(bool saver,unsigned position)
{
 return saver ? HT1_SAVER_PULSE_Y+ht1_saver_offset(position) : HT1_PULSE_Y;
}
#endif
