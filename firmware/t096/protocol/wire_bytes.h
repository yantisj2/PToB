/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>
#include <string.h>
/* Exact width copies are defined at any alignment. All packet spans are
 * checked by callers. Non-native widths retain byte order explicitly. */
static inline __attribute__((always_inline)) uint64_t r2_load_le(const uint8_t *p, unsigned n) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
  if (n == 1)
    return *p;
  if (n == 2) {
    uint16_t v;
    memcpy(&v, p, 2);
    return v;
  }
  if (n == 4) {
    uint32_t v;
    memcpy(&v, p, 4);
    return v;
  }
  if (n == 8) {
    uint64_t v;
    memcpy(&v, p, 8);
    return v;
  }
#endif
  uint64_t v = 0;
  while (n)
    v = (v << 8) | p[--n];
  return v;
}
static inline __attribute__((always_inline)) void r2_store_le(uint8_t *p, uint64_t v, unsigned n) {
#if defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
  if (n == 1) {
    *p = (uint8_t)v;
    return;
  }
  if (n == 2) {
    uint16_t value = (uint16_t)v;
    memcpy(p, &value, 2);
    return;
  }
  if (n == 4) {
    uint32_t value = (uint32_t)v;
    memcpy(p, &value, 4);
    return;
  }
  if (n == 8) {
    memcpy(p, &v, 8);
    return;
  }
#endif
  for (unsigned i = 0; i < n; ++i) {
    p[i] = (uint8_t)v;
    v >>= 8;
  }
}
