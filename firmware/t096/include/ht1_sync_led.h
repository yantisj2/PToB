/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include "rf_clock.h"
static inline bool ht1_led_live(const struct r2_rf_clock_sample *s,uint64_t now){
 return s->available&&s->fresh&&s->utc&&now<s->fresh_until_us;
}
/* Arm only for an upcoming edge covered by the original source lease. */
static inline uint32_t ht1_led_delay(const struct r2_rf_clock_sample *s,uint64_t now){
 if(!ht1_led_live(s,now))return 0;
 uint32_t ns=1000000000u-s->time_ns%1000000000u;
 if(ns>20000000u)return 0;
 int32_t rate=s->rate_valid?s->rate_ppb:0;
 if(rate< -1000000||rate>1000000)return 0;
 uint32_t us=((uint64_t)ns*1000000+500000000)/(1000000000+rate);
 return us<s->fresh_until_us-now?us:0;
}
