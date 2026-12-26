/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include "lora_rc8_policy.h"
#include "../protocol/gm_coordination.h"
#include <stddef.h>
/* This is deliberately independent of normal source/precision/USB owners. */
enum r2_lora_tx_wait {R2_LORA_TX_READY,R2_LORA_TX_PROFILE,R2_LORA_TX_BLOCKED,
 R2_LORA_TX_CAP,R2_LORA_TX_FAULT};
/* Passive RX uses the wire3 lp_kind, or UNKNOWN for a CRC-valid foreign payload. */
#define R2_LORA_ACTIVITY_UNKNOWN 5u
/* Passive RX snapshot. Values 1..64 encode zero-based hop + 1. */
enum {R2_RX_META=65,R2_RX_FIXED};
/* Descriptive observer publication only. No history/model/export is copied.
 * Updated alongside published under lock, projected after copying/unlocking. */
struct rf_observer_map {
 uint64_t tick,ns,epoch,fresh_until_us,root,boot;
 int32_t rate,phase;
 uint32_t source_epoch,train;
 bool valid,rate_valid,provisional;
};

struct r2_lora_view {
 /* Presentation metadata; tz_observed means original observed META lifetime,
  * with no independently bounded source-age or timing/export permission. */
 uint64_t tz_until_us;
 struct r2_tz tz;
 /* Occupy existing alignment space; display estimates add no mutable RAM.
  * Conservative remaining lease in8s units, projected from original expiry. */
 /* Positive excess delay when rtt_positive; otherwise the learned floor. */
 /* Passive wire3 has no RTT jobs; reuse that field for actual current-fit
  * physical span. These display observations grant no clock authority. */
 union {uint32_t rtt_value_ns;uint32_t fit_span_ms;};
 uint64_t utc_us,until_us,sampled_us,display_until_us;
 uint32_t age_ms,link_rms_ns,rx_age_ms,activity_age_ms,fit_age_ms;
 int16_t rssi_half_dbm;int8_t snr_quarter_db;uint8_t activity_kind;
 uint16_t root_tag,emitter_tag,parent_tag;
 uint8_t state,assurance,choice,link_samples,kind,parent_class,parent_accuracy;
 uint8_t requested:1,active:1,transmitter:1,fault:1,quality_known:1,time_valid:1,parent_quality:1,coord_follow:1;
 uint8_t display_held:1,rssi_valid:1,rtt_base_count:2,rtt_positive:1,display_acquiring:1,tz_observed:1,context_known:1;
 union {uint8_t rtt_life_8s;uint8_t tx_wait_reason;uint8_t rx_tuning;};
 /* Authenticated boot cache and causal pre-update error. These are human
  * observations, separate from time_valid/quality_known and live until_us. */
 /* Role-exclusive presentation only; no extra snapshot RAM or RF authority. */
 union {
  struct {uint32_t prediction_rms_ns,prediction_age_ms,prediction_n;};
  struct {uint32_t tx_pairs,tx_restart_ms,tx_airtime_ms;};
 };
 union {bool metadata_cached;bool tx_stats_valid;};
 bool observer_available:1,lr_fine:1,lr_pair:1,lr_shadow:1;
#ifdef R2_LORA_DUAL_PROFILE
 uint8_t radio_schedule;
 bool scanning;
#endif
};
/* A trained LR trial map can witness PPS without selecting a clock source.
 * Raw edge validity, reference and population checks still apply. */
static inline bool r2_lora_shadow_ready(const struct r2_lora_view *v){
 return v->lr_shadow||(v->choice==RC8_SELECT_LORA&&v->state==RC8_AVAILABLE);
}
_Static_assert(sizeof(struct r2_lora_view)<=104,"LoRa view with retained observer diagnostics");
/* Freshness limits from the original physical pair. Slow mode separately
 * retains a same-boot UI-only HOLD cache;120s is not its display lifetime.
 * Legacy/fast display continuation remains bounded by its existing policy. */
#ifdef R2_LORA_PASSIVE_SLOW
#include "../protocol/lora_passive_schedule.h"
#define R2_LORA_DISPLAY_HOLD_US LP_HOLD_US
#define R2_LORA_FIT_HOLD_MS (LP_HOLD_US/1000)
#define R2_LORA_SIGNAL_HOLD_MS (LP_HOLD_US/1000)
#else
#define R2_LORA_DISPLAY_HOLD_US UINT64_C(20000000)
#define R2_LORA_FIT_HOLD_MS 24000u
#define R2_LORA_SIGNAL_HOLD_MS 12000u
#endif
/* Pair age starts at SYNC, before FOLLOW can be authenticated. Wait until
 * the second missing slot has exhausted launch jitter and the pending
 * window. This is display hysteresis only, never a clock authority lease. */
