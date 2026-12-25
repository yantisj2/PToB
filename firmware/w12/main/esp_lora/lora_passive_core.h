/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
/* ESP receive path from firmware/t096/include/lora_passive_core.h at 42f3da2a.
 * Preserve ESP clock fits independently of Nordic timing calibration. */
#pragma once
#include "lora_passive.h"
#define LP_FIT_CAPACITY 16u
#define LP_RETIRED_BOOTS 8u
struct lp_replay {
 uint64_t boot,meta_ns,retired[LP_RETIRED_BOOTS];
 uint32_t seed,cursor,serial;uint8_t next;
};
/* Preview then commit only after authenticated META and native admission. A
 * monotonic META UTC floor is an ordering guard, never an age/accuracy bound. */
bool lp_replay_admit(const struct lp_replay *,const struct lp_packet *);
void lp_replay_commit(struct lp_replay *,const struct lp_packet *);

/* Independent age interval; never filled from the packet being admitted. */
struct lp_age {
 /* Receiver interval evaluated at admission time, including oscillator error;
  * source_error_ns is an independently established source-event error bound. */
 uint64_t lower_ns,upper_ns,valid_until_us;
 uint32_t source_error_ns;bool source_bound_known;
};
struct lp_pair {uint64_t tick,tx_ns;};
struct lp_rx {
 struct lp_scope scope;
 struct lp_pair fit[LP_FIT_CAPACITY];
 uint8_t context[16],order[LP_ORDER_BYTES];
 uint64_t meta_deadline_us,observed_deadline_us,tz_deadline_us,physical_deadline_us;
 uint64_t pending_tick,pending_epoch,pending_us,pending_deadline_us,last_us,last_tx_ns,last_tick;
 uint64_t hint_us,last_epoch,last_meta_ns;
 uint32_t serial,highest,pending_cursor,hint_cursor,accepted,rejected,missing;
#ifdef R2_LORA_FIXED500_EXPERIMENT
 uint32_t meta_cursor; /* Fresh authenticated META floor; not a physical pair. */
#endif
 uint32_t rms_ns;int32_t rate_ppb;
 /* Existing16 physical pairs fund sparse180/300s HOLD fits. No BLE samples,
  * GNSS witness, additional history or timing authority enters these fits. */
 int32_t baseline_rate_ppb,hold_short_ppb,hold_long_ppb;
 uint32_t hold_short_guard,hold_long_guard;
 struct r2_tz tz;
 uint8_t fit_count;
 bool cached,bounded,pending,have_pair,hint,prediction,trained,hold_selected;
 /* Frozen last-trained UI map. New source fits cannot mutate this anchor.
  * Same emitter physical boot only; no source/RF/freshness/precision authority. */
 uint64_t display_tick,display_ns,display_us,display_epoch;
 int32_t display_rate_ppb,display_phase_ns,phase_offset_ns;
 uint32_t model_accepted;
 bool display_valid,display_acquiring;
#ifdef R2_LORA_FIXED500_RX_REFINEMENT
 bool adaptive_hold_selected;
#endif
};
static inline bool lp_tracking(const struct lp_rx *r,uint64_t now,uint64_t epoch){
 return now<r->observed_deadline_us||(LP_LR62&&r->cached&&r->have_pair&&epoch&&epoch==r->last_epoch&&
        now>=r->last_us&&now<r->physical_deadline_us);
}
void lp_rx_clear(struct lp_rx *);
bool lp_age_admit(const struct lp_age *,uint64_t event_ns,uint64_t now_us,uint64_t *maximum_age_us);
/* Packet arguments must have passed lp_decode with their current context.
 * Physical ingress must retain its original timestamp/incarnation. observed_us
 * is only the completion deadline check, never the precision event origin. */
bool lp_rx_meta(struct lp_rx *,const struct lp_packet *,const struct r2_group_config *,const struct lp_age *,
                uint64_t event_us,uint64_t observed_us);
bool lp_rx_hint(struct lp_rx *,const struct lp_packet *,uint64_t packet_end_us,uint64_t observed_us);
bool lp_rx_sync(struct lp_rx *,uint32_t cursor,uint64_t tick,uint64_t epoch,uint64_t event_us,uint64_t observed_us);
bool lp_rx_follow(struct lp_rx *,const struct lp_packet *,const struct lp_age *,uint64_t epoch,uint64_t observed_us);
#if defined(R2_LORA_PASSIVE_SLOW) && defined(R2_LORA_FIXED500_EXPERIMENT)
/* Separate same-context human observer. Authentication, physical capture,
 * cursor and two-step checks remain mandatory. These calls never renew META
 * or create source-age/authority bounds; use only the display projection. */
bool lp_rx_watch_sync(struct lp_rx *,uint32_t cursor,uint64_t tick,uint64_t epoch,uint64_t event_us,uint64_t observed_us);
bool lp_rx_watch_follow(struct lp_rx *,const struct lp_packet *,uint64_t epoch,uint64_t observed_us);
#endif
/* Commit at an actual current capture after FOLLOW processing, never a
 * fabricated arrival time. Frequency/phase fits consume prior physical pairs. */
bool lp_rx_discipline(struct lp_rx *,uint64_t tick,uint64_t epoch,uint64_t now_us);
void lp_rx_expire(struct lp_rx *,uint64_t now_us);
bool lp_rx_estimate(const struct lp_rx *,uint64_t tick,uint64_t epoch,uint64_t now_us,uint64_t *utc_ns);
/* Same-boot human watch extrapolation. Expiry cannot renew any permission.
 * Discontinuous local time/capture permanently discards this display cache. */
bool lp_rx_display_estimate(struct lp_rx *,uint64_t tick,uint64_t epoch,uint64_t now_us,uint64_t *utc_ns);
/* Original envelope only. This never qualifies absolute uncertainty or grants
 * GM/election, BLE relay, RC7/RC9 or USB authority. */
bool lp_rx_envelope_current(const struct lp_rx *,const struct lp_age *,uint64_t now_us);
