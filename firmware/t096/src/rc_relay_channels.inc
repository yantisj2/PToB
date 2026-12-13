/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Jonathan Yantis.
 */
#ifdef R2_RC_PROFILE
/* Classify before allocating a periodic set. The host map controls local
 * transmissions only. Never skip a scheduled parent RX or edit a live train.
 * Use completed outcomes, ignoring in-flight captures and local aborts.
 * Each page groups adjacent frequencies. Keep at least 21 data channels. */
static void rc_relay_channels(void) {
  uint8_t map[5] = {255,255,255,255,31};
  unsigned removed = 0;
  for (unsigned page = 0; page < 9 && removed < 4; ++page) {
    uint32_t row[4][4];
    if (r2_radio_capture_channel_read(page, (uint8_t *)row))
      return;
    uint32_t good = 0, lost = 0;
    for (unsigned i = 0; i < 4; ++i) {
      good += row[i][1];
      lost += row[i][2] + row[i][3];
    }
    if (good + lost >= 12 && lost * 4 > good + lost) {
      map[page / 2] &= ~(15u << (4 * (page % 2)));
      ++removed;
    }
  }
  /* Classification is advisory. On failure the controller retains its map. */
  if (removed)
    (void)bt_le_set_chan_map(map);
}
#endif
