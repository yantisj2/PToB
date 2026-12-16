/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#ifndef PTOB_HT1_LAYOUT_H
#define PTOB_HT1_LAYOUT_H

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
 return 3u + 37u * (position % 3u);
}
static inline unsigned ht1_pulse_x(bool saver, unsigned position)
{
 return saver ? ht1_saver_x(position) + 62u : HT1_PULSE_X;
}
static inline unsigned ht1_pulse_y(bool saver)
{
 return saver ? HT1_SAVER_PULSE_Y : HT1_PULSE_Y;
}
#endif
