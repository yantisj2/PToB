/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>
#if defined(R2_LORA_FIXED500_EXPERIMENT) && (!defined(R2_LORA_PASSIVE_SLOW) || defined(R2_LORA_BW_EXPERIMENT) || defined(R2_LORA_PASSIVE_FAST))
#error "Fixed500 requires slow without another experiment"
#endif
#if defined(R2_LORA_TX_DIAGNOSTIC) && (!defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW))
#error "Diagnostic TX requires explicit passive fast only"
#endif
#if defined(R2_LORA_BW_EXPERIMENT) && ((!defined(R2_LORA_PASSIVE_FAST) && !defined(R2_LORA_PASSIVE_SLOW)) || (defined(R2_LORA_PASSIVE_FAST) && defined(R2_LORA_PASSIVE_SLOW)) || defined(R2_LORA_TX_DIAGNOSTIC))
#error "Bandwidth experiment requires one passive schedule without diagnostic TX"
#endif
#define LP_FAST 1u
#define LP_SLOW 3u
#define LP_HISTORY_CAP_US UINT64_C(1080000000)
#ifdef R2_LORA_FIXED500_EXPERIMENT
#if !defined(R2_LORA_LR62)
#ifdef __ZEPHYR__
#error "Standard Nordic images require schedule 12"
#else
#include "../tests/lora_fixed_fixture.h"
#endif
#endif
#ifdef R2_LORA_LR62
#define LP_ORDER_BYTES 64u
#else
#define LP_ORDER_BYTES 1u /* Fixed PHY never derives or reads a hop order. */
#endif
#define LP_CONTROL_LAUNCH_LATE_US UINT64_C(3000000)
#define LP_CONTROL_LAUNCH_PAD_US UINT64_C(3250000)
#else
#define LP_ORDER_BYTES 64u
#define LP_CONTROL_LAUNCH_LATE_US LP_LAUNCH_LATE_US
#define LP_CONTROL_LAUNCH_PAD_US LP_LAUNCH_PAD_US
#endif
#define LP_TRAIN_US UINT64_C(180000000)
#define LP_WINDOW_US UINT64_C(300000000)
#define LP_HOUR_US UINT64_C(3600000000)
#define LP_MINUTE_US UINT64_C(60000000)
#ifdef R2_LORA_BW_EXPERIMENT
static inline unsigned lp_bw_arm(uint32_t cursor){
#ifdef R2_LORA_PASSIVE_SLOW
 unsigned step=(cursor/2)%10;return step<5?step:9-step;
#else
 unsigned slot=(cursor/2)%4;return slot==1||slot==2;
#endif
}
static inline uint32_t lp_bw_packet_budget_us(uint32_t cursor,unsigned bytes){
 if(bytes!=24&&bytes!=32)return 0;
#ifdef R2_LORA_PASSIVE_SLOW
 static const uint32_t sync[5]={231951,157968,83984,46992,28496};
 static const uint32_t follow[5]={268814,182544,96272,53136,31568};
 return bytes==24?sync[lp_bw_arm(cursor)]:follow[lp_bw_arm(cursor)];
#else
 return lp_bw_arm(cursor)?(bytes==24?28496:31568):(bytes==24?231951:268814);
#endif
}
#endif
#ifdef R2_LORA_PASSIVE_SLOW
#ifdef R2_LORA_FIXED500_EXPERIMENT
#ifndef R2_LORA_DUAL_PROFILE
#define LP_SCHEDULE FIXTURE_SCHEDULE
#endif
/* Frozen build-time prior only. Positive values advance the TX event UTC to
 * its RX HeaderValid event. This is not learned from the live PPS witness. */
#ifndef R2_LORA_FIXED500_EVENT_DELAY_NS
#define R2_LORA_FIXED500_EVENT_DELAY_NS 0
#endif
#define LP_FIXED_EVENT_DELAY_NS ((int64_t)R2_LORA_FIXED500_EVENT_DELAY_NS)
#if R2_LORA_FIXED500_EVENT_DELAY_NS < -1000000000 || R2_LORA_FIXED500_EVENT_DELAY_NS > 1000000000
#error "Fixed500 event correction exceeds one second"
#endif
#elif defined(R2_LORA_BW_EXPERIMENT)
#define LP_SCHEDULE 7u
#else
#define LP_SCHEDULE LP_SLOW
#endif
/* P30/D120/M300. Schedule2 is deliberately incompatible. Each precision
 * slot retains the original RF/source/capture fences, with or without DTS. */
