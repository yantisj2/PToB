/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#ifndef PTOB_HT1_BATTERY_H
#define PTOB_HT1_BATTERY_H

#include <stdint.h>

/* Zero is also the default when no battery observation is available. */
enum ht1_battery_level {HT1_BATTERY_UNKNOWN, HT1_BATTERY_LOW, HT1_BATTERY_LEVEL_2,
                        HT1_BATTERY_LEVEL_3, HT1_BATTERY_HIGH, HT1_BATTERY_USB};

enum {HT1_BATTERY_SAMPLES=8, HT1_BATTERY_FRESH_MS=20000};
struct ht1_battery_filter {
 uint32_t sampled_ms;
 uint8_t level,pending;
};

/* SAADC: 12-bit, 0.6 V internal reference at gain 1/2. R11/R16 are 390k/100k.
 * Discard the first conversion and use the median of the next seven. */
static inline unsigned ht1_battery_mv(const int16_t raw[HT1_BATTERY_SAMPLES])
{
 int16_t sorted[HT1_BATTERY_SAMPLES-1];
 for(unsigned i=0;i<HT1_BATTERY_SAMPLES-1;i++){
  int16_t value=raw[i+1];
  unsigned j=i;
  while(j&&sorted[j-1]>value){sorted[j]=sorted[j-1];--j;}
  sorted[j]=value;
 }
 int median=sorted[(HT1_BATTERY_SAMPLES-1)/2];
 return median>0?((unsigned)median*5880u+2048u)/4096u:0;
}

static inline uint8_t ht1_battery_recent(const struct ht1_battery_filter *f,uint32_t now)
{
 return now-f->sampled_ms<HT1_BATTERY_FRESH_MS?f->level:HT1_BATTERY_UNKNOWN;
}

static inline void ht1_battery_observe(struct ht1_battery_filter *f,unsigned mv,uint32_t now)
{
 static const uint16_t thresholds[]={3550,3770,4020};
 enum {HYSTERESIS_MV=30};
 if(mv<2700||mv>4350){f->pending=0;return;}
 uint8_t level=ht1_battery_recent(f,now);
 uint8_t next=HT1_BATTERY_LOW;
 for(unsigned i=0;i<sizeof thresholds/sizeof thresholds[0];i++){
  int threshold=thresholds[i];
  if(level)threshold+=level<=i+1?HYSTERESIS_MV:-HYSTERESIS_MV;
  next+=mv>=(unsigned)threshold;
 }
 f->sampled_ms=now;
 if(!level||next==level||next==f->pending){f->level=next;f->pending=0;}
 else f->pending=next;
}

uint8_t r2_ht1_battery_tick(uint32_t now);
void r2_ht1_battery_stop(void);
#endif
