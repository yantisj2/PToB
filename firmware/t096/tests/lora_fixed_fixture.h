/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
/* Original single-PHY vectors for host regression tests only. */
#ifdef __ZEPHYR__
#error "Host test fixture only"
#endif
#define FIXTURE_SCHEDULE 8u
#define FIXTURE_PROFILE "RAM_FIXED500_30_360"
#define FIXTURE_MODULATION 11,6,4,0
#define FIXTURE_ROW LP_ROW(FIXTURE_PROFILE,8,11,30000000,12,4000000,3250000,3000000,420000000,7000000,15000000,1000000,2700000,2500000,4500000,7000000)
static inline uint32_t fixture_budget(unsigned n){
 return n==24?273168:n==32?305936:n==112?797456:0;
}