#ifdef R2_LORA_DUAL_PROFILE
#define R2_LORA_GAP_MS ((uint32_t)((LP_BEAT_US+LP_CADENCE_BOUND_US+LP_PENDING_US)/1000))
#define R2_LORA_TRAIN_S ((unsigned)LP_ESTIMATE_INTERVAL(180))
#define R2_LORA_HISTORY_S ((unsigned)(LP_WINDOW_US/1000000))
#else
#define R2_LORA_GAP_MS 35000u
#define R2_LORA_TRAIN_S 180u
#define R2_LORA_HISTORY_S 300u
#endif
/* Minimum deadband for relative propagation estimates; not an accuracy bound. */
#define R2_LORA_TOF_FLOOR_NS UINT32_C(1000)
void r2_lora_name_publish(const char *);
void r2_lora_tz_publish(struct r2_tz,uint64_t until_us,uint64_t root,uint64_t root_boot,uint32_t epoch);
void r2_lora_view_named(struct r2_lora_view *,uint64_t *factory,char name[25]);
void r2_lora_init(uint64_t factory,uint64_t boot,uint64_t transmitter,const struct r2_group_config *);
void r2_lora_control(bool profile_rc,bool allowed,enum rc8_selected normal_source);
#ifdef R2_LORA_FIXED500_EXPERIMENT
enum r2_lora_source_gate {R2_LORA_SOURCE_READY,R2_LORA_SOURCE_SCOPE,
 R2_LORA_SOURCE_GNSS,R2_LORA_SOURCE_BLE_MAP,R2_LORA_SOURCE_BLE_QUALITY,
 R2_LORA_SOURCE_CAPTURE,R2_LORA_SOURCE_REVOKED,R2_LORA_SOURCE_UNAVAILABLE,
 R2_LORA_SOURCE_BLE_HOLDOVER};
/* Diagnostic only, stored in spare owner flag bits; grants no RF authority. */
void r2_lora_source_status(enum r2_lora_source_gate);
/* Read-only check of an already-published fixed500 holdover permission. The
 * PT owner has verified the same live control/train binding under its lock. */
struct r2_capture;
/* Optional candidate already has the independent LoRa bounds applied. Any
 * tighter candidate permission still fences the prior copy. NULL is the
 * existing natural-expiry hold, never a new admission or renewal. */
/* Candidate bounds are unextended source permissions. The existing fixed
 * margin is compared once; no copy is renewed or made valid by this query. */
bool r2_lora_source_hold(const struct rc8_scope *,struct r2_capture,const struct rc8_export *);
/* Qualified BLE observation only; never a LoRa clock/authority input. */
bool r2_lora_ble_needed(void);
struct lp_ble_scope;
void r2_lora_ble_observe(const struct lp_ble_scope *,uint64_t until_us,uint32_t refused,uint64_t now_us);
bool r2_lora_ble_shadow_allowed(void);
#endif
/* Computed by serialized BLE owner from original authenticated contact leases. */
void r2_lora_mesh_contact(bool present);
void r2_lora_request(bool on);
/* Temporary five-minute lab cadence; never changes eligibility or authority. */
void r2_lora_rtt_lab(bool on);
/* Main-owner bridge into the existing causal PPS observer; no witness feedback. */
void r2_lora_shadow_publish(void);
void r2_lora_toggle(void);
void r2_lora_stop(void);
int r2_lora_close_result(void);
bool r2_lora_source_needed(void);
void r2_lora_source_publish(const struct rc8_export *);
void r2_lora_source_withdraw(void);
void r2_lora_quality_publish(const struct rc8_scope *,const struct rc8_quality *);
void r2_lora_parent_quality(uint64_t factory,uint64_t boot,uint8_t clock_class,uint8_t accuracy,uint64_t parent_seen_us);
void r2_lora_view(struct r2_lora_view *);
void r2_lora_coordination(struct r2_gm_coordination *);
void r2_lora_origin(bool actually_serving,uint64_t incarnation,uint32_t epoch);
#ifdef R2_LORA_PASSIVE_SLOW
void r2_lora_gm_admission(bool serving,uint64_t original_until_us,bool explicit_primary_handoff,uint32_t source_epoch,uint32_t capture_epoch);
bool r2_lora_transmitter_quiescent(void);
#endif
#if defined(R2_LORA_PASSIVE_FAST)||defined(R2_LORA_PASSIVE_SLOW)
void r2_lora_console_poll(uint64_t boot,uint64_t now_ms);
int r2_lora_power_json(char *,size_t,int result);
int r2_lora_diagnostics_json(char *,size_t,int result);
#endif
int r2_lora_json(char *,size_t,int result);

/* Explicit single-job lab request; only passive slow supports transmission.
 * Query JSON also explains untrained/expired receiver UTC. No persistent mode. */
int r2_lora_utc_request(uint64_t token,uint32_t delay_ms,bool allow_over_cap);
int r2_lora_utc_json(char *,size_t,int result);

/* Select an exclusive radio role after physical closure; requests remain volatile. */
int r2_lora_mode_request(bool tx);
#ifdef R2_LORA_DUAL_PROFILE
int r2_lora_select_profile(unsigned schedule);
int r2_lora_profile_request(unsigned schedule,uint32_t delay_ns);
int r2_lora_restart(void);
#ifdef R2_T096_TIMING_TRIAL
#define R2_LORA_RX_BYPASS 256u
int r2_lora_rx_gain_request(unsigned gain);
#endif
#endif

#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
void r2_lora_age(struct r2_lora_view *v,uint64_t now,bool source,bool allowed);
#endif
