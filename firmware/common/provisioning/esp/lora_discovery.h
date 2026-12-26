/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include "sx1262_profile.h"

/* One receiver per image. Only the radio worker mutates these timers.
 * All times are local HeaderValid events except the initial dwell, which
 * starts when the owner has actually armed continuous reception. */
struct esp_lora_scan {
 uint64_t until,meta_limit,sync_us,epoch;
 uint32_t cursor;
 bool admitted;
};
#ifdef __cplusplus
extern "C" {
#endif
extern struct esp_lora_scan esp_scan;
#ifdef R2_LORA_LR62
unsigned esp_lr_target(uint64_t now);
void esp_lr_tuned(unsigned target);
#endif
#ifdef __cplusplus
}
#endif

static inline unsigned esp_scan_next(uint64_t now){
 if(!esp_scan.until)esp_scan.until=now+(LP_LR62?LP_BEAT_US*LP_META_BEATS:LP_CADENCE_BOUND_US)+LP_PENDING_US;
 if(now<esp_scan.until&&(!esp_scan.meta_limit||now<esp_scan.meta_limit))return 0;
 return esp_scan.admitted||LP_SELECTOR==8?11:LP_SELECTOR-1;
}

/* A fast source can expire while the transmitter is still starting up.
 * Retry the fixed profiles once after an empty sweep, before committing
 * to a complete LR62 META interval. Only the worker owns this one bit
 * across radio drains. No packet or clock state survives the retune. */
static inline unsigned esp_scan_step(uint64_t now,bool *retry_fixed){
 const unsigned next=esp_scan_next(now);
 if(!next)return 0;
 if(esp_scan.admitted)*retry_fixed=LP_SELECTOR==11||LP_SELECTOR==10;
 else if(esp_scan.meta_limit)*retry_fixed=false;
 else if(next==8&&*retry_fixed){
  *retry_fixed=false;
  return 11;
 }
 return next;
}

#ifndef __cplusplus
#include "lora_passive.h"
/* Owners already checked hardware CRC, capture and generation. A pair
 * without a key context can only prolong this dwell. Never populate the
 * decoder, display, replay ledger or clock from these bytes. */
static inline void esp_scan_hint(const uint8_t *wire,size_t size,uint64_t epoch,uint64_t event){
 if(LP_LR62||esp_scan.admitted||!event||!epoch||size<8||wire[0]!='L'||
    wire[1]!=LP_VERSION||wire[3]!=LP_SCHEDULE)return;
 const uint32_t cursor=(uint32_t)r2_group_get(wire+4,4);
 if(cursor>UINT32_MAX-2)return;
 if(wire[2]==LP_SYNC&&size==LP_SYNC_BYTES){
  esp_scan.sync_us=event;esp_scan.cursor=cursor;esp_scan.epoch=epoch;
 }else if(wire[2]==LP_FOLLOW&&size==LP_FOLLOW_BYTES&&esp_scan.sync_us&&
          esp_scan.cursor==cursor&&esp_scan.epoch==epoch&&event>esp_scan.sync_us&&
          event-esp_scan.sync_us<LP_PENDING_US&&r2_group_get(wire+8,8)){
  if(!esp_scan.meta_limit)esp_scan.meta_limit=event+LP_BEAT_US*LP_META_BEATS+LP_CADENCE_BOUND_US;
  esp_scan.until=esp_scan.sync_us+LP_BEAT_US+LP_CADENCE_BOUND_US+LP_PENDING_US;
  esp_scan.sync_us=0;
 }
}

/* First replay-admitted META starts the timer. Only a matched live pair
 * may refresh it, so repeated META cannot prevent a rescan.
 * The existing two-beat HOLD threshold and physical lease are independent. */
static inline void esp_scan_admit(uint64_t event){
 esp_scan=(struct esp_lora_scan){.until=event+3*LP_BEAT_US+LP_CADENCE_BOUND_US+LP_PENDING_US,.admitted=true};
}
#endif
