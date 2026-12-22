/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>
#include <stdbool.h>
enum ht1_activity { HT1_NO_IMU, HT1_SETTLING, HT1_MOVED, HT1_STILL };
struct ht1_motion {
 uint32_t ms,quiet_s;
 int16_t accel[3],mag[3];
 uint8_t flags,heading,activity;
 bool flipped,portrait;
};
/* Sensor lifetime is independent of panel power. Only the compass follows
 * the displayed page. Do not carry a stale stillness claim across a gap. */
static inline bool ht1_motion_fresh(const struct ht1_motion *v,uint32_t now)
{
 return (v->flags&8)&&now-v->ms<=750;
}
void ht1_motion_tick(uint32_t now,bool enabled,bool compass_visible);
struct ht1_motion ht1_motion_snapshot(void);