#define LP_BEAT_US UINT64_C(30000000)
#ifdef R2_LORA_FIXED500_EXPERIMENT
#define LP_META_BEATS 12u
#else
#define LP_META_BEATS 10u
#endif
#define LP_DISC_BEATS 4u
#define LP_DISC_PHASE 1u
#ifdef R2_LORA_FIXED500_EXPERIMENT
#undef LP_DISC_BEATS
#define LP_DISC_BEATS 0u
#endif
#define LP_SYNC_OFFSET_US UINT64_C(7000000)
#define LP_MAX_DELAY_10MS 700u
#define LP_FRAME_END_US UINT64_C(15000000)
#define LP_LAUNCH_LATE_US UINT64_C(1000000)
#define LP_HINT_RETIRE_US UINT64_C(3000000)
#define LP_PREDICT_HINT_RETIRE_US UINT64_C(4000000)
#define LP_PREDICT_HEADER_WINDOW_US UINT64_C(3000000)
#define LP_HEADER_WINDOW_US UINT64_C(1500000)
#define LP_PENDING_US UINT64_C(7000000)
#define LP_RX_TUNE_LATE_US UINT64_C(1000000)
#define LP_CONTROL_RETIRE_US UINT64_C(4000000)
#define LP_CONTROL_PROCESS_US UINT64_C(1000000)
#define LP_RX_TUNE_LEAD_US UINT64_C(4000000)
#ifdef R2_LORA_FIXED500_EXPERIMENT
/* Continuous fixed-channel RX has no predicted SYNC admission window.
 * Allow delayed launch within the existing frame and FOLLOW interval. */
#define LP_LAUNCH_PAD_US UINT64_C(2700000)
#else
#define LP_LAUNCH_PAD_US UINT64_C(1250000)
#endif
#define LP_FOLLOW_OFFSET_US UINT64_C(2500000)
#define LP_FOLLOW_LATEST_US UINT64_C(4500000)
#define LP_HOLD_US UINT64_C(120000000)
#define LP_LEASE_US UINT64_C(420000000)
#define LP_CAP_US UINT64_C(108000000)
#ifdef R2_LORA_FIXED500_EXPERIMENT
#undef LP_CAP_US
#define LP_CAP_US UINT64_C(90000000)
#define LP_PROFILE_NAME FIXTURE_PROFILE
#elif defined(R2_LORA_BW_EXPERIMENT)
#define LP_PROFILE_NAME "RAM_BW_SWEEP_30"
#else
#define LP_PROFILE_NAME "RAM_30_120_300"
#endif
#define LP_SYNC_PROCESS_US UINT64_C(1000000)
#define LP_RETRY_US UINT64_C(3000000)
#else
#ifdef R2_LORA_BW_EXPERIMENT
/* Finite characterization namespace. Ordinary fast/slow decoders reject it. */
#define LP_SCHEDULE 5u
#else
#define LP_SCHEDULE LP_FAST
#endif
#define LP_SYNC_PROCESS_US UINT64_C(500000)
#define LP_RETRY_US UINT64_C(2000000)
#define LP_BEAT_US UINT64_C(4000000)
#define LP_META_BEATS 3u
#define LP_DISC_BEATS 1u
#define LP_DISC_PHASE 0u
#define LP_SYNC_OFFSET_US UINT64_C(2000000)
#define LP_MAX_DELAY_10MS 400u
#define LP_FRAME_END_US UINT64_C(3000000)
#define LP_LAUNCH_LATE_US UINT64_C(45000)
#define LP_HINT_RETIRE_US UINT64_C(250000)
#define LP_PREDICT_HINT_RETIRE_US LP_HINT_RETIRE_US
#define LP_PREDICT_HEADER_WINDOW_US LP_HEADER_WINDOW_US
#define LP_HEADER_WINDOW_US UINT64_C(250000)
#define LP_PENDING_US UINT64_C(1000000)
#define LP_RX_TUNE_LATE_US UINT64_C(200000)
#define LP_CONTROL_RETIRE_US UINT64_C(1300000)
#define LP_CONTROL_PROCESS_US UINT64_C(200000)
#define LP_RX_TUNE_LEAD_US UINT64_C(150000)
#define LP_LAUNCH_PAD_US UINT64_C(50000)
#define LP_FOLLOW_OFFSET_US UINT64_C(260000)
#define LP_FOLLOW_LATEST_US UINT64_C(300000)
#ifdef R2_LORA_BW_EXPERIMENT
/* Finite TX acquisition allowance only. Existing schedule5 receivers retain
 * their250ms header window and1s pending deadline; no lease is extended. */
