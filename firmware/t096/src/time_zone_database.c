/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "../data/time_zone_packed.h"
#include "time_zone_selector.h"
static uint16_t u16(const uint8_t *p) { return p[0] + 256u * p[1]; }
size_t r2_tz_db_size(void) { return sizeof r2_tz_data; }
const char *r2_tz_db_version(void) { return R2_TZ_DB_VERSION; }
bool r2_tz_db_window(uint64_t t) { return t >= START * 1000000ULL && t < END * 1000000ULL; }
bool r2_tz_db_known(uint16_t id) { return id && id <= IDS; }
static const uint8_t *profile(uint16_t id) {
  unsigned offset = IDS + 6 * r2_tz_data[id - 1];
  if (offset + 6 > PAT)
    return NULL;
  const uint8_t *p = r2_tz_data + offset;
  return PAT + 2 * (p[3] + p[5]) <= LAB ? p : NULL;
}
bool r2_tz_db_offset_span(uint16_t id, uint64_t utc, int16_t *out, uint64_t *first_us,
                          uint64_t *until_us) {
  if (!out || !r2_tz_db_known(id) || !r2_tz_db_window(utc))
    return false;
  const uint8_t *p = profile(id);
  if (!p)
    return false;
  uint32_t lo = START, hi = END, now = utc / 1000000, previous = START;
  unsigned i = 0, passed = 0;
  for (; i < p[5]; i++) {
    /* First event uses half hours, subsequent deltas use hours. */
    uint32_t t = START + u16(p + 1) * 1800u + 3600u * u16(r2_tz_data + PAT + 2 * (p[3] + i));
    if (t <= previous || t >= END)
      return false;
    previous = t;
    if (t <= now) {
      lo = t;
      passed++;
    } else if (hi == END)
      hi = t;
  }
  int value = (int8_t)p[0] * 15 + 60 * (int)(passed & 1);
  if (value < -840 || value > 840 || (id == 1 && value))
    return false;
  *out = value;
  if (first_us)
    *first_us = lo * 1000000ULL;
  if (until_us)
    *until_us = hi * 1000000ULL;
  return true;
}
bool r2_tz_db_offset(uint16_t id, uint64_t utc, int16_t *out) {
  return r2_tz_db_offset_span(id, utc, out, NULL, NULL);
}
const char *r2_tz_db_label(struct r2_tz z) {
  if (!r2_tz_db_known(z.id))
    return NULL;
  const uint8_t *p = profile(z.id);
  if (!p)
    return NULL;
  int diff = z.offset_min - (int8_t)p[0] * 15;
  if (diff && (diff != 60 || !p[5]))
    return NULL;
  unsigned at = LAB + 5 * (p[4] + (diff != 0));
  if (at + 5 > GEO || r2_tz_data[at + 4])
    return NULL;
  return (const char *)r2_tz_data + at;
}
static int floor_cell(int32_t v, int32_t width) { return v / width - (v % width < 0); }
uint16_t r2_tz_db_geo(int32_t lat, int32_t lon) {
  if (lat < -900000000 || lat > 900000000 || lon < -1800000000 || lon > 1800000000)
    return 0;
  if (lon == 1800000000)
    lon = -1800000000;
  for (const uint8_t *g = r2_tz_data + GEO; g < r2_tz_data + sizeof r2_tz_data; g += u16(g)) {
    size_t left = (r2_tz_data + sizeof r2_tz_data) - g;
    if (left < 9 || u16(g) < 9 || u16(g) > left || !g[8] || g[8] > 2)
      return 0;
    int scale = g[8], width = 10000000 / scale;
    int row = floor_cell(lat, width) - (int16_t)u16(g + 2) * scale;
    int col = floor_cell(lon, width) - (int16_t)u16(g + 4) * scale;
    if (row < 0 || row >= g[6] || col < 0 || col >= g[7])
      continue;
    /* Each block restarts from unsupported cells. Track only this column. */
    unsigned dir = 9 + 2 * (row / 16), size = u16(g);
    if (dir + 2 > size)
      return 0;
    unsigned at = u16(g + dir), id = 0;
    if (at < 9u + 2u * ((g[6] + 15) / 16))
      return 0;
    for (int y = 0; y <= row % 16; y++) {
      if (at >= size)
        return 0;
      for (unsigned n = g[at++]; n; n--) {
        if (at + 2 > size)
          return 0;
        int x = g[at++];
        unsigned v = g[at++], length = 1;
        if (v & 128) {
          if (at >= size)
            return 0;
          length = g[at++];
        }
        if (!length || x + length > g[7] || ((v & 127) > IDS && (v & 127) != 127))
          return 0;
        if ((unsigned)(col - x) < length)
          id = v & 127;
      }
    }
    return id == 127 ? UINT16_MAX : id;
  }
  return 0;
}
