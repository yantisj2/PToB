/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include "rf_clock.h"
static inline bool ht1_led_live(const struct r2_rf_clock_sample *s,uint64_t now){
 return s->available&&s->fresh&&s->utc&&now<s->fresh_until_us;
}
/* A qualified sample can predict ONE indicator edge through a short
 * interruption. Never change the RF sample, clock lease or exported time. */
static inline uint32_t ht1_led_project(const struct r2_rf_clock_sample *s,uint64_t now,uint32_t visual_us){
 if(!ht1_led_live(s,now))return 0;
 uint32_t ns=1000000000u-s->time_ns%1000000000u;
 if(ns>20000000u&&ns/1000u>visual_us)return 0;
 int32_t rate=s->rate_valid?s->rate_ppb:0;
 if(rate< -1000000||rate>1000000)return 0;
 uint32_t us=((uint64_t)ns*1000000+500000000)/(1000000000+rate);
 return us<=visual_us||us<s->fresh_until_us-now?us:0;
}
static inline uint32_t ht1_led_delay(const struct r2_rf_clock_sample *s,uint64_t now){
 return ht1_led_project(s,now,0);
}