#undef LP_FRAME_END_US
#undef LP_LAUNCH_LATE_US
#undef LP_LAUNCH_PAD_US
#undef LP_FOLLOW_LATEST_US
#define LP_FRAME_END_US UINT64_C(3500000)
#define LP_LAUNCH_LATE_US UINT64_C(150000)
#define LP_LAUNCH_PAD_US UINT64_C(160000)
#define LP_FOLLOW_LATEST_US UINT64_C(400000)
#endif
#define LP_HOLD_US UINT64_C(6000000)
#define LP_LEASE_US UINT64_C(18000000)
#ifdef R2_LORA_TX_DIAGNOSTIC
#define LP_CAP_US UINT64_C(72000000)
#define LP_PROFILE_NAME "RAM_DIAG_4_12"
#else
#define LP_CAP_US LP_HISTORY_CAP_US
#ifdef R2_LORA_BW_EXPERIMENT
#define LP_PROFILE_NAME "RAM_BW_AB_4_12"
#else
#define LP_PROFILE_NAME "RAM_LAB_4_12"
#endif
#endif
#endif
/* Fixed500 META retains HeaderValid until CRC/RxDone. Its full physical
 * packet airtime must not consume the original post-packet worker allowance.
 * This is a processing limit only; the captured event and leases stay fixed. */
#ifdef R2_LORA_FIXED500_EXPERIMENT
#define LP_META_PROCESS_US (LP_CONTROL_PROCESS_US+UINT64_C(787456))
#else
#define LP_META_PROCESS_US LP_CONTROL_PROCESS_US
#endif
/* Maximum normal SYNC-to-SYNC interval from two independent control/SYNC
 * start pads; holdover lifetime is deliberately not the cadence gate. */
#define LP_CADENCE_BOUND_US (LP_BEAT_US+2*LP_LAUNCH_PAD_US+UINT64_C(10000))
#define LP_OWED_PAIR 1u
#define LP_OWED_META 2u

#ifdef R2_LORA_LR62
#ifndef R2_LORA_DUAL_PROFILE
#error "LR62 requires the Nordic profile owner"
#endif
/* The zero selector is the first profile, independent of receiver role. */
#define LP_LR62 (lp_setting()==0)
#else
#define LP_LR62 0
#endif

/* Standard LoRa v1. Only the Nordic radio owner changes this word, after
 * physical closure. Zero selects LR62. MR and SR store delay + 1. Bit 30 selects SR.
 * A delay of zero selects raw HeaderValid calibration. */
#ifdef R2_LORA_DUAL_PROFILE
#ifndef R2_LORA_FIXED500_EXPERIMENT
#error "Dual profiles require Fixed500"
#endif
extern uint32_t lp_radio_setting;
static inline uint32_t lp_setting(void){
 return __atomic_load_n(&lp_radio_setting,__ATOMIC_RELAXED);
}
#define LP_SR_BIT UINT32_C(0x40000000)
#define LP_SR ((lp_setting() & LP_SR_BIT)!=0)
/* MR occupies 1..1000000001. Use the remaining positive space below
 * bit 30 for HF, keeping signed owner requests and SR words disjoint. */
#define LP_HF_BASE UINT32_C(1000000002)
#define LP_HF_WORD(w) ((uint32_t)((w)-LP_HF_BASE)<LP_SR_BIT-LP_HF_BASE)
#define LP_HF (LP_SCHEDULE==11u)
#define LP_FAST_PAIR (LP_HF||LP_SR)
#define LP_CR (LP_HF?3u:4u)
/* HF trial only. 61 charged minute buckets each reserve 60 pairs and
 * one META (128459168 us total). Retain the full per-packet margin. */
