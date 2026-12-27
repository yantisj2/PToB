/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include "lora_passive_schedule.h"

/* Relative LR2021 fits. A normal P1 build may only select the frozen
 * board values. No GNSS input or additional timing authority is implied. */
#if defined(PTOB_W12_MR_DELAY_NS) || defined(PTOB_W12_HF_DELAY_NS) || defined(PTOB_W12_SR_DELAY_NS) || defined(PTOB_W12_LR_TRIM_HZ)
#if !defined(PTOB_ESP_P1) || !defined(PTOB_W12_LORA_RX) || defined(PTOB_HV4) || defined(PTOB_HV4_MR_DELAY_NS) || (W12_COPY_BOARD_PROFILE != 2 && W12_COPY_BOARD_PROFILE != 12)
#error "W12 fits require a P1 LR2021 receiver"
#endif
#if defined(PTOB_MR_OBSERVER) && W12_COPY_BOARD_PROFILE == 12 && W12_GNSS_VERIFIED_INPUTS
#define PTOB_W12_OBSERVER_FIT 1
#endif
#endif
#ifdef PTOB_W12_MR_DELAY_NS
#if PTOB_W12_MR_DELAY_NS < 1 || PTOB_W12_MR_DELAY_NS >= 500000000 || (PTOB_W12_MR_DELAY_NS != 50424581 && !defined(PTOB_W12_OBSERVER_FIT))
#error "Only the L76K observer can replace the W12 MR delay"
#endif
#define SX1262_MR_DELAY_NS ((unsigned)PTOB_W12_MR_DELAY_NS)
#elif defined(PTOB_HV4_MR_DELAY_NS)
#if !defined(PTOB_HV4) || (!defined(PTOB_MR_OBSERVER) && (!defined(PTOB_ESP_P1) || PTOB_HV4_MR_DELAY_NS != 51364102)) || PTOB_HV4_MR_DELAY_NS < 1 || PTOB_HV4_MR_DELAY_NS > 1000000000
#error "Only the isolated HV4 observer can replace its MR prior"
#endif
#define SX1262_MR_DELAY_NS ((unsigned)PTOB_HV4_MR_DELAY_NS)
#else
#define SX1262_MR_DELAY_NS 49664000u
#endif
/* Keep the W12 shadow fit distinct from BLE and SX1262 fits. */
#ifdef PTOB_W12_SR_DELAY_NS
#if defined(PTOB_SR_BLE_FIT_NS) || defined(PTOB_HV4_SR_DELAY_NS) || PTOB_W12_SR_DELAY_NS != 12580494
#error "Unexpected W12 SR delay"
#endif
#define SX1262_SR_DELAY_NS ((unsigned)PTOB_W12_SR_DELAY_NS)
#elif defined(PTOB_SR_BLE_FIT_NS)
#if !defined(PTOB_ESP_P1) || defined(PTOB_HV4) || defined(PTOB_HV4_SR_DELAY_NS) || PTOB_SR_BLE_FIT_NS < 1 || PTOB_SR_BLE_FIT_NS > 1000000000
#error "Unexpected SR receiver fit"
#endif
#define SX1262_SR_DELAY_NS ((unsigned)PTOB_SR_BLE_FIT_NS)
#elif defined(PTOB_HV4_SR_DELAY_NS)
#if !defined(PTOB_HV4) || (!defined(PTOB_MR_OBSERVER) && (!defined(PTOB_ESP_P1) || PTOB_HV4_SR_DELAY_NS != 12815984)) || PTOB_HV4_SR_DELAY_NS < 1 || PTOB_HV4_SR_DELAY_NS > 1000000000
#error "Only the isolated HV4 observer can replace its SR prior"
#endif
#define SX1262_SR_DELAY_NS ((unsigned)PTOB_HV4_SR_DELAY_NS)
#else
#define SX1262_SR_DELAY_NS 12416000u
#endif
/* HF HeaderValid delay from local PPS comparisons. The fit includes
 * capture and reference-path offsets and does not qualify absolute time. */
#ifdef PTOB_W12_HF_DELAY_NS
#if PTOB_W12_HF_DELAY_NS < 1 || PTOB_W12_HF_DELAY_NS >= LP_SR_BIT - LP_HF_BASE || (PTOB_W12_HF_DELAY_NS != 1704274 && (!defined(PTOB_W12_OBSERVER_FIT) || !defined(PTOB_W12_SHADOW_SCAN)))
#error "Only the auto-scanning L76K observer can replace the W12 HF delay"
#endif
#define SX1262_HF_DELAY_NS ((unsigned)PTOB_W12_HF_DELAY_NS)
#define SX1262_HF_CALIBRATION "LR2021_PPS_FIT_UNQUALIFIED"
#elif defined(PTOB_ESP_P1) && (defined(PTOB_HV4) || defined(PTOB_TWATCH))
#define SX1262_HF_DELAY_NS 1763830u
#ifdef PTOB_TWATCH
/* Borrow the HV4 fit pending an independent watch measurement. */
#define SX1262_HF_CALIBRATION "HV4_PRIOR_UNQUALIFIED"
#else
#define SX1262_HF_CALIBRATION "SX1262_PPS_FIT_UNQUALIFIED"
#endif
#else
#define SX1262_HF_DELAY_NS LP_HF_DELAY_NS
#define SX1262_HF_CALIBRATION "SYMBOL_PRIOR_UNQUALIFIED"
#endif
#ifdef PTOB_W12_LR_TRIM_HZ
#if !defined(R2_LORA_LR62) || PTOB_W12_LR_TRIM_HZ != 20000 || R2_LORA_FIXED500_EVENT_DELAY_NS != 100678680
#error "Unexpected W12 LR trim or delay"
#endif
#define SX1262_LR_DELAY_NS ((unsigned)R2_LORA_FIXED500_EVENT_DELAY_NS)
#elif defined(R2_LORA_LR62)
#define SX1262_LR_DELAY_NS 102500000u
#else
#define SX1262_LR_DELAY_NS 99328000u
#endif
#define SX1262_GAP_MS ((uint32_t)((LP_BEAT_US+LP_CADENCE_BOUND_US+LP_PENDING_US)/1000))

/* Called once before opening the radio, or with a drained OFF owner.
 * lp_radio_setting is the codec's shared schedule and correction word. */
static inline void sx1262_select(unsigned schedule){
 const uint32_t delay=schedule==11?SX1262_HF_DELAY_NS:schedule==10?SX1262_SR_DELAY_NS:SX1262_MR_DELAY_NS;
 __atomic_store_n(&lp_radio_setting,lp_profile_word(schedule,delay),__ATOMIC_RELAXED);
}
static inline void sx1262_profile(bool mr){
 sx1262_select(mr?9:8);
}
