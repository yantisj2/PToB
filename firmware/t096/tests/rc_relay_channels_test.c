/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdint.h>
#include <string.h>
#include <stdio.h>

static uint32_t pages[10][4][4];
static unsigned calls, fail_at = 10;
static uint8_t applied[5];
static int r2_radio_capture_channel_read(unsigned page, uint8_t *out) {
  assert(page < 10);
  if (page == fail_at) return -1;
  memcpy(out, pages[page], 64);
  return 0;
}
static int bt_le_set_chan_map(uint8_t *map) {
  ++calls;
  memcpy(applied, map, 5);
  return 0;
}
#include "../src/rc_relay_channels.inc"

int main(void) {
  pages[0][0][0] = 100; /* Arming alone supplies no outcomes. */
  pages[1][2][2] = 11;
  pages[2][0][1] = 9;
  pages[2][3][3] = 3;
  rc_relay_channels();
  assert(!calls);
  pages[1][0][3] = 1;
  pages[8][2][2] = 12;
  fail_at = 3;
  rc_relay_channels();
  assert(!calls);
  fail_at = 10;
  rc_relay_channels();
  assert(calls == 1 && !memcmp(applied, (uint8_t[]){15,255,255,255,16}, 5));
  for (unsigned i = 0; i < 9; ++i) pages[i][0][2] = 32;
  rc_relay_channels();
  assert(calls == 2 && !memcmp(applied, (uint8_t[]){0,0,255,255,31}, 5));
  puts("PASS relay channel classification, partial reads, sparse data and minimum map");
}
