/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#ifdef R2_HT1
/* Match the protocol prefixes before consuming a bounded owner queue entry. */
#define ht1_discovery_cap(data) (!memcmp((data)+1,"\xff\xff\xffRQ",5))
#define ht1_discovery_g1(data) ((data)[0]=='G'&&(data)[1]=='1')
#define ht1_discovery_role(data) (!memcmp((data),"\xff\xffGS",4))
/* The bounded owner queue drains well within a 32-bit microsecond cycle. */
typedef uint32_t rc_discovery_stamp;
static inline uint64_t discovery_received(uint64_t now,rc_discovery_stamp stamp){
 return now-(uint32_t)(now-stamp);
}
#else
#define ht1_discovery_cap(data) true
#define ht1_discovery_g1(data) true
#define ht1_discovery_role(data) true
typedef uint64_t rc_discovery_stamp;
static inline uint64_t discovery_received(uint64_t now,rc_discovery_stamp stamp){
 (void)now;return stamp;
}
#endif
