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
#define LP_ORDER_BYTES 1u /* Fixed PHY never derives or reads a hop order. */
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
#define LP_SCHEDULE 8u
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
#define LP_PROFILE_NAME "RAM_FIXED500_30_360"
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

/* Standard LoRa v1. Only the Nordic radio owner changes this word, after
 * physical closure. Zero is legacy LR. MR and SR store delay + 1. Bit 30 selects SR.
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
static inline uint32_t lp_profile_word(unsigned schedule,uint32_t delay){
 return schedule==8?0u:(schedule==10?LP_SR_BIT:0u)|(delay+1u);
}
static inline int32_t lp_delay_ns(void){
 uint32_t setting=lp_setting();
 return setting?(int32_t)((setting&~LP_SR_BIT)-1):R2_LORA_FIXED500_EVENT_DELAY_NS;
}
#undef LP_SCHEDULE
#undef LP_FIXED_EVENT_DELAY_NS
#undef LP_PROFILE_NAME
#undef LP_BEAT_US
#undef LP_META_BEATS
#undef LP_META_PROCESS_US
#define LP_SCHEDULE (LP_SR?10u:lp_setting()?9u:8u)
#define LP_SF (LP_SR?8u:lp_setting()?10u:11u)
/* The SR frame must complete before the next 5 s slot. All times
 * reference the original slot or captured edge, never a retry. */
#undef LP_SYNC_OFFSET_US
#undef LP_FRAME_END_US
#undef LP_FOLLOW_OFFSET_US
#undef LP_FOLLOW_LATEST_US
#undef LP_LAUNCH_PAD_US
#undef LP_LAUNCH_LATE_US
#undef LP_CONTROL_LAUNCH_PAD_US
#undef LP_CONTROL_LAUNCH_LATE_US
#undef LP_PENDING_US
#undef LP_LEASE_US
#define LP_SYNC_OFFSET_US (LP_SR?UINT64_C(1500000):UINT64_C(7000000))
#define LP_FRAME_END_US (LP_SR?UINT64_C(4000000):UINT64_C(15000000))
#define LP_FOLLOW_OFFSET_US (LP_SR?UINT64_C(600000):UINT64_C(2500000))
#define LP_FOLLOW_LATEST_US (LP_SR?UINT64_C(1400000):UINT64_C(4500000))
#define LP_LAUNCH_PAD_US (LP_SR?UINT64_C(750000):UINT64_C(2700000))
#define LP_LAUNCH_LATE_US (LP_SR?UINT64_C(500000):UINT64_C(1000000))
#define LP_CONTROL_LAUNCH_PAD_US (LP_SR?UINT64_C(900000):UINT64_C(3250000))
#define LP_CONTROL_LAUNCH_LATE_US (LP_SR?UINT64_C(750000):UINT64_C(3000000))
#define LP_PENDING_US (LP_SR?UINT64_C(2000000):UINT64_C(7000000))
#define LP_LEASE_US (LP_SR?UINT64_C(240000000):UINT64_C(420000000))
#define LP_FIXED_EVENT_DELAY_NS ((int64_t)lp_delay_ns())
#define LP_PROFILE_NAME (LP_SR?"RAM_FIXED500_5_180":lp_setting()?"RAM_FIXED500_15_360":"RAM_FIXED500_30_360")
#define LP_BEAT_US (LP_SR?UINT64_C(5000000):lp_setting()?UINT64_C(15000000):UINT64_C(30000000))
#define LP_META_BEATS (LP_SR?36u:lp_setting()?24u:12u)
#define LP_META_PROCESS_US (LP_CONTROL_PROCESS_US+lp_radio_budget(112)-10000u)
#define LP_ESTIMATE_INTERVAL(us) (LP_SR?UINT64_C(us)/6:(UINT64_C(us) >> (lp_setting()!=0)))
static inline uint32_t lp_radio_budget(unsigned bytes){
 /* Explicit header, CRC, CR4/8, preamble 12, BW500, no LDRO. Each
  * reservation includes the existing 10 ms engineering margin. */
 const uint32_t mr=lp_setting();
 switch(bytes){
 case 112:return (mr&LP_SR_BIT)?141200:mr?436496:797456;
 case 24:return (mr&LP_SR_BIT)?51088:mr?141584:273168;
 case 32:return (mr&LP_SR_BIT)?59280:mr?174352:305936;
 default:return 0;
 }
}
#undef LP_TRAIN_US
#undef LP_WINDOW_US
#define LP_TRAIN_US LP_ESTIMATE_INTERVAL(180000000)
#define LP_WINDOW_US LP_ESTIMATE_INTERVAL(300000000)
#else
#define LP_SF 11u
#define LP_ESTIMATE_INTERVAL(us) UINT64_C(us)
#endif