#undef LP_CAP_US
#define LP_CAP_US ((uint64_t)lp_current()->cap)
#define LP_HF_DELAY_NS 1680000u /* 26.25 symbols, uncalibrated */
static inline uint32_t lp_profile_word(unsigned schedule,uint32_t delay){
 return schedule==11?LP_HF_BASE+delay:schedule==8?0u:(schedule==10?LP_SR_BIT:0u)|(delay+1u);
}
static __attribute__((noinline,unused)) int32_t lp_delay_ns(void){
 uint32_t setting=lp_setting();
 if(LP_HF_WORD(setting))return (int32_t)(setting-LP_HF_BASE);
 return setting?(int32_t)((setting&~LP_SR_BIT)-1):R2_LORA_FIXED500_EVENT_DELAY_NS;
}
/* Fixed offsets also feed the diagnostic arrays. The radio owner changes
 * the profile only after physical closure, with no packet pending. */
struct lp_profile {
 const char *name;
 uint32_t cap,schedule,sf,beat,meta_beats,precharge_us;
 uint32_t control_pad_us,control_late_us,lease,meta,hold,cadence;
 uint32_t rf[8],prediction_window[2],schedule_window[4];
};
#ifdef __cplusplus
extern "C" {
#endif
const struct lp_profile *lp_current(void);
#ifdef LP_PROFILE_IMPLEMENTATION
/* One copy per image. Durations in microseconds. The rf, prediction and
 * schedule arrays follow the USB diagnostic order for all profiles. */
const struct lp_profile *lp_current(void){
#define LP_ROW(label,id,sf,beat,n,lead,pad,late,lease,sync,end,launch,pair_pad,follow,latest,pending) \
 {label,(id)==11?130000000u:90000000u,id,sf,beat,n,lead,pad,late,lease,(beat)*(n),LP_HOLD_US,(beat)+((id)==10?1500000:2*(pair_pad))+10000, \
  {launch,pair_pad,follow,latest,LP_HEADER_WINDOW_US,LP_HINT_RETIRE_US,pending,LP_CONTROL_PROCESS_US}, \
  {LP_PREDICT_HEADER_WINDOW_US,LP_PREDICT_HINT_RETIRE_US}, \
  {sync,end,LP_RX_TUNE_LEAD_US,LP_CONTROL_RETIRE_US}}
 /* SR launches SYNC only at or after its target. Its 1.4 s late pad
  * plus 50 ms early completion tolerance fits the original 1.51 s
  * cadence allowance. Keep all existing listeners on the same bound. */
 static const struct lp_profile profiles[]={
#ifdef R2_LORA_LR62
  LP_ROW("RAM_LR62_30_180",12,8,30000000,6,4000000,1250000,1000000,420000000,
         7000000,15000000,1000000,1250000,2500000,4500000,7000000),
#else
  FIXTURE_ROW,
#endif
  LP_ROW("RAM_FIXED500_15_360",9,10,15000000,24,4000000,3250000,3000000,420000000,
         7000000,15000000,1000000,2700000,2500000,4500000,7000000),
  LP_ROW("RAM_FIXED500_5_180",10,8,5000000,36,1000000,900000,750000,240000000,
         1500000,4900000,500000,1400000,300000,1800000,2000000),
  LP_ROW("RAM_FIXED500_1_60",11,5,1000000,60,240000,210000,180000,75000000,
         300000,960000,100000,140000,280000,450000,600000)
 };
#undef LP_ROW
 uint32_t setting=lp_setting();
 return &profiles[LP_HF_WORD(setting)?3:(setting&LP_SR_BIT)?2:setting!=0];
}
#endif
#ifdef __cplusplus
}
#endif
#undef LP_PROFILE_NAME
#undef LP_FIXED_EVENT_DELAY_NS
#undef LP_META_PROCESS_US
#undef LP_SCHEDULE
#define LP_SCHEDULE (lp_current()->schedule)
/* The UI and provisioned selector keep LR in slot 8. */
#define LP_SELECTOR (LP_LR62?8u:LP_SCHEDULE)
#undef LP_SF
#define LP_SF (lp_current()->sf)
#undef LP_BEAT_US
#define LP_BEAT_US ((uint64_t)lp_current()->beat)
#undef LP_CADENCE_BOUND_US
#define LP_CADENCE_BOUND_US ((uint64_t)lp_current()->cadence)
#undef LP_META_BEATS
#define LP_META_BEATS (lp_current()->meta_beats)
#undef LP_PRECHARGE_US
#define LP_PRECHARGE_US ((uint64_t)lp_current()->precharge_us)
#undef LP_CONTROL_LAUNCH_PAD_US
#define LP_CONTROL_LAUNCH_PAD_US ((uint64_t)lp_current()->control_pad_us)
#undef LP_CONTROL_LAUNCH_LATE_US
#define LP_CONTROL_LAUNCH_LATE_US ((uint64_t)lp_current()->control_late_us)
#undef LP_LEASE_US
#define LP_LEASE_US ((uint64_t)lp_current()->lease)
#undef LP_LAUNCH_LATE_US
#define LP_LAUNCH_LATE_US ((uint64_t)lp_current()->rf[0])
#undef LP_LAUNCH_PAD_US
#define LP_LAUNCH_PAD_US ((uint64_t)lp_current()->rf[1])
#undef LP_FOLLOW_OFFSET_US
#define LP_FOLLOW_OFFSET_US ((uint64_t)lp_current()->rf[2])
#undef LP_FOLLOW_LATEST_US
#define LP_FOLLOW_LATEST_US ((uint64_t)lp_current()->rf[3])
#undef LP_PENDING_US
#define LP_PENDING_US ((uint64_t)lp_current()->rf[6])
#undef LP_SYNC_OFFSET_US
#define LP_SYNC_OFFSET_US ((uint64_t)lp_current()->schedule_window[0])
#undef LP_FRAME_END_US
#define LP_FRAME_END_US ((uint64_t)lp_current()->schedule_window[1])
#define LP_FIXED_EVENT_DELAY_NS ((int64_t)lp_delay_ns())
#define LP_PROFILE_NAME (lp_current()->name)
#define LP_META_PROCESS_US (LP_CONTROL_PROCESS_US+lp_radio_budget(112)-10000u)
#define LP_ESTIMATE_INTERVAL(us) (UINT64_C(us)*LP_BEAT_US/UINT64_C(30000000))
static inline uint32_t lp_radio_budget(unsigned bytes){
 /* Explicit header, CRC, CR4/8, preamble 12, BW500, no LDRO. Each
  * reservation includes the existing 10 ms engineering margin. */
 const uint32_t mr=lp_setting();
#ifdef R2_LORA_LR62
 if(!mr)return bytes==112?797456:bytes==24?252688:bytes==32?293648:0;
#else
 if(!mr)return fixture_budget(bytes);
#endif
 /* SF5 uses 6.25 extra preamble symbols and seven coded symbols
  * per block. Keep the full 10 ms scheduling margin. */
 if(LP_HF_WORD(mr)){
  switch(bytes){
  case 112:return 32288;
  case 24:return 16608;
  case 32:return 17952;
  default:return 0;
  }
 }
 switch(bytes){
 case 112:return (mr&LP_SR_BIT)?141200:436496;
 case 24:return (mr&LP_SR_BIT)?51088:141584;
 case 32:return (mr&LP_SR_BIT)?59280:174352;
 default:return 0;
 }
}
#undef LP_TRAIN_US
#undef LP_WINDOW_US
#define LP_TRAIN_US (6*LP_BEAT_US)
#ifdef R2_T096_TIMING_TRIAL
/* Keep 16 SR observations with one beat of spacing tolerance. The physical
 * lease, six-beat training requirement and on-air schedule stay unchanged. */
#define LP_WINDOW_US ((LP_SR?16u:10u)*LP_BEAT_US)
#else
#define LP_WINDOW_US (10*LP_BEAT_US)
#endif
#else
#define LP_SF 11u
#define LP_ESTIMATE_INTERVAL(us) UINT64_C(us)
#endif
