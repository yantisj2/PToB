/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Jonathan Yantis.
 */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef R2_HT1
#define RC_SEARCH_COLLECT_US UINT64_C(3000000)
#define RC_SEARCH_LIMIT_US UINT64_C(12000000)
#define RC_SEARCH_LOCATOR_US UINT64_C(8000000)
#else
#define RC_SEARCH_COLLECT_US UINT64_C(10000000)
#define RC_SEARCH_LIMIT_US UINT64_C(60000000)
#define RC_SEARCH_LOCATOR_US UINT64_C(65000000)
#endif
/* The shared RC selector searches through intermittent usable timing. */
#ifdef R2_RC_PROFILE
#define RC_SEARCH_MOBILE_RECOVERY 1
#else
#define RC_SEARCH_MOBILE_RECOVERY 0
#endif
/* Keep RSSI history across collection, but require a recent rooted capability
 * before spending a connection start. This never expires an admitted path. */
#define RC_RELAY_HINT_US UINT64_C(2000000)
#define RC_SEARCH_MARGINAL_US UINT64_C(8000000)
/* Listen first. A relay that supplied valid timing gets a same-parent
 * recovery window before RF loss alone can justify a handoff. */
#define RC_SEARCH_RELAY_SCAN_US UINT64_C(6000000)
#define RC_SEARCH_RELAY_RECOVER_US UINT64_C(15000000)
#define RC_SEARCH_RELAY_MARGINAL_US UINT64_C(30000000)
#define RC_SEARCH_RELAY_SYNC_US UINT64_C(30000000)
/* Six quality-score points are 12 dB when timing histories are equal. */
#define RC_SEARCH_MARGINAL_MARGIN 6
/* No admission, authenticated PENDING, admitted without PA, first PA. */
static inline bool rc_search_stage_ready(unsigned stage, uint64_t stage_at,
                                         uint64_t now, uint64_t unhealthy_us) {
#ifdef R2_HT1
  static const uint32_t grace_us[] = {12000000, 35000000, 12000000, 8000000};
#else
  static const uint32_t grace_us[] = {30000000, 75000000, 25000000, 12000000};
#endif
  if (stage >= sizeof grace_us / sizeof grace_us[0] || now < stage_at)
    return false;
  const uint32_t grace = grace_us[stage];
  return now - stage_at >= grace && unhealthy_us >= grace;
}
/* Host-owner exposure, not measured RF airtime. Controller preemptions remain
 * unknown. Pauses cannot manufacture listening; every search has a wall cap. */
struct rc_search { uint64_t at, owned; };
static inline void rc_search_observe(struct rc_search *s, bool eligible,
                                      uint64_t now) {
  if (eligible && s->at && now >= s->at && now-s->at <= 250000) {
    uint64_t elapsed=now-s->at;
    if (s->owned < RC_SEARCH_COLLECT_US)
      s->owned += elapsed;
  }
  s->at=eligible?now:0;
}
static inline bool rc_search_ready(const struct rc_search *s, uint64_t start,
                                   uint64_t now) {
  return start && now >= start &&
      (s->owned >= RC_SEARCH_COLLECT_US || now-start >= RC_SEARCH_LIMIT_US);
}
