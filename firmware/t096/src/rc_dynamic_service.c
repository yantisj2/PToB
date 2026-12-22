#ifdef R2_COMMON_IMAGE
#include "mesh_boot.h"
#endif
#include "cleanup_budget.h"
/* SPDX-License-Identifier: Apache-2.0
 * Dynamic RC7 profile. Separate reusable controller owner; no GM election.
 * TIMER3 and the native observation adapter supply every timing capture.
 */
#include "ble_service.h"
#include "rf_clock.h"
#include "ble_transport.h"
#include "capture.h"
#include "core.h"
#include "link_quality.h"
#include "radio_audit.h"
#include "radio_capture.h"
#include "rc_boundary.h"
#ifdef R2_GM7_SURVEY
#include "gm7_controller.h"
#endif
#include "rc_direct_calibration.h"
#include "rc_dynamic.h"
#include "rc_scan_ingress.h"
#ifdef R2_TZ_WIRE
#include "../protocol/gm7_codec.h"
static struct r2_tz_lease coarse_tz;
static struct r2_tz advertised_tz;
/* Existing GM sequence or relay challenge orders metadata within the admitted
 * parent context. Reset only at an actual context replacement. */
static uint64_t coarse_tz_sequence;
#endif
#include "rc_field_policy.h"
#include "rc_gm_adapter.h"
#ifdef R2_HT1
#include "rc_display_coarse.h"
#endif
#include "rc_admission_policy.h"
#if defined(R2_GM7_NATIVE) && defined(R2_RC_PROFILE)
#include "rc_mesh.h"
#define RC_LOCAL_MESH 1
static struct rc_mesh_trial mesh_trial;
#endif
#include "rc_transport_hold.h"
#include "rc_shadow.h"
#include "holdover.h"
#ifdef R2_PC_PROFILE
#include "pc_experiment.h"
#endif
#include "rc_slots.h"
#include "rc_stream_quality.h"
#include "rc_search.h"
#include "rc_gm_failover.h"
#include "role_announcement.h"
#include "rc_phase_policy.h"
#include "precision_schedule.h"
#include "rc_unicast.h"
#ifdef R2_USB_SOURCE_STREAM
#include "usb_source.h"
#endif
#include "time_service.h"
#include "timing_events.h"
#include "ht1_timing_diag.h"
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/sys/atomic.h>
static struct rc5_routes routes;
static struct rc7_receiver receiver;
#ifdef R2_TIMING_DIAGNOSTICS
static HT1_GAP_OUTLINE void ht1_gap_note(uint32_t flags){HT1_GAP_OBSERVE(receiver,flags);}
#define HT1_GAP_NOTE(flags) ht1_gap_note(flags)
#else
#define HT1_GAP_NOTE(flags) ((void)0)
#endif
#define timing receiver.clock
static struct rc7_path upstream_path, publication_path;
static bool transmitter, exclude_direct;
static uint64_t self_identity, forced_parent;
static uint64_t local_boot;
static bool stop(void);
static struct rc_transport_hold downstream_hold;
static struct rc_pa_recovery pa_recovery;
static void slot_hint_update(void);
static uint64_t last_context_progress;
static struct r2_link_quality delivery;
static struct rc5_rate_fit fit;
static uint32_t fit_rms = RC5_UNKNOWN;
static bool fit_rms_valid;
static struct rc5_clock local_clock;
static struct r2_group_config group;
static struct r2_service_status status;
#ifdef R2_LORA
/* One UI-only delivered map; published with status under state_lock. Identity,
 * source expiry and sampled kernel bounds come from that same status commit. */
struct rf_rc_map {
 uint64_t effective,anchor_tick,anchor_ns,epoch,until_tick;
 int64_t utc_offset;
 int32_t ppb,phase_ns;
};
static struct rf_rc_map rf_rc;
_Static_assert(sizeof(struct rf_rc_map)==56,"RF RC map scalar publication budget");
#endif

static struct r2_identity identity;
/* Route indices are bounded by validated RC5 routes. Keep their storage
 * narrow: eight extra BSS bytes can advance native stack alignment by64B. */
static uint8_t node, parent_index;
_Static_assert(RC5_NODES <= UINT8_MAX, "RC owner route index storage");
static int32_t direct_phase_bias;
static uint32_t capture_epoch;
static uint64_t rebind_parent_boot, rebind_root_boot;
static uint32_t rebind_root_epoch, rebind_capture_epoch;
static uint64_t fit_parent_boot, fit_root_boot;
static uint32_t fit_parent_epoch, fit_root_epoch;
static struct rc7_packet published;
static struct rc5_origin current_origin;
static uint8_t current_proof[16];
static struct rc5_correction sent[2];
static unsigned sent_count, publication, train = 1, rx, tx, restarts,
                                         wire_rejected, stale_tx;
static uint32_t reservation_max, prepare_max, window_max;
static uint64_t publish_ticks, discipline_at, discipline_gap_max,
    usable_tx_from;
static uint32_t holdover_expiries, holdover_recoveries;
static bool holdover_expired;
static uint64_t last_rx;
#if defined(R2_LORA) && !defined(R2_PC_PROFILE)
static uint64_t last_display_rx;
#endif
#include "rc_dynamic_delivery.inc"
/* Explicit operator operating policy; not a measured precision bound. */
#define RC_FIELD_HOLD_TICKS UINT64_C(8000000)
static bool start_prepared, phase_admitted;
static uint64_t phase_rx, start_delay, requested, restart_at;
static uint64_t phase_step_at;
static struct rc_phase_retry phase_retry;
static uint64_t phase_log_at;
static int phase_last_result;
static int64_t slot_target_ns, parent_slot_delta_ns, phase;
/* RF placement and numerical time have different references. A corrected,
 * authenticated parent ADDRESS capture anchors the local 62.5 ms RF frame.
 * The inherited RootEnvelope.frame remains exclusively a source-time field.
 * Both captures use this owner's epoch and 16 MHz hardware counter; neither
 * host arrival nor local GPS supplies phase. The ordinary map hold is also
 * the maximum age of a usable phase anchor. */
static bool parent_radio_phase(uint64_t tick) {
  if (!phase_rx || tick < phase_rx || tick - phase_rx >= local_clock.hold_ticks)
    return false;
  uint64_t relative = (tick - phase_rx) % RC_RELAY_PERIOD_TICKS;
  phase = (routes.node[parent_index].slot * RC_RELAY_SLOT_NS +
           (int64_t)(relative * 125 / 2)) %
          RC_RELAY_PERIOD_NS;
  return true;
}
static int64_t slot_phase_error(void) {
  const int64_t frame = (int64_t)RC_RELAY_PERIOD_NS;
  int64_t error = slot_target_ns - phase;
  /* Closest occurrence of the legal slot in the periodic RF frame.
   * Phase legality is checked when constructing the route. */
  if (error > frame / 2)
    error -= frame;
  else if (error < -frame / 2)
    error += frame;
  return error;
}
static bool awaiting_first_tx, running, scanning, creating, parent_synced,
    parent_known;
static struct bt_le_per_adv_sync *sync;
static uint8_t sync_sid = 12;
static uint64_t sync_started, sync_retry_at;
static uint32_t sync_cancels;
static uint32_t sync_terms, sync_term_ms;
static uint8_t sync_term_reason;
#ifdef R2_MHAT
static bool mhat_management_scan, mhat_scan_drain_tried;
#endif
static int sync_close_error;
static struct bt_le_ext_adv *pa;
static bt_addr_le_t parent;
static atomic_t fault, stop_requested, started;
/* Failure-only metadata. Owner provenance advances after existing join/reset gates.
 * A missing/preempted metadata write is UNKNOWN; it never gates fault. */
static atomic_t first_check_site;
_Static_assert(sizeof first_check_site==4,"One failure-only scalar");
static struct k_thread owner_thread;
K_THREAD_STACK_DEFINE(owner_stack, 8192);
K_MUTEX_DEFINE(state_lock);
#include "holdover_service.inc"
static uint32_t transport_snapshot[13];
static uint32_t acquisition_snapshot[20];
static uint32_t cap_received, cap_authenticated, cap_usable;
static uint64_t mono_us(void) {
  return k_ticks_to_us_floor64(k_uptime_ticks());
}
#include "rc_check_site.h"
static void check_at(bool ok,const char *why,unsigned site){
  if(!ok){
    /* Capture volatile owner provenance only on failure. The original fault
     * CAS remains the sole error decision, regardless of metadata contents. */
    uint32_t token=(uint32_t)atomic_get(&first_check_site);
    if(atomic_cas(&fault,0,-EIO)){
      if((token&R2_RC_CHECK_GENERATION_MASK)!=R2_RC_CHECK_GENERATION_MASK)
        (void)atomic_cas(&first_check_site,(atomic_val_t)token,
          (atomic_val_t)((token&R2_RC_CHECK_GENERATION_MASK)|r2_rc_check_pack(site)));
      r2_timing_event(R2_TIMING_OWNER_FAULT,-EIO,self_identity,r2_crc32(why,strlen(why)),0,0);
#if defined(R2_RC_DYNAMIC_FIXTURE)
      printk("RC7_OWNER_FAULT self=%016llx reason=%s\n",
             (unsigned long long)self_identity,why);
#endif
    }
  }
}
#define RC_CHECK_BASE 0u
#define RC_CHECK_LINE_MAX 2559u
#define check(ok,why) do{ \
 _Static_assert(__LINE__<=RC_CHECK_LINE_MAX,"RC check source domain exhausted"); \
 if (!(ok)) check_at(false,(why),RC_CHECK_BASE+__LINE__); \
}while(0)

static struct rc_slots slot_state;
/* Advisory placement only; survives scope/owner recovery, never supplies time. */
static uint8_t retained_slot;
static bool slot_startup_checked;
static bool slot_selected, slot_change_requested, slot_scan_failed,
    slot_move_pending;
static uint64_t slot_move_until;
static uint64_t upstream_retry_at;
static uint32_t client_quiet_faults, slot_requests, upstream_recoveries;
static bool stop(void);
static bool parent_path_usable(const struct rc7_path *path) {
  if (!path->depth || !rc7_path_valid(path))
    return false;
  for (unsigned i = 0; i <= path->depth; ++i)
    if (path->node[i].id == self_identity)
      return false;
  return true;
}
static bool make_publication_path(void) {
  if (!transmitter || !routes.node[node].transmitter ||
      !rc7_path_valid(&upstream_path) || !rc7_can_extend(&upstream_path) ||
      !capture_epoch)
    return false;
  publication_path = upstream_path;
  publication_path.depth++;
  publication_path.node[publication_path.depth] =
      (struct rc7_node){.id = self_identity,
                        .boot = local_boot,
                        .train = train,
                        .epoch = capture_epoch,
                        .slot = routes.node[node].slot,
                        .role = 1};
  return rc7_path_valid(&publication_path);
}
static struct rc_stream_sample stream_sample;
#ifdef R2_RC_AGE_SHADOW
#include "rc_age_shadow.h"
#include "rc_recovery_shadow.h"
static void recovery_observe(struct r2_capture current, bool strict);
static void recovery_transmit(uint64_t tick, bool offers, bool strict);
static void recovery_fence(void), recovery_publish(void), recovery_reset(void);
static struct rc_age_shadow age_trial[RC_TRIAL_COUNT];
static struct rc_age_stats age_view[RC_TRIAL_COUNT];
void r2_dynamic_age_snapshot(uint8_t out[64], bool extended) {
  k_mutex_lock(&state_lock, K_FOREVER);
  memcpy(out, &age_view[extended ? RC_TRIAL_300 : RC_TRIAL_275], sizeof age_view[0]);
  k_mutex_unlock(&state_lock);
}
#endif
static void reset_local_fit(uint64_t hold_ticks) {
  timing.continuity = false;
  pa_recovery = (struct rc_pa_recovery){0};
  stream_sample = (struct rc_stream_sample){0};
  fit = (struct rc5_rate_fit){0};
  local_clock = (struct rc5_clock){.hold_ticks = hold_ticks};
}
static bool layout_path(const struct rc7_path *path) {
  if (!rc7_path_valid(path))
    return false;
  /* A terminal parent still supplies valid receiver time. */
  bool extend = transmitter && rc7_can_extend(path);
  uint8_t parent_phase = path->node[path->depth].slot;
  uint8_t own_depth = path->depth + (extend ? 1 : 0);
  /* The validated layout belongs to this admitted path until the parent or
   * service is reset. Renewing its lease cannot change an active RF phase
   * or overwrite the slot survey that currently owns placement. */
  if (rc7_path_same(&upstream_path, path))
    return true;
  struct rc5_routes next = {.count = path->depth + 2, .dynamic = true};
  for (unsigned i = 0; i <= path->depth; i++) {
    if (path->node[i].id == self_identity)
      return false;
    next.node[i] = (struct rc5_node){.id = path->node[i].id,
                                     .parent = i ? i - 1 : 0,
                                     .depth = i,
                                     .slot = path->node[i].slot,
                                     .transmitter = true};
  }
  unsigned own = next.count - 1;
  uint8_t slot = extend ? rc7_next_phase(parent_phase) : 255;
  uint8_t max_slot = rc_slots_publish_max(own_depth);
  bool retained = extend && retained_slot <= max_slot &&
                  rc7_phase_legal(own_depth, parent_phase, retained_slot) &&
                  own_depth <= RC7_LEGACY_DEPTH;
  if (retained)
    slot = retained_slot;
  else if (extend && routes.node[node].slot <= max_slot &&
           rc7_phase_legal(own_depth, parent_phase, routes.node[node].slot))
    slot = routes.node[node].slot;
  next.node[own] = (struct rc5_node){.id = self_identity,
                                     .parent = own - 1,
                                     .depth = own_depth,
                                     .slot = slot,
                                     .transmitter = extend};
  if (!rc5_routes_valid(&next))
    return false;
  if (running) {
    if (!stop())
      return false;
    sent_count = 0;
    if (train == UINT32_MAX) {
      check(false, "train exhausted");
      return false;
    }
    ++train;
    phase_admitted = false;
    start_prepared = false;
    restart_at = 0;
  }
  slot_selected = false;
#ifdef R2_TZ_WIRE
  coarse_tz=(struct r2_tz_lease){0};coarse_tz_sequence=0;
#endif
  r2_shadow_normal_withdraw();
#ifdef R2_USB_SOURCE_STREAM
  r2_usb_source_withdraw();
#endif
  /* All ancestors belong to the map scope, including changes that leave
   * the final sender's boot/train tuple unchanged. */
  reset_local_fit(own_depth >= 2 ? RC7_DEEP_HOLD_TICKS : RC_FIELD_HOLD_TICKS);
  current_origin = (struct rc5_origin){0};
  memset(current_proof, 0, sizeof current_proof);
  sent_count = 0;
  discipline_at = 0;
  phase_rx = 0;
  phase_step_at = 0;
  phase_retry = (struct rc_phase_retry){0};
  phase_log_at = 0;
  phase_admitted = holdover_expired = false;
  fit_rms_valid = false;
  node = own;
  parent_index = own - 1;
  routes = next;
  upstream_path = *path;
  slot_target_ns = extend ? slot * (int64_t)RC_RELAY_SLOT_NS : 0;
  parent_slot_delta_ns =
      extend ? rc7_phase_steps(parent_phase, slot) * (int64_t)RC_RELAY_SLOT_NS : 0;
  if (extend && !slot_selected) {
    rc_slots_init(&slot_state, slot, parent_phase);
    slot_state.cyclic = own_depth > RC7_LEGACY_DEPTH;
    /* A normal first intermediary leaves one legal slot for the second.
     * The policy follows authenticated depth, never a clock name. */
    slot_state.preferred_max_slot = max_slot;
#if defined(R2_RC_DYNAMIC_FIXTURE)
    extern uint8_t r2_rc7_fixture_preferred_max_slot(uint64_t, uint8_t);
    slot_state.preferred_max_slot = r2_rc7_fixture_preferred_max_slot(
        self_identity, slot_state.preferred_max_slot);
#endif
    slot_selected = retained;
  }
  return true;
}
static bool set_local_slot(uint8_t slot) {
  struct rc5_routes next = routes;
  next.node[node].slot = slot;
  if (!rc5_routes_valid(&next))
    return false;
  routes = next;
  timing.routes = next;
  slot_target_ns = slot * (int64_t)RC_RELAY_SLOT_NS;
  parent_slot_delta_ns = rc7_phase_steps(routes.node[parent_index].slot, slot) * (int64_t)RC_RELAY_SLOT_NS;
  return true;
}
/* Idle relays do not need child demand to establish clock authority. */
static bool precision_map_at(uint64_t tick, struct rc5_stamp *stamp) {
  return !parent_count0_at &&
      parent_known && fit.valid && !holdover_expired &&
      timing.bound && tick<timing.context_until &&
      discipline_at && tick >= discipline_at &&
      tick-discipline_at < local_clock.hold_ticks &&
      rc5_clock_capture(&local_clock,&timing,tick,stamp) && stamp->state == RC5_LOCKED && stamp->pll_tracking &&
      stamp->ns < current_origin.expires;
}
static bool precision_current_at(uint64_t tick) {
  struct rc5_stamp stamp;
  return parent_synced && precision_map_at(tick,&stamp);
}
static bool precision_synced_at(uint64_t tick) {
  return rc_stream_settled(&stream_sample) && precision_current_at(tick);
}
/* Only the continuing PA owner may ride through lost sync. Cold starts,
 * admission, USB and unicast still require the full receiver window. */
static bool pa_time_at(uint64_t tick,uint64_t physical_tx,bool offered) {
  if(!running||(!pa_recovery.original&&!physical_tx))return precision_synced_at(tick);
  struct rc5_stamp stamp;
  if(parent_count0_at==UINT64_MAX||!timing.bound||tick>=timing.context_until||
     !parent_known||!timing.reference.valid){
    pa_recovery=(struct rc_pa_recovery){0};
    return false;
  }
  if(!phase_admitted||!precision_map_at(tick,&stamp)){
    rc_pa_gap(&pa_recovery,phase_rx);
    return false;
  }
  return rc_pa_allowed(&pa_recovery,tick,stamp.ns,phase_rx,discipline_at,
      timing.context_until,current_origin.expires,parent_synced,
      rc_stream_settled(&stream_sample),physical_tx,offered);
}
static bool precision_synced(void) {
  /* RX processing can install a map newer than the owner's loop-start sample.
   * Use a fresh physical capture for callers that hold that older sample. */
  struct r2_capture current;
  return r2_capture_now(&current) && precision_synced_at(current.tick);
}
static bool downstream_ready(void) {
  return running && phase_admitted && sent_count && tx && precision_synced();
}
static bool stop(void);
static void slot_hint_update(void);
struct candidate {
  uint64_t id, seen;
  uint32_t cooldown;
  bt_addr_le_t address;
  int8_t rssi;uint8_t depth;
  bool relay : 1, publishing : 1, fresh : 1, cooling : 1, serving : 1;
};
static struct candidate candidates[8];
static uint8_t parent_min_hop;
_Static_assert(sizeof(struct candidate)<=32,"Fixed locator storage funds failover state");
static struct rc_gm_failover gm_failover;
static struct rc_search parent_search;
static uint64_t candidate_since, upstream_bad_since, parent_selected_at,
    parent_stage_at, parent_usable_at;
static bool upstream_usable, relay_fallback;
static bool parent_relay, parent_failed, parent_locked, parent_ineligible;
static struct rc_stream_history stream_history;
/* Admission is bounded from selection, including all PENDING replies. The first
 * authenticated admission starts a full clock trial; renewals cannot rearm it. */
/* Monotonic startup stages0..3, set only by parent_wait(1/2/3) or reset. */
static uint8_t parent_admission;
static bool parent_acquiring(uint64_t now) {
  uint64_t admission = parent_relay ? RC_STREAM_RELAY_ADMISSION_US
                                    : RC_STREAM_ADMISSION_US;
  uint64_t allowance = parent_relay ? RC_STREAM_ACQUIRE_US
                                    : RC_STREAM_GM_ACQUIRE_US;
  uint64_t trial = parent_relay ? RC_STREAM_TRIAL_US : RC_STREAM_GM_TRIAL_US;
  return !parent_ineligible && now >= parent_selected_at &&
      now >= parent_stage_at && now - parent_selected_at < trial &&
      (parent_admission < 2 ? now - parent_selected_at < admission
                            : now - parent_stage_at < allowance);
}
static bool __attribute__((noinline)) parent_recently_usable(uint64_t now) {
  const uint64_t grace = parent_relay ? RC_SEARCH_RELAY_RECOVER_US : RC_SEARCH_MARGINAL_US;
  return parent_usable_at && (now < parent_usable_at || now - parent_usable_at < grace);
}
#include "rc_ht1_proximity.inc"
static void parent_wait(unsigned stage) {
  if (stage > parent_admission) {
    parent_admission = stage;
    parent_stage_at = mono_us();
    if (!parent_locked) {
      upstream_bad_since = mono_us();
      relay_fallback = false;
    }
  }
}
/* RC-only, within this MCU boot. Reconfiguration/recovery never rearms an
 * already completed first admission; the separate GM backend is untouched. */
static bool startup_admitted, startup_attempted;
static void startup_complete(void) {
  parent_wait(2);
  if (!startup_admitted) {
    /* Discovery/negotiation was not a delivery failure of this new scope. */
    upstream_bad_since = mono_us();
    relay_fallback = false;
    startup_admitted = true;
  }
}
static bool parent_source_wait(uint64_t tick) {
  return rc_admission_source_wait(startup_admitted&&parent_locked&&
      timing.accepted&&parent_known&&parent_relay,
      parent_synced,timing.bound,timing.admission.now_tick,timing.context_until,
      parent_count0_at,tick);
}
static bool parent_receive_packet(const struct rc7_packet *packet,uint64_t rx,
                                  uint16_t event,uint8_t channel,uint64_t now) {
  const unsigned before=timing.head;
  const bool changed=parent_count0_at==UINT64_MAX;
  /* Only a newly admitted packet can replace the last source observation. */
  bool accepted=rc7_receive(&receiver,packet,rx,event,channel,now);
#if defined(R2_LORA) && !defined(R2_PC_PROFILE)
  if(timing.head!=before)last_display_rx=rx;
#endif
  if (!changed && timing.head != before &&
      (packet->count || parent_relay || parent_count0_at || !rc5_gm_rollover(&timing, &packet->origin)))
    parent_count0_at = packet->count ? 0 : rx;
  return accepted;
}
static struct candidate *candidate_find(uint64_t id, bool relay) {
  for (unsigned i = 0; i < 8; ++i)
    if (candidates[i].id == id && candidates[i].relay == relay)
      return &candidates[i];
  return NULL;
}
static void candidate_defer(uint64_t id, uint64_t now) {
  /* Selection or refusal finishes this search. A later recovery must collect
   * its own neighborhood rather than reuse startup's elapsed scan timer. */
  candidate_since = 0;
  parent_search = (struct rc_search){0};
  for (unsigned i = 0; i < 8; i++)
    if (candidates[i].id == id && (!parent_known || candidates[i].relay == parent_relay)) {
      candidates[i].fresh = false;
      candidates[i].cooldown = (uint32_t)(now/1000) + 5000;
      candidates[i].cooling = true;
    }
}
/* An authenticated JOIN from a follower proves this locator cannot currently
 * supply direct root timing. Do not spend a full clock-acquisition trial on
 * it or immediately retry the same strong G1 hint. This is advisory only;
 * its bounded cooldown allows a later legitimate promotion to be retried. */
static void candidate_nonroot(uint64_t id,uint64_t now){
 if(!parent_known||parent_relay||id!=routes.node[parent_index].id)return;
 parent_ineligible=true;
 struct candidate *c=candidate_find(id,false);
 if(c){
  c->fresh=false;c->cooldown=(uint32_t)(now/1000)+60000;c->cooling=true;
 }
}
static void candidate_seen(const bt_addr_le_t *address, uint64_t id, bool relay,
                           bool publishing, unsigned depth, int8_t rssi, uint64_t now) {
#if defined(R2_PC_PROFILE) && defined(R2_PC_AUTO_PARENT)
  if(relay)return; /* Automatic PC remains a direct-GM leaf experiment. */
#endif
  if (!id || id == self_identity || rssi > 0 || rssi < -127)
    return;
  if (forced_parent && id != forced_parent)
    return;
#if defined(R2_RC_DYNAMIC_FIXTURE)
  extern bool r2_rc7_fixture_candidate(uint64_t, uint64_t);
  if (!r2_rc7_fixture_candidate(self_identity, id))
    return;
  extern int8_t r2_rc7_fixture_rssi(uint64_t, uint64_t, int8_t);
  rssi = r2_rc7_fixture_rssi(self_identity, id, rssi);
#endif
  struct candidate *c = candidate_find(id, relay);
  /* Idle relays can show their rooted path before demand starts a train.
   * Two unrooted receivers must never recruit one another after GM loss. */
  if ((relay && !depth) || depth < parent_min_hop) {
    if(c)c->fresh=false;
    if (relay && parent_known && parent_relay && routes.node[parent_index].id == id)
      parent_ineligible = true;
    return;
  }
  if (!c) {
    c = &candidates[0];
    for (unsigned i = 0; i < 8; i++) {
      if (!candidates[i].id) {
        c = &candidates[i];
        break;
      }
      if (candidates[i].seen < c->seen)
        c = &candidates[i];
    }
    *c = (struct candidate){.id = id, .rssi = -127};
  }
  if (c->serving && bt_addr_le_cmp(&c->address, address))
    c->serving = false;
  if(c->cooling&&(now<c->seen||now-c->seen>=RC_SEARCH_LOCATOR_US||
      (int32_t)((uint32_t)(now/1000)-c->cooldown)>=0))c->cooling=false;
  c->rssi = c->seen && now >= c->seen && now - c->seen < RC_SEARCH_LOCATOR_US
                ? (3 * c->rssi + rssi) / 4 : rssi;
  c->seen = now;
  c->fresh = true;
  c->relay = relay;
  c->publishing = publishing;
  c->depth = depth;
  c->address = *address;
  if (!candidate_since &&
      (!parent_known || relay_fallback || forced_parent || exclude_direct))
    candidate_since = now;
}
static void delivery_tick(uint64_t now, uint64_t tick) {
  struct rc5_stamp stamp = {0};
  const bool captured = parent_known && parent_synced && fit.valid &&
      rc5_clock_capture(&local_clock, &timing, tick, &stamp);
  const bool tracking = captured && stamp.pll_tracking && stamp.ns < current_origin.expires;
  upstream_usable = tracking && stamp.state == RC5_LOCKED;
#ifdef R2_RC_AGE_SHADOW
  uint32_t live_limit = rc5_lock_limit(&timing);
  for (unsigned i = 0; i < RC_TRIAL_COUNT; ++i) {
    if (!stream_sample.known)
      age_trial[i].window = (struct rc_stream_sample){0};
    struct r2_link_quality copy = delivery;
    rc_stream_observe(NULL, &age_trial[i].window, &copy,
        parent_known ? routes.node[parent_index].id : 0, parent_relay,
        tracking && stamp.age_us < rc_control_limit(i, live_limit), parent_synced, now);
  }
#endif
#ifdef R2_PC_PROFILE
  /* This worker alone reads upstream_usable. Parent-health accounting uses
   * fresh authenticated ingress while PC deliberately suppresses training.
   * Restore the real map flag before returning; no output gate uses this
   * temporary value and normal map/source/authentication expiry is unchanged. */
  const bool map_usable=upstream_usable;
  upstream_usable=pc_ingress_live(parent_known,parent_synced,&timing,tick);
#endif
#if defined(R2_HT1) && defined(R2_RC_PROFILE)
  const bool deep = parent_relay && rc5_lock_limit(&timing) == RC_HT1_RC3_LOCK_US;
  if (stream_sample.deep != deep) {
    stream_sample.deep = deep;
    stream_sample.tracking = false;
    stream_sample.earlier_count = 0;
  }
#endif
  rc_stream_observe(&stream_history, &stream_sample, &delivery,
      parent_known ? routes.node[parent_index].id : 0, parent_relay,
      upstream_usable, parent_synced, now);
#ifdef R2_RC_AGE_SHADOW
  bool permitted = tracking && !parent_count0_at && !holdover_expired && timing.bound &&
      tick < timing.context_until && discipline_at && tick >= discipline_at &&
      tick - discipline_at < local_clock.hold_ticks;
  for (unsigned i = 0; i < RC_TRIAL_COUNT; ++i)
    rc_age_sample(&age_trial[i], &stream_sample, now, permitted,
                  captured ? stamp.age_us : UINT32_MAX, live_limit, rc_control_limit(i, live_limit));
#endif
  bool acquiring = parent_acquiring(now);
  if (upstream_usable)
    parent_usable_at = now;
  const bool has_timed = parent_locked || (parent_relay && parent_usable_at);
  /* A single lock report cannot complete the trial or erase a failed source.
   * Require the same full usable-time window used for sustained recovery. */
  const bool settled = rc_stream_settled(&stream_sample);
  /* Preserve the current projection across short follow-up gaps. A
   * withdrawal, broken track or failed window requires strict re-entry.
   * Neither receiving an empty packet nor polling advances map age. */
  timing.continuity = false;
  if (upstream_usable && settled) {
    /* Successful capture already requires a bound clock. */
    timing.continuity = !parent_count0_at && tick < timing.context_until;
    parent_locked = true;
    if (!rc_stream_blocked(&stream_history, routes.node[parent_index].id, parent_relay, now))
      parent_failed = false;
  }
  bool unhealthy = !upstream_usable || stream_sample.unstable ||
      (RC_SEARCH_MOBILE_RECOVERY && parent_locked && upstream_bad_since && !settled);
  if (unhealthy) {
    if (!upstream_bad_since || now < upstream_bad_since)
      upstream_bad_since = now;
  } else
    upstream_bad_since = 0;
  /* Keep a settled relay through a bounded recovery interval. An unstable
   * window keeps this deadline running even if individual lock reports flicker.
   * Retention never grants time: expired maps still withdraw output at once. */
  uint64_t loss = parent_relay ? RC_STREAM_RELAY_LOSS_US : RC_STREAM_LOSS_US;
  relay_fallback = parent_ineligible || (!acquiring &&
      (!has_timed || (unhealthy && now >= upstream_bad_since &&
                         now - upstream_bad_since >= loss)));
#ifdef R2_PC_PROFILE
  upstream_usable=map_usable;
#endif
}
static bool parent_loss_due(uint64_t now, uint64_t tick) {
  if (!parent_known) return false;
  if (parent_ineligible) return true;
  if (upstream_usable) return false;
#ifdef R2_RC_PROFILE
  /* A silent, unadmitted locator cannot own the admission budget after a
   * complete new search. PENDING and established links retain their grace. */
  if (parent_relay && !parent_admission && !timing.bound && !forced_parent &&
      !exclude_direct && parent_search.owned >= RC_SEARCH_COLLECT_US) {
    const struct candidate *c = candidate_find(routes.node[parent_index].id, true);
    if (!c || now < c->seen || now - c->seen >= RC_RELAY_HINT_US) return true;
  }
#endif
  /* Stay synchronized to an admitted direct GM through brief correction
   * gaps, even after its acquisition trial expires. This allows another
   * correction or a better parent to arrive without extending any map. */
  if (!parent_relay && parent_synced && timing.bound &&
      tick < timing.context_until && discipline_at && tick >= discipline_at &&
      tick - discipline_at < 2 * R2_CAPTURE_HZ)
    return false;
  if (parent_relay && parent_usable_at)
    return !parent_recently_usable(now) &&
        (relay_fallback || (!parent_synced && now - parent_usable_at >= RC_STREAM_RELAY_OUTAGE_US));
  return relay_fallback || (parent_locked && !parent_synced && upstream_bad_since &&
      now >= upstream_bad_since && now - upstream_bad_since >= RC_STREAM_OUTAGE_US);
}
static bool parent_mobile_search(uint64_t now);
static bool parent_mobile_handoff(uint64_t now, bool searching);
static int parent_mobile_score_floor(uint64_t now);
static void parent_failure_record(uint64_t now, unsigned reason) {
  if (parent_failed)
    return;
  uint64_t id = routes.node[parent_index].id;
#ifdef R2_RC_PROFILE
  if (parent_relay)
    rc_stream_record_failure(&stream_history, id, true, now, parent_usable_at ? 5u : 20u);
  else
#endif
  if (!parent_relay && (parent_admission >= 2 || parent_locked))
    rc_stream_gm_recovery_failed(&stream_history, id, now);
  else if (parent_admission >= 2 || parent_locked)
    rc_stream_failed(&stream_history, id, parent_relay, now);
  else
    rc_stream_admission_failed(&stream_history, id, parent_relay, now);
  parent_failed = true;
  r2_timing_event(R2_TIMING_RC_RETRY, -ETIMEDOUT, id, reason, parent_admission,
                  (uint32_t)((now - parent_selected_at) / 1000));
}
static bool parent_failover_start(void){
 return !forced_parent&&!exclude_direct&&parent_known&&!parent_relay&&routes.node[parent_index].id==gm_failover.id&&
   rc_gm_expedited(&gm_failover,(uint32_t)(mono_us()/1000));
}
static struct candidate *parent_failover_candidate(uint64_t now);
static bool parent_failover_waiting(void){return parent_failover_candidate(mono_us())!=NULL;}
static void parent_failover_attempt(bool extra){
 if(parent_known&&!parent_relay&&routes.node[parent_index].id==gm_failover.id&&
    rc_gm_hint_fresh(&gm_failover,(uint32_t)(mono_us()/1000))&&(gm_failover.flags&RC_GM_SELECTED)){
   rc_gm_attempted(&gm_failover,(uint32_t)(mono_us()/1000),extra);
   r2_timing_event(R2_TIMING_GM_CONTROL,extra,gm_failover.id,20,gm_failover.epoch,gm_failover.sequence);
 }
}
static void cleanup_progress(void) {
  k_mutex_lock(&state_lock,K_FOREVER);
  if(status.closing)status.at=mono_us();
  k_mutex_unlock(&state_lock);
}
/* The included transport owns a separate source-coordinate range. */
#undef RC_CHECK_BASE
#undef RC_CHECK_LINE_MAX
#define RC_CHECK_BASE R2_RC_CHECK_TRANSPORT_BASE
#define RC_CHECK_LINE_MAX (R2_RC_CHECK_SITE_MAX-R2_RC_CHECK_TRANSPORT_BASE)
#include "rc_dynamic_transport.inc"
#undef RC_CHECK_BASE
#undef RC_CHECK_LINE_MAX
#define RC_CHECK_BASE 0u
#define RC_CHECK_LINE_MAX 2559u
/* Caller has drained the previous sync/publication and owns no transient ACL.
 * No phase/acquisition latch from that parent may inhibit the next admission. */
static void parent_handoff_reset(void) {
#ifdef R2_TZ_WIRE
  coarse_tz=(struct r2_tz_lease){0};coarse_tz_sequence=0;
#endif
  parent_count0_at=0;
  parent_usable_at=0;
  parent_ineligible=false;
#if defined(R2_LORA) && !defined(R2_PC_PROFILE)
  last_display_rx=0;
#endif
  sync_retry_at = 0;
  lt_acquiring = false;
  lt_quiesce(false);
  lt_renew_at = lt_budget_until = lt_attempt_ready = lt_next = 0;
  lt_attempts = 0;
  gm_context = (struct rc5_gm_context){0};
  receiver = (struct rc7_receiver){0};
  delivery = (struct r2_link_quality){0};
  reset_local_fit(RC_FIELD_HOLD_TICKS);
  upstream_path = publication_path = (struct rc7_path){0};
  rc_transport_hold_clear(&downstream_hold);
  current_origin = (struct rc5_origin){0};
  memset(current_proof, 0, sizeof current_proof);
  sent_count = 0;
  discipline_at = phase_rx = requested = restart_at = start_delay = 0;
  phase_step_at = 0;
  phase_retry = (struct rc_phase_retry){0};
  phase_log_at = 0;
  upstream_retry_at = 0;
  phase_admitted = start_prepared = awaiting_first_tx = holdover_expired = false;
  fit_rms = RC5_UNKNOWN;
  fit_rms_valid = false;
  rebind_parent_boot = rebind_root_boot = fit_parent_boot = fit_root_boot = 0;
  rebind_root_epoch = rebind_capture_epoch = fit_parent_epoch = fit_root_epoch = 0;
  r2_shadow_normal_withdraw();
#ifdef R2_USB_SOURCE_STREAM
  r2_usb_source_withdraw();
#endif
}
/* Same-parent renewal keeps an established RX sync and all authentication
 * fences. Only the drained local publisher's phase pause is released. A failed
 * decode is never source authority; elapsed corrected-time loss is sufficient
 * reason to request a fresh authenticated challenge, at most once per10s. */
static void parent_rebind_request(uint64_t tick) {
  if(parent_count0_at!=UINT64_MAX)parent_count0_at=0;
  if (!parent_known || creating || lt_conn || tick < upstream_retry_at)
    return;
  /* Control retry alone cannot cancel publication/PA or discard fit. The
   * existing downstream quality gate independently withdraws expired time. */
  lt_acquiring = false;
  lt_quiesce(false);
  lt_renew_at = lt_budget_until = lt_attempt_ready = lt_next = 0;
  lt_attempts = 0;
  upstream_retry_at = tick + UINT64_C(160000000);
  ++upstream_recoveries;
}
static void parent_scope_observed(const struct rc7_control *c,const uint8_t digest[16],uint64_t tick) {
  if(parent_known&&parent_relay&&timing.bound&&
      c->sender==routes.node[parent_index].id&&!rc7_path_empty(&c->path)&&
      !rc7_locator_matches(c,digest,&upstream_path,&group)){
    parent_count0_at=UINT64_MAX; /* Survive cooldown/ACL and old-path RX. */
    parent_rebind_request(tick);
  }
}
static bool upstream_admitted(uint64_t tick) {
  return parent_relay ? timing.bound && tick < timing.context_until
      : gm_context.authenticated &&
          (tick / 16 < gm_context.time.until ||
           (parent_known && rc5_gm_reacquire(&gm_context, &timing,
               routes.node[parent_index].id, tick)));
}
static bool cold_gm_listen(uint64_t tick);
static void parent_recovery_poll(uint64_t tick) {
#ifdef R2_PC_PROFILE
  if(pc_ingress_live(parent_known,parent_synced,&timing,tick))return;
#endif
  const bool changed = parent_count0_at == UINT64_MAX;
  if (!parent_known || parent_admission < 2 || (upstream_usable && !changed))
    return;
  /* A continuing loss is the same recovery, not a fresh reason to erase its
   * jitter, failed batch or prepared start. Otherwise this 10s poll overrides
   * 20..40s backoff and the rolling budget forces phase-aligned retries.
   * Retry a deferred path change even if the old stream still delivers. */
  if(lt_attempts||lt_budget_until||lt_attempt_ready)return;
  if(parent_source_wait(tick))return;
  /* Missing PA establishment is not evidence that the authenticated binding
   * failed. Let the selected train retry without interleaved GATT renewals.
   * An expired binding or an established stream with stalled corrections does
   * need a new challenge, as does a pending authenticated path change. */
  if (changed || !upstream_admitted(tick) ||
      (parent_synced && tick >= last_context_progress &&
       tick - last_context_progress >= UINT64_C(32000000)))
    parent_rebind_request(tick);
}
#if defined(CONFIG_ARM) && defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("no-guess-branch-probability")))
#endif
static struct candidate *__attribute__((noinline)) candidate_choose(uint64_t now) {
  bool diagnostic = forced_parent || exclude_direct;
  bool startup = !startup_admitted && !startup_attempted && !diagnostic;
  bool mobile = parent_mobile_handoff(now, !relay_fallback && parent_mobile_search(now));
  if (!candidate_since || now < candidate_since ||
      (diagnostic ? now-candidate_since<40000
                  : !rc_search_ready(&parent_search,candidate_since,now)))
    return NULL;
  /* Protect the selected parent during admission and acquisition. */
  if (parent_known && !relay_fallback && !diagnostic && !mobile)
    return NULL;
  /* A refused path clears parent_known but preserves recovery ranking. */
  bool recovery = startup_attempted && !parent_known;
  bool seek = diagnostic || relay_fallback || startup || recovery || mobile;
  /* Normal HOT/follower participants also emit G1. Their authenticated
   * non-root refusal disqualifies that locator, not the singular actual GM.
   * Try another fresh direct locator before a relay in this specific case. */
  bool rejected_nonroot = parent_known && parent_ineligible && !parent_relay;
  bool prefer_relay = seek && !startup && !rejected_nonroot;
  struct candidate *best = NULL;
  int best_score = INT32_MIN, best_rank = -1;
  const bool marginal = mobile && (upstream_usable || parent_recently_usable(now));
  const int score_floor = marginal ? parent_mobile_score_floor(now) : INT32_MIN;
  for (unsigned i = 0; i < 8; i++) {
    struct candidate *c = &candidates[i];
    /* Collection measures scan exposure. It cannot renew a vanished relay. */
    if (!c->id || now < c->seen ||
        now - c->seen >= (diagnostic ? 200000 : c->relay ? RC_RELAY_HINT_US : RC_SEARCH_LOCATOR_US) ||
        (c->cooling&&(int32_t)((uint32_t)(now/1000)-c->cooldown)<0) || !c->fresh ||
        (!diagnostic && rc_stream_blocked(&stream_history, c->id, c->relay, now)) ||
        (c->relay && parent_known && !parent_relay && !diagnostic &&
         parent_recently_usable(now) && now-c->seen >= UINT64_C(1000000)) ||
        (mobile && (!c->relay || (marginal && parent_relay && parent_usable_at && !c->publishing))) ||
        ((exclude_direct || parent_min_hop) && !c->relay) ||
        (forced_parent && c->id != forced_parent) ||
        (parent_known && !diagnostic &&
         c->id == routes.node[parent_index].id && c->relay == parent_relay) ||
        (c->relay && !seek))
      continue;
    const bool strong_direct = !c->relay && c->rssi >= RC_GM_ROAM_MIN_RSSI_DBM;
    int rank = !prefer_relay ? strong_direct : c->relay ? 1
        : strong_direct && rc_stream_proven(&stream_history, c->id, false, now) ? 2 : 0;
    /* With a hop floor, a loud idle relay must not repeatedly displace one
     * already publishing. Recent usable timing breaks ties between active relays. */
    if (parent_min_hop && !diagnostic && !marginal && c->relay && c->publishing)
      ++rank;
    int score = rc_stream_score(&stream_history, c->id, c->relay, c->rssi, now);
    if (score < score_floor) continue;
    bool rc1_bonus = R2_RC1_PREFERRED && !diagnostic && c->relay && c->depth == 1;
#ifdef R2_RC_PROFILE
    if (rc1_bonus)
      score += 3;
#else
    rank = 2 * rank + rc1_bonus;
#endif
    if (c->relay && c->publishing)
      score += mobile ? 3 : 8;
    /* Healthy direct paths retain preference. Weak GMs compete on score. */
    if (!best || rank > best_rank ||
        (rank == best_rank && (score > best_score ||
          (score == best_score && c->id < best->id)))) {
      best = c;
      best_score = score;
      best_rank = rank;
    }
  }
  /* No eligible result ends an empty scan. The next locator starts a new
   * collection instead of immediately winning an already elapsed window. */
  if (!best && !diagnostic) {
    candidate_since = 0;
    parent_search = (struct rc_search){0};
  }
  return best;
}

/* Bluetooth callbacks only enqueue bounded data. PSK checks run on owner. */
struct discovery {
#ifdef RC_LOCAL_MESH
  uint64_t mesh;
  bool has_mesh;
#endif
  bt_addr_le_t address;
  uint8_t len;
#ifdef R2_TZ_WIRE
  rc_discovery_stamp received_us;
#endif
  int8_t rssi;
  bool connectable;
  union {
#ifdef R2_TZ_WIRE
    uint8_t data[GM7_TZ_MAX_AD_BYTES-2];
#else
    uint8_t data[RC_DYNAMIC_CAPABILITY_BYTES];
#endif
    /* Signed role data leaves room for local arrival time in the existing
     * fixed144B payload. This tail is host metadata, never wire content. */
    struct {uint8_t wire[R2_ROLE_AD_BYTES-2];
      uint8_t padding[RC_DYNAMIC_CAPABILITY_BYTES-R2_ROLE_AD_BYTES-2];
      uint32_t received_ms;} role;
  };
};
K_MSGQ_DEFINE(discovery_queue, sizeof(struct discovery), 4, 4);
static bool scan_data(struct bt_data *d, void *user) {
  struct discovery *p = user;
#ifdef RC_LOCAL_MESH
  if (d->type == BT_DATA_MANUFACTURER_DATA && d->data_len == 12 &&
      !memcmp(d->data,"\xff\xffM1",4)) {
    p->mesh = p->has_mesh ? 0 : r2_group_get(d->data+4,8);
    p->has_mesh = true;
    return true;
  }
  if (p->len) return true;
#endif
  if (d->type == BT_DATA_MANUFACTURER_DATA &&
      ((d->data_len == RC_DYNAMIC_CAPABILITY_BYTES && ht1_discovery_cap(d->data)) ||
       (d->data_len == 23 && ht1_discovery_g1(d->data)) ||
#ifdef R2_TZ_WIRE
       (d->data_len==GM7_TZ_MAX_AD_BYTES-2 && d->data[0]==255 && d->data[1]==255 &&
        !memcmp(d->data+2,"G7V4",4) && d->data[7]==GM7_ANNOUNCE) ||
#endif
       (d->data_len == R2_ROLE_AD_BYTES-2 && ht1_discovery_role(d->data)))) {
    p->len = d->data_len;
#ifdef R2_TZ_WIRE
    p->received_us=mono_us();
#endif
    memcpy(p->data, d->data, p->len);
    if(p->len==R2_ROLE_AD_BYTES-2)p->role.received_ms=k_uptime_get_32();
#ifdef RC_LOCAL_MESH
    if (p->len == RC_DYNAMIC_CAPABILITY_BYTES) return true;
#endif
    return false;
  }
  return true;
}
static void scan(const struct bt_le_scan_recv_info *i,
                 struct net_buf_simple *ad) {
#if defined(R2_SWITCHABLE_FIELD)
  if (!r2_switch_rc_active())
    return;
#endif
  struct discovery d = {.address = *i->addr,
                        .rssi = i->rssi,
                        .connectable = (i->adv_props & BT_GAP_ADV_PROP_CONNECTABLE) != 0};
  bt_data_parse(ad, scan_data, &d);
  if (d.len)
    (void)k_msgq_put(&discovery_queue, &d, K_NO_WAIT);
}
static struct bt_le_scan_cb scan_cb = {.recv = scan};
struct sync_event {
  struct bt_le_per_adv_sync *sync;
  bt_addr_le_t address;
  bool ended;
  uint8_t reason;
  uint32_t at_ms;
};
K_MSGQ_DEFINE(sync_queue, sizeof(struct sync_event), 4, 4);
static void ready(struct bt_le_per_adv_sync *s,
                  struct bt_le_per_adv_sync_synced_info *i) {
#if defined(R2_SWITCHABLE_FIELD)
  if (!r2_switch_rc_active())
    return;
#endif
  struct sync_event e = {.sync = s, .address = *i->addr};
  check(!k_msgq_put(&sync_queue, &e, K_NO_WAIT), "sync queue");
}
static void ended(struct bt_le_per_adv_sync *s,
                  const struct bt_le_per_adv_sync_term_info *i) {
#if defined(R2_SWITCHABLE_FIELD)
  if (!r2_switch_rc_active())
    return;
#endif
  struct sync_event e = {.sync = s, .ended = true, .reason = i->reason,
                         .at_ms = k_uptime_get_32()};
  check(!k_msgq_put(&sync_queue, &e, K_NO_WAIT), "sync end queue");
}
static struct bt_le_per_adv_sync_cb sync_cb = {.synced = ready, .term = ended};
static void sync_events(void) {
  struct sync_event e;
  while (!k_msgq_get(&sync_queue, &e, K_NO_WAIT)) {
    if (e.ended) {
      if (sync == e.sync) {
        if (sync_terms != UINT32_MAX)
          ++sync_terms;
        sync_term_reason = e.reason;
        sync_term_ms = e.at_ms;
        r2_timing_event(R2_TIMING_SYNC_TERM,e.reason,routes.node[parent_index].id,
                        parent_synced,sync_cancels,sync_terms);
        sync = NULL;
        sync_started = 0;
        creating = parent_synced = false;
      }
    } else if (creating && sync == e.sync && parent_known &&
               !bt_addr_le_cmp(&e.address, &parent)) {
      parent_synced = true;
#ifdef R2_RC_PROFILE
      /* Sync creation uses the acquisition scan. Restart at the lower
       * management duty cycle once the controller owns the periodic RX. */
      if (scanning) {
        check(!bt_le_scan_stop(), "scan stop");
        scanning = false;
      }
#endif
      if(parent_relay)parent_wait(3); /* First relay PA only; no renewal rearm. */
      r2_timing_event(R2_TIMING_SYNC_READY,0,routes.node[parent_index].id,sync_sid,
                     sync_started?(uint32_t)((mono_us()-sync_started)/1000):0,0);
      sync_started = 0;
      creating = false;
    }
  }
}
/* The pinned LL can finish establishing or losing PA before the host has
 * processed that event. EIO includes Unknown Advertising Identifier on
 * terminate; EINVAL can come from the host's changing state flags. All of
 * these still require exact host-object retirement within the same budget. */
static bool sync_close_raced(int rc) {
  return rc == -EACCES || rc == -EIO || rc == -EINVAL;
}
/* Pinned host suppresses a local pending-cancel term callback. Retain the
 * address/object until its public lookup disappears; never reuse that pool
 * object on a successful command ACK alone. The caller owns one absolute
 * deadline, including an establishment racing the cancellation. */
static bool sync_close_until(uint64_t until) {
  struct bt_le_per_adv_sync *object = sync;
  if (!object)
    return true;
  bool established = parent_synced;
  int rc = bt_le_per_adv_sync_delete(object);
  r2_timing_event(R2_TIMING_SYNC_CANCEL,rc,routes.node[parent_index].id,established,
                  sync_started?(uint32_t)((mono_us()-sync_started)/1000):0,0);
  if (sync_cancels < UINT32_MAX)
    ++sync_cancels;
  if (rc && !sync_close_raced(rc) &&
      bt_le_per_adv_sync_lookup_addr(&parent, sync_sid) == object) {
    sync_close_error = rc;
    check(false, "sync cancel command");
    return false;
  }
  while (bt_le_per_adv_sync_lookup_addr(&parent, sync_sid) == object) {
    sync_events();
    if (mono_us() >= until) {
      sync_close_error = -ETIMEDOUT;
      r2_timing_event(R2_TIMING_SYNC_CANCEL,-ETIMEDOUT,routes.node[parent_index].id,established,0,0);
      check(false, "sync cancel deadline");
      return false;
    }
    if (bt_le_per_adv_sync_lookup_addr(&parent, sync_sid) != object)
      break;
    if (!established && parent_synced) {
      established = true;
      rc = bt_le_per_adv_sync_delete(object);
      r2_timing_event(R2_TIMING_SYNC_CANCEL,rc,routes.node[parent_index].id,1,0,0);
      if (rc && !sync_close_raced(rc) &&
          bt_le_per_adv_sync_lookup_addr(&parent, sync_sid) == object) {
        sync_close_error = rc;
        check(false, "established sync cancel");
        return false;
      }
    } else
      k_sleep(K_MSEC(1));
  }
  sync_events(); /* Drain old queued callbacks before a pool object is reused. */
  sync = NULL;
  sync_started = 0;
  creating = parent_synced = false;
  if (mono_us() >= until) {
    sync_close_error = -ETIMEDOUT;
    return false;
  }
  return true;
}
static bool sync_acquisition_poll(void) {
  uint64_t now = mono_us();
  if (!creating || !sync_started || now < sync_started ||
      now - sync_started < UINT64_C(1500000))
    return true;
  /* Reserve the original final500ms for proven cancellation. A failed PA
   * acquisition does not invalidate admission or bring its renewal forward. */
  if (!sync_close_until(sync_started + UINT64_C(2000000))) {
    check(false, "cold sync drain");
    return false;
  }
  ++upstream_recoveries;
  return true;
}
static void sync_try_start(bool listen) {
  if (!node || !scanning || lt_conn || !listen || creating || sync)
    return;
  uint64_t at = mono_us();
  if (at < sync_retry_at)
    return;
  /* The admitted address and SID are enough for the controller to locate
   * SyncInfo. Waiting for a second host scan report delays PA acquisition
   * and floods the management queue with timing-only reports. */
  struct bt_le_per_adv_sync_param q = {
      .addr = parent, .sid = parent_relay ? RC_RELAY_SID : 12, .skip = 0, .timeout = 250};
#if defined(R2_RC_DYNAMIC_FIXTURE)
  extern uint8_t r2_rc7_fixture_sync_sid(uint64_t, uint8_t);
  q.sid = r2_rc7_fixture_sync_sid(self_identity, q.sid);
#endif
  int rc = bt_le_per_adv_sync_create(&q, &sync);
  static uint64_t sync_error_due;
  if (!rc || at >= sync_error_due) {
    r2_timing_event(R2_TIMING_SYNC_CREATE, rc, routes.node[parent_index].id,
                    q.sid, q.timeout, 0);
    sync_error_due = at + 1000000;
  }
  if (!rc) {
    sync_sid = q.sid;
    creating = true;
    sync_started = at;
  } else if (!sync && (rc == -EACCES || rc == -EBUSY || rc == -EAGAIN)) {
    /* Pinned host maps HCI Command Disallowed to EACCES and retires
     * the failed create. Retry only while upstream admission remains live. */
    sync_retry_at = at + 20000;
  } else {
    check(false, "sync create");
  }
}
/* A dead selection must retire even without an alternative locator. Keep the
 * old ownership until actual ACL/PA drain, then discard all timing authority.
 * Neither admission progress nor a candidate with the same ID may pin it.
 * Forced-parent/relay-only configuration and rolling starts survive. */
static bool parent_loss_poll(uint64_t now, uint64_t tick) {
  if (!parent_loss_due(now, tick))
    return false;
  lt_acquiring = false;
  lt_quiesce(true);
  if (lt_conn)
    return true; /* lt_poll retains the original close/callback deadline. */
  if (sync) {
    uint64_t until = mono_us() + 500000;
    if (creating && sync_started && sync_started + 2000000 < until)
      until = sync_started + 2000000;
    if (!sync_close_until(until)) {
      check(false, "lost parent sync drain");
      return true;
    }
  }
  bool was_running = running;
  if (!stop())
    return true;
  if (was_running) {
    if (train == UINT32_MAX) {
      check(false, "lost parent train exhausted");
      return true;
    }
    ++train;
  }
  now = mono_us();
  parent_failure_record(now, 5);
  candidate_defer(routes.node[parent_index].id, now);
  parent_handoff_reset();
  parent_known = parent_synced = creating = false;
  parent_failed = parent_locked = parent_relay = false;
  upstream_usable = relay_fallback = false;
  parent_selected_at = parent_stage_at = upstream_bad_since = 0;
  parent_admission = 0;
  stream_sample = (struct rc_stream_sample){0};
  slot_selected = false;
  return true;
}
static void gm_role_observed(const struct discovery *d,uint64_t now){
 if(d->len!=R2_ROLE_AD_BYTES-2||forced_parent||exclude_direct)return;
 uint8_t wire[R2_ROLE_AD_BYTES];wire[0]=R2_ROLE_AD_BYTES-1;wire[1]=0xff;
 memcpy(wire+2,d->data,R2_ROLE_AD_BYTES-2);struct r2_role_record r;
 if(r2_role_decode(&r,wire,sizeof wire,&group))return;
 struct candidate *c=candidate_find(r.sender,false);
 if(c&&!bt_addr_le_cmp(&c->address,&d->address)&&now-c->seen<2000000){
   bool current=parent_known&&!parent_relay&&routes.node[parent_index].id==r.root&&
     gm_context.authenticated&&gm_context.source.root_boot==r.root_boot&&gm_context.source.source_epoch==r.source_epoch;
   bool retry=parent_known&&parent_relay&&
     !rc_stream_blocked(&stream_history,r.root,false,now);
   bool same_endpoint=c->serving;
   if(rc_gm_hint_observe(&gm_failover,r.root,r.root_boot,r.source_epoch,r.sequence,
       d->role.received_ms,(uint32_t)(now/1000),r.valid_us,current,retry)){
     if(!same_endpoint){
       gm_failover.observed_ms=0;
       c->serving=true;
       if(gm_failover.flags&RC_GM_PENDING)
         r2_timing_event(R2_TIMING_GM_CONTROL,0,r.root,19,r.source_epoch,r.sequence);
     }
   }
 }
}
#ifdef R2_TZ_WIRE
static void gm_tz_observed(const struct discovery *input,uint64_t tick,uint64_t now){
  const struct discovery *d=input;
  uint64_t received=discovery_received(now,d->received_us);
    if(d->len==GM7_TZ_MAX_AD_BYTES-2 && parent_known && !parent_relay &&
       gm_context.authenticated && !bt_addr_le_cmp(&d->address,&parent)){
      struct gm7_packet p;
      /* Manufacturer framing was checked by ingress; decode/MAC runs here,
       * on the owner, with original receipt age and the admitted root scope. */
      if(!gm7_decode(&p,d->data+2,d->len-2,&group) && p.kind==GM7_ANNOUNCE){
        const struct gm7_control *c=&p.body.control;
        if(c->sender==routes.node[parent_index].id && c->sender==c->active &&
           c->boot==c->active_boot && c->boot==gm_context.source.root_boot &&
           c->timing_epoch==gm_context.source.source_epoch &&
           c->sequence>coarse_tz_sequence && received<=now &&
           now-received<3*R2_TZ_GM_PERIOD_US &&
           tick>=gm_context.at_tick){
          uint64_t elapsed=(tick-gm_context.at_tick)/16;
          uint64_t utc=gm_context.time.utc_us;
          if(utc<=UINT64_MAX-elapsed){
            utc+=elapsed;
            uint64_t age=utc>=c->sent_utc_us?utc-c->sent_utc_us:c->sent_utc_us-utc;
            if(age<3*R2_TZ_GM_PERIOD_US &&
               r2_tz_observe(&coarse_tz,c->tz,received,now,R2_TZ_GM_PERIOD_US))
              coarse_tz_sequence=c->sequence;
          }
        }
      }
    }
}
static void relay_tz_observed(const struct rc7_control *packet,const uint8_t digest[16],const struct discovery *input,uint64_t now){
 const struct rc7_control *c=packet;const struct discovery *d=input;
 if(parent_known && parent_relay && c->sender==routes.node[parent_index].id &&
    !bt_addr_le_cmp(&d->address,&parent) && rc7_locator_matches(c,digest,&upstream_path,&group) &&
    (c->next_challenge>coarse_tz_sequence ||
     (c->next_challenge==coarse_tz_sequence && c->tz.id==coarse_tz.value.id &&
      c->tz.offset_min==coarse_tz.value.offset_min)) &&
    r2_tz_observe(&coarse_tz,c->tz,discovery_received(now,d->received_us),now,R2_TZ_RC_PERIOD_US))
   coarse_tz_sequence=c->next_challenge;
}
#endif
#ifdef RC_LOCAL_MESH
/* Set only between configure and run, after full owner drain. */
void r2_dynamic_mesh_begin(void) {
  rc_mesh_offer(&mesh_trial,group.id,group.id,mono_us(),
                RC_SEARCH_LIMIT_US+RC_STREAM_TRIAL_US+30000000);
}
uint64_t r2_dynamic_mesh_request(void) {
  k_mutex_lock(&state_lock,K_FOREVER);
  uint64_t next=mesh_trial.request;
  k_mutex_unlock(&state_lock);
  return next;
}
static void mesh_seen(uint64_t id, uint64_t now) {
  if (!id || now < mesh_trial.until) return;
  k_mutex_lock(&state_lock,K_FOREVER);
  if (!status.follower_clock_valid)
    rc_mesh_offer(&mesh_trial,group.id,id,now,RC_SEARCH_LIMIT_US+RC_STREAM_TRIAL_US+30000000);
  k_mutex_unlock(&state_lock);
}
#endif
#if defined(R2_RC_PROFILE) && !defined(R2_HT1) && defined(__GNUC__) && !defined(__clang__)
/* Keep the T096 discovery dispatcher within its fixed application partition. */
__attribute__((optimize("no-guess-branch-probability")))
#endif
static void discover(uint64_t tick) {
  sync_events();
  struct discovery d;
  for (unsigned count=0;ht1_discovery_budget(count)&&!k_msgq_get(&discovery_queue,&d,K_NO_WAIT);++count) {
    uint64_t now = mono_us();
#ifdef RC_LOCAL_MESH
    if (!exclude_direct && d.len == 23 && now >= mesh_trial.until) {
      if (d.address.type != BT_ADDR_LE_RANDOM) continue;
      uint64_t id=rc_mesh_g1(&group,d.data,d.len,d.connectable,d.address.a.val,self_identity);
      if (!id) continue;
      mesh_seen(id,now);
    }
#endif
    gm_role_observed(&d,now);
#ifdef R2_TZ_WIRE
    gm_tz_observed(&d,tick,now);
#endif
    if (d.len == 23 && d.data[0] == 'G' && d.data[1] == '1' &&
        rc_admission_g1_direct(d.data[2],d.connectable) &&
        r2_group_get(d.data + 3, 8) == group.id &&
        r2_group_get(d.data + 11, 4) == group.epoch) {
      uint64_t id=r2_group_get(d.data+15,8);
      ht1_observe_peer(id,d.rssi,0,0);
      if(!exclude_direct)candidate_seen(&d.address,id,false,false,0,d.rssi,now);
    }
    if (d.len == RC_DYNAMIC_CAPABILITY_BYTES) {
      if (cap_received != UINT32_MAX)
        ++cap_received;
      struct rc7_control c;
      uint8_t digest[16] = {0};
#ifdef R2_TZ_WIRE
#ifdef RC_LOCAL_MESH
      if (!d.has_mesh && !mesh_trial.until) continue;
      if (d.has_mesh && d.mesh != group.id) {
        if (d.mesh && d.connectable && now >= mesh_trial.until) {
          struct r2_group_config trial=group;
          trial.id=d.mesh;
          if (!rc7_locator_decode_tz(&c,digest,d.data,d.len,&trial) &&
              c.type==RC7_CAPABILITY && c.sender!=self_identity &&
              c.path.node[0].id!=self_identity)
            mesh_seen(d.mesh,now);
        }
        continue;
      }
#endif
      const int decoded = rc7_locator_decode_tz(&c, digest, d.data, d.len, &group);
#else
      const int decoded = rc7_capability_decode(&c, d.data, d.len, &group);
#endif
      if (!decoded && c.type == RC7_CAPABILITY) {
#ifdef RC_LOCAL_MESH
        if (c.sender!=self_identity && c.path.node[0].id!=self_identity) mesh_seen(group.id,now);
#endif
        ht1_observe_peer(c.sender,d.rssi,c.path.depth,R2_HT1_PEER_RELAY|(c.publishing?R2_HT1_PEER_PUBLISHING:0));
        const bool deep = c.path.depth > RC7_LEGACY_DEPTH;
#ifdef R2_TZ_WIRE
        relay_tz_observed(&c,digest,&d,now);
#endif
        if (cap_authenticated != UINT32_MAX)
          ++cap_authenticated;
        if (c.publishing && c.sender != self_identity)
          rc_slots_seen(&slot_state, c.path.node[c.path.depth].slot, d.rssi,
                        now);
        /* A legacy request may inspect a real same-root contender. Stable
         * identity order makes only the higher identity yield; weak/foreign
         * observations remain occupancy hints and cannot move a live train. */
        if (!deep && !slot_state.cyclic && c.publishing && c.sender < self_identity &&
            c.path.node[c.path.depth].slot == slot_state.old_slot &&
            d.rssi != 127 && d.rssi >= RC_SLOT_CONFLICT_RSSI &&
            c.path.source_epoch == upstream_path.source_epoch &&
            c.path.node[0].id == upstream_path.node[0].id &&
            c.path.node[0].boot == upstream_path.node[0].boot &&
            c.path.node[0].train == upstream_path.node[0].train &&
            c.path.node[0].epoch == upstream_path.node[0].epoch)
          rc_slots_contender(&slot_state, c.sender, now);
        if (deep ? c.sender != self_identity && c.path.node[0].id != self_identity
                 : parent_path_usable(&c.path)) {
          if (cap_usable != UINT32_MAX)
            ++cap_usable;
          candidate_seen(&d.address, c.sender, true, c.publishing, c.path.depth,
                         d.rssi, now);
          /* This capability is authenticated independently of the old timing
           * path. Changed-path RC7 packets cannot pass the old path MAC merely
           * to reach the later capture-based scope-change detector. */
          parent_scope_observed(&c,digest,tick);
        } else {
          /* An authenticated loop also fences the selected map during drain. */
          if (parent_known && parent_relay && routes.node[parent_index].id == c.sender)
            parent_count0_at = UINT64_MAX;
          candidate_seen(&d.address, c.sender, true, false, 0, d.rssi, now);
        }
      }
    }
  }
  /* Capture draining can install a newer map than the loop-start sample. */
  struct r2_capture current;
  if (r2_capture_now(&current) && current.epoch == capture_epoch)
    tick = current.tick;
  uint64_t now = mono_us();
  delivery_tick(now, tick);
  if (parent_loss_poll(now, tick))
    return;
  uint64_t choose_at=mono_us();
  struct candidate *direct=parent_failover_candidate(choose_at);
  bool urgent=direct&&!upstream_usable&&
      (!parent_locked||!parent_synced||relay_fallback);
  if(urgent&&lt_conn){lt_quiesce(true);return;}
  if(urgent&&creating){
    uint64_t until=mono_us()+500000;
    if(sync_started&&sync_started+2000000<until)until=sync_started+2000000;
    if(!sync_close_until(until)){check(false,"failover sync drain");return;}
    choose_at=mono_us();
    direct=parent_failover_candidate(choose_at);
  }
  bool expired = timing.bound && tick >= last_context_progress &&
                 tick - last_context_progress >= 32000000;
  /* An opportunistic handoff still needs an ordinary start slot. Never give
   * up the current parent just to wait out the control budget on another. */
  bool mobile_search = !relay_fallback && parent_mobile_search(choose_at);
  bool mobile = !direct && parent_mobile_handoff(choose_at, mobile_search) &&
      (!startup_admitted || rc_admission_start_allowed(lt_start_history, tick));
  if (!lt_conn && !creating &&
      (direct || !parent_known ||
       relay_fallback || mobile ||
       (!mobile_search && !parent_synced && (!timing.bound || expired)))) {
    struct candidate *c = direct ? direct : candidate_choose(choose_at);
    if (c && (direct || !parent_known || c->id != routes.node[parent_index].id ||
              (c->relay != parent_relay && (!timing.bound || expired)))) {
      if (sync) {
        if (!sync_close_until(mono_us() + 500000)) {
          check(false, "selected parent sync drain");
          return;
        }
      }
      bool was_running = running;
      if (!stop())
        return;
      if (was_running) {
        if (train == UINT32_MAX) {
          check(false, "handoff train exhausted");
          return;
        }
        ++train;
      }
      if (parent_known && (relay_fallback || mobile) && !forced_parent && !exclude_direct)
        parent_failure_record(mono_us(), mobile ? 6 : 4);
      HT1_TIMING_ROAM_OBSERVE(routes.node[parent_index].id,c->id,upstream_usable);
      parent_handoff_reset();
      parent = c->address;
      parent_known = true;
      parent_synced = creating = false;
      upstream_bad_since = mono_us();
      parent_selected_at = parent_stage_at = upstream_bad_since;
      startup_attempted = true;
      upstream_usable = relay_fallback = false;
      parent_admission = 0;
      parent_failed = parent_locked = false;
      stream_sample = (struct rc_stream_sample){0};
      slot_selected = false;
      node = 1;
      parent_index = 0;
      routes = (struct rc5_routes){.count = 2,
                                   .node = {{.id = c->id, .transmitter = true},
                                            {.id = self_identity,
                                             .parent = 0,
                                             .slot = transmitter ? 1 : 255,
                                             .depth = transmitter ? 1 : 0,
                                             .transmitter = transmitter}}};
      parent_relay = c->relay;
      if(direct)gm_failover.flags|=RC_GM_SELECTED;
      r2_timing_event(R2_TIMING_PARENT,0,c->id,c->relay,(uint32_t)(int32_t)c->rssi,(uint32_t)(parent_search.owned/1000));
      candidate_defer(c->id, mono_us());
    }
  }
}
static bool publish(void) {
  struct r2_capture now;
  if (!r2_capture_now(&now) || !make_publication_path())
    return false;
  holdover_poll(now.tick);
  if (!current_origin.expires)
    return false;
  if (publication == UINT32_MAX) {
    check(false, "publication overflow");
    return false;
  }
  published = (struct rc7_packet){.origin = current_origin,
                                  .sender = self_identity,
                                  .depth = publication_path.depth,
                                  .slot = routes.node[node].slot,
                                  .boot = local_boot,
                                  .train = train,
                                  .publication = ++publication,
                                  .epoch = capture_epoch};
  memcpy(published.proof, current_proof, 16);
  bool permitted = pa_time_at(now.tick,0,false);
  for (unsigned i = 0; permitted && i < sent_count; i++)
    published.correction[published.count++] = sent[i];
  uint8_t ad[190];
  if (rc7_encode(ad, &published, &publication_path, &group)) {
    check(false, "RC7 encode");
    return false;
  }
  struct bt_data d = {
      .type = BT_DATA_MANUFACTURER_DATA, .data_len = 188, .data = ad + 2};
  if (bt_le_per_adv_set_data(pa, &d, 1)) {
    check(false, "PA data");
    return false;
  }
  struct r2_capture done;
  if (r2_capture_now(&done) && done.tick >= now.tick)
    publish_ticks = done.tick - now.tick;
  return true;
}
static bool prepare_start(void) {
  if (!start_prepared || published.train != train)
    start_prepared = pa && publish();
  return start_prepared;
}
#if defined(R2_RC_PROFILE) && !defined(R2_BLE_CHANNEL_MAP) && !defined(R2_GM7_SURVEY)
#include "rc_relay_channels.inc"
#endif
static void create(void) {
#if defined(R2_RC_PROFILE) && !defined(R2_BLE_CHANNEL_MAP) && !defined(R2_GM7_SURVEY)
  rc_relay_channels();
#endif
  struct bt_le_adv_param p = {.id = 0,
                              .sid = RC_RELAY_SID,
                              .options = BT_LE_ADV_OPT_EXT_ADV |
                                         BT_LE_ADV_OPT_USE_IDENTITY |
                                         BT_LE_ADV_OPT_NO_2M,
                              .interval_min = RC_DISCOVERY_ADV_INTERVAL,
                              .interval_max = RC_DISCOVERY_ADV_INTERVAL};
  struct bt_le_per_adv_param periodic = {.interval_min = RC_RELAY_PA_UNITS,
                                         .interval_max = RC_RELAY_PA_UNITS};
  int rc = bt_le_ext_adv_create(&p, NULL, &pa);
  if (rc) {
    check(false, "PA create");
    return;
  }
#ifdef R2_GM7_SURVEY
  /* The RC owner is serialized with GM mode and owns timing through
   * synchronous allocation. Never change an active train or host map. */
  r2_gm7_relay_begin(timing.parent_channels);
#endif
  rc = bt_le_per_adv_set_param(pa, &periodic);
#ifdef R2_GM7_SURVEY
  r2_gm7_relay_begin(NULL);
#endif
  check(!rc, "PA interval");
}
static bool start(uint64_t target) {
  struct r2_capture now;
  if (!pa || !r2_capture_now(&now) || !rc_phase_start_due(target, now.tick) ||
      !precision_synced_at(now.tick))
    return false;
  requested = now.tick;
  awaiting_first_tx = true;
  int rc = 0;
#if defined(R2_RC_DYNAMIC_FIXTURE)
  extern int r2_rc7_fixture_start_fault(unsigned, uint64_t, bool);
  rc = r2_rc7_fixture_start_fault(node, now.tick, slot_move_pending);
#endif
  if (!rc)
    rc = bt_le_per_adv_start(pa);
  if (rc) {
    if (slot_move_pending && (rc == -EAGAIN || rc == -EBUSY)) {
      slot_move_until = now.tick;
      return true;
    }
    check(false, "PA start");
    return true;
  }
  running = true;
  check(!bt_le_ext_adv_start(pa, BT_LE_EXT_ADV_START_DEFAULT),
        "extended start");
  (void)rc_transport_hold_update(&downstream_hold,now.tick,true,true,phase_rx);
  slot_hint_update();
  return true;
}
static void start_at_phase(uint64_t deadline) {
  struct r2_capture due;
  uint32_t wait_us;
  if (!r2_capture_now(&due))
    return;
  if (!rc5_field_start_wait(&restart_at, due.tick, &wait_us)) {
    check(false, "start tick overflow");
    return;
  }
  /* Leave the owner free to drain upstream captures until the short start
   * aperture. A missed wake preserves phase by advancing a whole frame. */
  if (wait_us > RC_PHASE_START_SPIN_US)
    return;
  if (wait_us)
    k_busy_wait(wait_us);
  if (atomic_get(&stop_requested) || atomic_get(&fault) ||
      (deadline && mono_us() >= deadline) || !start(restart_at))
    return;
  r2_timing_event(R2_TIMING_RC_PHASE, 3, phase_rx, train,
                  (uint32_t)requested, (uint32_t)start_delay);
  restart_at = 0;
  start_prepared = false;
}
static bool stop(void) {
  pa_recovery=(struct rc_pa_recovery){0};
#ifdef R2_RC_AGE_SHADOW
  recovery_fence();
#endif
  if (!running) {
    start_prepared = false;
    rc_transport_hold_clear(&downstream_hold);
    return true;
  }
  int extended = bt_le_ext_adv_stop(pa), periodic = bt_le_per_adv_stop(pa);
  bool closed = !extended && !periodic;
  check(closed, "PA owners stopped");
  if (closed) {
    running = false;
    rc_transport_hold_clear(&downstream_hold);
    start_prepared = false;
    slot_hint_update();
  }
  return closed;
}
static bool advertising_withdraw(uint64_t tick) {
  if(!running){rc_transport_hold_clear(&downstream_hold);return true;}
  struct r2_capture current;
  bool observed=r2_capture_now(&current);
  if(observed)tick=current.tick;
  const bool timing_live=observed && pa_time_at(tick,0,false);
  // Cleared parent/reference scope cannot retain its old train. Ordinary map,
  // source or authentication expiry leaves the reference for count0 transport
  // only; its time/READY/USB gates remain independently invalid.
  bool same_scope=parent_known&&timing.reference.valid&&current_origin.root&&
      current_origin.boot==timing.root_boot&&current_origin.epoch==timing.root_epoch;
  // Only a newly committed physical parent original ends a transport loss.
  // Re-evaluating the same map must leave the original drain deadline intact.
  if(observed&&same_scope&&rc_transport_hold_update(&downstream_hold,tick,true,timing_live,phase_rx)){
#ifdef R2_RC_AGE_SHADOW
    recovery_observe(current, timing_live);
#endif
    if(!timing_live){
      sent_count=0;
      /* During warm recovery the second fresh parent map leaves us waiting
       * for a physical TX strictly after its commit. Advancing the cutoff
       * on every poll can reject that TX before its capture is drained.
       * Any new gap resets fresh, and pa_time_at still validates both the
       * physical timestamp and current permission before reuse. */
      if(!observed||pa_recovery.active||pa_recovery.fresh<2)
        usable_tx_from=tick;
      if(published.count)publish();
    }
    return !atomic_get(&fault);
  }
  r2_timing_event(R2_TIMING_RC_PHASE,4,phase_rx,train,
                  holdover_expired,tick>=discipline_at?(uint32_t)((tick-discipline_at)/16):UINT32_MAX);
  if(!stop())return false;
  sent_count=0;
  phase_admitted=start_prepared=awaiting_first_tx=false;
  lt_acquiring=false;
  restart_at=0;
  if(train==UINT32_MAX){check(false,"unsynced train exhausted");return false;}
  ++train;
  return true;
}
static bool publication_demand_poll(uint64_t tick){
  if(!running||rc5_demand_live(&lt_demand,tick/16))return true;
  r2_timing_event(R2_TIMING_RC_PHASE,5,phase_rx,train,0,0);
  if(!stop())return false;
  sent_count=0;
  if(train==UINT32_MAX){check(false,"train exhausted");return false;}
  ++train;return true;
}
/* Report inherited-source permission separately from the local correction
 * hold. Unknown projection/capture never becomes inferred expiry or authority. */
static void delivery_source_poll(const struct r2_uc_clock *offered,uint64_t tick) {
  if(!offered->valid||tick>=offered->until_tick||holdover_expired){
    delivery_source_seen=delivery_source_lost=false;return;
  }
  uint64_t ns,elapsed;
  if(!rc5_map_project(&offered->map,tick,&ns,&elapsed))return;
  bool live=ns<offered->origin.expires;
  if(!live&&delivery_source_seen&&!delivery_source_lost){
    delivery_source_lost=true;delivery_snapshot(3,tick);
  }else if(live){
    if(delivery_source_lost)delivery_snapshot(4,tick);
    delivery_source_seen=true;delivery_source_lost=false;
  }
}
/* Continuous maps carry inherited age at the effective tick. Clip every
 * asynchronous reader even when the next owner poll is delayed. */
static uint64_t locked_until(const struct rc5_map *map) {
  uint32_t limit = rc5_lock_limit(&timing);
  uint32_t left = map->age_us < limit ? limit - map->age_us : 0;
  return rc_map_hold_until(map->effective, discipline_at, left * 16u, timing.context_until);
}
static struct r2_uc_clock clock_offer(uint64_t tick) {
  struct r2_uc_clock offered = {.origin = current_origin,
                                .capture_epoch = capture_epoch,
                                .depth = upstream_path.depth + 1};
  if (local_clock.count && discipline_at &&
      local_clock.root_boot==current_origin.boot &&
      local_clock.root_epoch==current_origin.epoch &&
      local_clock.parent_boot==timing.parent_boot &&
      local_clock.parent_epoch==timing.parent_epoch) {
    offered.estimate = true;
    offered.session_until = timing.bound ? timing.context_until : 0;
    offered.discipline_tick = discipline_at;
    offered.map = local_clock.map[(local_clock.head + 3) % 4];
    offered.until_tick = locked_until(&offered.map);
    offered.valid = tick < offered.until_tick && precision_synced_at(tick);
  }
  /* Path hashing is change-driven; routine polls only copy a small map. */
  static struct rc7_path previous;
  static uint8_t scope[16];
  if (!rc7_path_same(&previous, &upstream_path)) {
    previous = upstream_path;
    memset(scope, 0, sizeof scope);
    if (rc7_path_valid(&upstream_path))
      (void)rc7_path_mac(scope, &upstream_path, &group);
  }
  memcpy(offered.scope, scope, sizeof scope);
  return offered;
}
/* Publish only an owner snapshot from a fresh physical capture. Calls
 * during discipline commit and at loop end share the same expiry logic.
 * Keep the implementation after the line-numbered owner checks so that
 * target-specific diagnostics cannot shift or overflow their site IDs. */
static void usb_offer_now(void);

#ifdef R2_USB_SOURCE_STREAM
static void prepare_offer(struct r2_capture activation,const struct r2_uc_clock *previous);
#endif
/* Publish before observer work without backdating a permission or
 * extending a lease. The owner is the sole writer of this state. */
static void discipline_commit(uint64_t accepted_at) {
  /* Only the receiver's accepted original/follow-up association can
   * advance phase. Its admission, source freshness and replay fences
   * have already passed; use the original's physical RX, not the
   * follow-up arrival or a predicted parent TX. */
  phase_rx = timing.reference.rx;
  last_context_progress = timing.reference.completed_at;
  current_origin = timing.reference.origin;
  memcpy(current_proof, timing.reference.proof, sizeof current_proof);
  if (discipline_at && accepted_at >= discipline_at &&
      accepted_at - discipline_at > discipline_gap_max)
    discipline_gap_max = accepted_at - discipline_at;
  const bool recovered = holdover_expired;
  const uint64_t previous_discipline = discipline_at;
  if (recovered) {
    ++holdover_recoveries;
    sent_count = 0;
    usable_tx_from = accepted_at;
  }
  discipline_at = accepted_at;
  holdover_expired = false;
  /* The clock is committed. Publish its ORIGINAL bounded permission
   * before audit, snapshots, GATT/control work or owner sleep. USB
   * still chooses its actual publication lower bound, never a past
   * SOF. Delaying this until loop end created millisecond gaps even
   * when the next discipline completed before the previous map expired. */
  usb_offer_now();
  if (recovered) {
    r2_timing_event(R2_TIMING_HOLDOVER_RECOVER,0,routes.node[parent_index].id,
                    holdover_recoveries,(uint32_t)((accepted_at-previous_discipline)/16),0);
    delivery_snapshot(2,accepted_at);
  }
  delivery_discipline_tuple=delivery_packet_tuple;
  delivery_discipline_rx=rx;
  r2_radio_capture_stats(&delivery_capture_baseline);
#ifdef R2_TIMING_DIAGNOSTICS
  HT1_GAP_RESET(receiver);
#endif
}
static void captures(struct r2_capture now) {
  struct r2_radio_record r;
  while (r2_radio_capture_pop(&r)) {
    struct r2_capture physical;
    struct rc7_packet packet;
    if (!r.owner || r.length != RC5_BYTES ||
        !r2_capture_radio(r.raw, r.epoch, &physical)) {
      ++wire_rejected;
      if(!r.tx)HT1_GAP_NOTE(HT1_GAP_CAPTURE);
      continue;
    }
    bool decoded =
        !r.tx && !parent_relay
            ? gm_packet(&packet, r.ad, r.length, now.tick)
            : !rc7_decode(&packet, r.ad, r.length,
                          r.tx ? &publication_path : &upstream_path, &group);
    if (!decoded) {
      if (node && parent_index == 0 && !r.tx && !gm_context.authenticated)
        lt_renew_at = 0;
      ++wire_rejected;
      if(!r.tx)HT1_GAP_NOTE(HT1_GAP_DECODE);
      continue;
    }
#ifdef R2_TZ_WIRE
    if(!r.tx && parent_known && packet.sender==routes.node[parent_index].id)
      r2_tz_renew(&coarse_tz,mono_us(),parent_relay?R2_TZ_RC_PERIOD_US:R2_TZ_GM_PERIOD_US);
#endif
#if defined(R2_RC_DYNAMIC_FIXTURE)
    extern bool r2_rc7_fixture_receive(uint64_t, uint64_t);
    if (!r.tx && !r2_rc7_fixture_receive(self_identity, packet.sender))
      continue;
#endif
    if (r.reservation_us > reservation_max)
      reservation_max = r.reservation_us;
    if (r.prepare_us > prepare_max)
      prepare_max = r.prepare_us;
    if (r.receive_window_us > window_max)
      window_max = r.receive_window_us;
    if (r.tx) {
      /* A drained controller can still leave queued records from its old train.
       * They must never calibrate this start or enter its correction history.
       */
      if (packet.sender != self_identity || packet.boot != local_boot ||
          packet.train != train || packet.epoch != capture_epoch || !running ||
          physical.tick < requested) {
        ++stale_tx;
        continue;
      }
      ++tx;
      r2_ble_timing_lamps(true, packet.count != 0, mono_us());
      if (r2_radio_audit_selected(r.event)) {
        struct rc5_stamp st = {0};
        bool mapped =
            rc5_clock_capture(&local_clock, &timing, physical.tick, &st);
        struct r2_radio_audit_record q = {.kind = R2_AUDIT_TX,
                                          .peer_boot = packet.boot,
                                          .root_boot = packet.origin.boot,
                                          .epoch = r.epoch,
                                          .peer_epoch = packet.epoch,
                                          .root_epoch = packet.origin.epoch,
                                          .train = packet.train,
                                          .publication = packet.publication,
                                          .event = r.event,
                                          .channel = r.channel,
                                          .address_raw = r.address_raw,
                                          .raw = r.raw,
                                          .tick = physical.tick,
                                          .available = now.tick,
                                          .ns = mapped ? st.ns : 0,
                                          .generation =
                                              mapped ? st.generation : 0,
                                          .crc = r2_crc32(r.ad, r.length)};
        r2_radio_audit_put(&q);
      }
      if (awaiting_first_tx) {
        start_delay = physical.tick - requested;
        awaiting_first_tx = false;
      }
      if (node) {
        bool known = parent_radio_phase(physical.tick);
        int64_t clearance = RC_RELAY_SLOT_NS / 2 - (int64_t)r.reservation_us * 1000,
                error = slot_phase_error();
        if (clearance <= 0) {
          check(false, "reservation exceeds slot");
          return;
        }
        phase_admitted = known && error <= clearance && error >= -clearance;
        if (known && !phase_admitted) {
          r2_timing_event(R2_TIMING_RC_PHASE,1,phase_rx,train,
                          (uint32_t)(int32_t)error,(uint32_t)clearance);
          if (!stop())
            return;
          lt_acquiring = false;
          lt_quiesce(false);
          rc_phase_retry_failed(&phase_retry, physical.tick);
          sent_count = 0;
          if (train == UINT32_MAX) {
            check(false, "train exhausted");
            return;
          }
          ++train;
          ++restarts;
          uint64_t base = physical.tick - start_delay +
                          (uint64_t)((int64_t)RC_RELAY_PERIOD_TICKS + error * 2 / 125);
          while (base < now.tick + 32000)
            base += RC_RELAY_PERIOD_TICKS;
          restart_at = base;
          continue;
        } else {
          if (phase_admitted)
            rc_phase_retry_valid(&phase_retry, physical.tick);
          lt_acquiring = false;
          lt_quiesce(false);
        }
        int step=rc_phase_step(error,clearance,physical.tick,now.tick,
                               phase_step_at,phase_admitted && !holdover_expired &&
                               precision_synced());
        if(step){
          uint8_t handle;
          int rc=bt_hci_get_adv_handle(pa,&handle);
          if(!rc)rc=r2_precision_phase_step(handle,step);
          /* Count failed attempts too, so controller busy cannot create an
           * owner-rate retry storm. A failed nudge leaves the legal-slot test. */
          phase_step_at=physical.tick;
          if(!phase_log_at || rc!=phase_last_result ||
              physical.tick-phase_log_at>=UINT64_C(160000000)){
            phase_log_at=physical.tick;phase_last_result=rc;
            r2_timing_event(R2_TIMING_RC_PHASE,rc?rc:2,phase_rx,train,
                            (uint32_t)(int32_t)error,(uint32_t)clearance);
          }
        }
      }
      struct rc5_correction c = {0};
      bool usable = false;
      {
        struct rc5_stamp st;
        struct r2_capture check_at;
        usable = phase_admitted && r2_capture_now(&check_at) &&
                 check_at.epoch == capture_epoch && physical.tick <= check_at.tick &&
                 physical.tick >= usable_tx_from &&
                 rc5_clock_capture(&local_clock, &timing, physical.tick, &st) &&
                 st.state == RC5_LOCKED && st.pll_tracking && st.ns < packet.origin.expires &&
                 pa_time_at(check_at.tick,physical.tick,packet.count!=0);
        if (usable)
          c = (struct rc5_correction){.publication = packet.publication,
                                      .event = r.event,
                                      .channel = r.channel,
                                      .generation = st.generation,
                                      .age_us = st.age_us,
                                      .tx_ns = st.ns,
                                      .bound = st.bound};
      }
#ifdef R2_RC_AGE_SHADOW
      recovery_transmit(physical.tick, packet.count != 0, usable);
#endif
      if (!usable)
        sent_count = 0;
      else {
        if (sent_count)
          sent[1] = sent[0];
        sent[0] = c;
        if (sent_count < 2)
          ++sent_count;
      }
      if (running && publish() && sent_count == 1)
        slot_hint_update();
    } else if (parent_known && packet.sender == routes.node[parent_index].id) {
      if (parent_index && packet.slot != routes.node[parent_index].slot) {
        lt_renew_at = 0;
        HT1_GAP_NOTE(HT1_GAP_PARENT|HT1_GAP_SCOPE);
        continue;
      }
      if (timing.bound &&
          (packet.boot != timing.parent_boot ||
           packet.origin.boot != timing.root_boot ||
           packet.origin.epoch != timing.root_epoch ||
           packet.epoch != timing.parent_epoch ||
           packet.train != timing.parent_train) &&
          (packet.boot != rebind_parent_boot ||
           packet.origin.boot != rebind_root_boot ||
           packet.origin.epoch != rebind_root_epoch ||
           packet.epoch != rebind_capture_epoch ||
           packet.train != timing.parent_train)) {
        /* New authenticated scope prompts a challenge; held output stays local.
         */
        rebind_parent_boot = packet.boot;
        rebind_root_boot = packet.origin.boot;
        rebind_root_epoch = packet.origin.epoch;
        rebind_capture_epoch = packet.epoch;
        lt_renew_at = 0;
        HT1_GAP_NOTE(HT1_GAP_SCOPE);
      }
      ++rx;
      HT1_GAP_NOTE(HT1_GAP_PARENT|(packet.count?HT1_GAP_FOLLOWUP:0));
      delivery_packet_tuple=delivery_tuple(packet.publication,r.event,r.channel);
      delivery_packet_count=packet.count;
      delivery_origin_issued=packet.origin.issued;
      delivery_origin_expires=packet.origin.expires;
      for(unsigned i=0;i<2;i++)delivery_correction_tuple[i]=i<packet.count?
        delivery_tuple(packet.correction[i].publication,packet.correction[i].event,
                       packet.correction[i].channel):0;
      r2_ble_timing_lamps(false, packet.count != 0, mono_us());
      last_rx = physical.tick;
      struct r2_capture available;
      if (!r2_capture_now(&available)) {
        HT1_GAP_NOTE(HT1_GAP_CAPTURE);
        continue;
      }
      if (r2_radio_audit_selected(r.event)) {
        struct r2_radio_audit_record q = {.kind = R2_AUDIT_RX,
                                          .peer_boot = packet.boot,
                                          .root_boot = packet.origin.boot,
                                          .epoch = r.epoch,
                                          .peer_epoch = packet.epoch,
                                          .root_epoch = packet.origin.epoch,
                                          .train = packet.train,
                                          .publication = packet.publication,
                                          .event = r.event,
                                          .channel = r.channel,
                                          .address_raw = r.address_raw,
                                          .raw = r.raw,
                                          .tick = physical.tick,
                                          .available = available.tick,
                                          .crc = r2_crc32(r.ad, r.length)};
        r2_radio_audit_put(&q);
      }
      rc_delivery_packet(&packet,&r);
      if (parent_receive_packet(&packet,physical.tick,r.event,r.channel,
                                available.tick)) {
#ifdef R2_GM7_SURVEY
        memcpy(timing.parent_channels, r.chm, sizeof timing.parent_channels);
#endif
        if (fit_parent_boot != timing.parent_boot ||
            fit_root_boot != timing.root_boot ||
            fit_parent_epoch != timing.parent_epoch ||
            fit_root_epoch != timing.root_epoch) {
          hold_reset(1);
          memset(&fit, 0, sizeof fit);
          sent_count = 0;
          fit_parent_boot = timing.parent_boot;
          fit_root_boot = timing.root_boot;
          fit_parent_epoch = timing.parent_epoch;
          fit_root_epoch = timing.root_epoch;
        }
#ifdef R2_PC_PROFILE
        /* Actual accepted pairs advance ingress progress even during HOLD;
         * only discipline_commit below may advance the delivered map. */
        last_context_progress=timing.reference.completed_at;
        /* Score the old projection before this pair can train either fit/map. */
        if(!r2_pc_observe(&timing.reference,capture_epoch))continue;
#endif
        hold_witness(&timing.reference);
        (void)rc5_rate_add(&fit, &timing.reference);
        fit_rms_valid = rc5_rate_rms(&fit, &fit_rms);
        /* Hardware TX/RX ADDRESS captures: no simulator bias constant imported.
         */
        struct rc5_rate rate = {.ppb = fit.ppb,
                                .rx_tx_bias_ns = direct_phase_bias,
                                .bias_bound_ns = RC5_UNKNOWN,
                                .uncertainty_ppb = RC5_UNKNOWN,
                                .capture_ns = RC5_UNKNOWN,
                                .link_bound = RC5_UNKNOWN};
        if(!fit.valid)HT1_GAP_NOTE(HT1_GAP_FIT_WAIT);
        holdover_poll(available.tick);
        struct r2_capture activation;
        bool activation_known = r2_capture_now(&activation);
#ifdef R2_USB_SOURCE_STREAM
        if(activation_known){
          struct r2_uc_clock previous=clock_offer(activation.tick);
          prepare_offer(activation,&previous);
        }
        else r2_usb_source_withdraw();
#endif
        bool disciplined =
            rc5_clock_discipline(&local_clock, &timing, &fit, &rate);
        if (disciplined) {
          discipline_commit(timing.reference.completed_at);
          hold_prepare(&timing.reference);
          if (activation_known&&!hold_shadow_publish(activation))
            r2_shadow_map(&local_clock, &timing, activation.tick,
                          activation.epoch);
        } else if(fit.valid) {
          HT1_GAP_NOTE(HT1_GAP_MAP_REFUSED);
        }
        if (r2_radio_audit_selected(timing.reference.event)) {
          struct r2_capture done = {0};
          (void)r2_capture_now(&done);
          struct r2_radio_audit_record q = {
              .kind = R2_AUDIT_MATCH,
              .peer_boot = timing.parent_boot,
              .root_boot = timing.root_boot,
              .epoch = r.epoch,
              .peer_epoch = timing.parent_epoch,
              .root_epoch = timing.root_epoch,
              .train = timing.parent_train,
              .publication = timing.reference.publication,
              .event = timing.reference.event,
              .channel = timing.reference.channel,
              .address_raw = (uint32_t)timing.reference.rx,
              .raw = (uint32_t)timing.reference.rx,
              .tick = timing.reference.rx,
              .ns = timing.reference.parent_tx_ns,
              .generation = timing.reference.generation,
              .available = timing.reference.completed_at,
              .original_available = timing.reference.original_available,
              .followup = timing.reference.followup_rx,
              .activation_lo = activation_known ? activation.tick : 0,
              .activation_hi = done.epoch == r.epoch ? done.tick : 0,
              .disciplined = disciplined};
          r2_radio_audit_put(&q);
        }
      }
    }
  }
}
#ifdef R2_LORA
/* Serialized RC worker, with state_lock held by the publication boundary. */
static void rf_clock_publish(struct r2_capture now,bool valid,const struct rc5_stamp *stamp){
  rf_rc=(struct rf_rc_map){0};
  /* Receiver time is independent of the downstream advertising train. */
  if(valid&&!status.error&&!status.closing&&now.epoch==capture_epoch&&
     local_clock.root_boot==current_origin.boot&&local_clock.root_epoch==current_origin.epoch&&
     local_clock.parent_boot==timing.parent_boot&&local_clock.parent_epoch==timing.parent_epoch){
   for(unsigned i=0;i<local_clock.count;i++){
    const struct rc5_map *m=&local_clock.map[(local_clock.head+3-i)%4];
    if(m->effective>now.tick)continue;
    if(m->generation==stamp->generation){
     uint64_t until=locked_until(m);
     rf_rc=(struct rf_rc_map){.effective=m->effective,.anchor_tick=m->anchor_tick,.anchor_ns=m->anchor_ns,
      .epoch=now.epoch,.until_tick=until,.utc_offset=current_origin.utc_offset,.ppb=m->ppb,.phase_ns=m->phase_ns};
    }
    break;
   }
  }
}
#endif
#if defined(R2_LORA) && !defined(R2_PC_PROFILE)
/* A separate bounded display permission while authenticated reception is
 * still progressing. Neither this estimate nor its time limit enters the
 * live clock, USB, downstream relay or precision lock. */
static uint64_t __attribute__((noinline))
display_hold_until(struct r2_capture now, uint64_t at, bool admitted) {
  if (!parent_synced || !admitted || !hold_view.valid || !discipline_at || !last_display_rx ||
      now.epoch != hold_view.epoch || now.tick < discipline_at || now.tick < last_display_rx)
    return 0;
  if (rebind_root_boot && (rebind_root_boot != timing.root_boot ||
      rebind_root_epoch != timing.root_epoch || rebind_parent_boot != timing.parent_boot ||
      rebind_capture_epoch != timing.parent_epoch))
    return 0;
  uint64_t end = MIN(timing.context_until,
                     MIN(discipline_at + 5 * R2_CAPTURE_HZ, last_display_rx + R2_CAPTURE_HZ * 3 / 2));
  return end > now.tick ? at + (end - now.tick) / 16 : 0;
}
#endif
#ifdef R2_HT1
static uint32_t ht1_coarse_sample(struct r2_capture now,uint64_t *utc){
 if(!parent_known||parent_ineligible||now.epoch!=capture_epoch)return 0;
 if(parent_relay){
  if(!parent_synced||parent_count0_at==UINT64_MAX)return 0;
  return rc_display_coarse_relay(&timing,now.tick,utc);
 }
 uint64_t tick_us=now.tick/16;
 if(!gm_context.authenticated||gm_context.source.root!=routes.node[parent_index].id||
    gm_context.source.sender!=gm_context.source.root||now.tick<gm_context.at_tick||
    tick_us>=gm_context.time.until)return 0;
 uint64_t age=(now.tick-gm_context.at_tick)/16;
 if(age>=1500000||gm_context.time.utc_us>(uint64_t)INT64_MAX-age)return 0;
 *utc=gm_context.time.utc_us+age;
 return (uint32_t)MIN(gm_context.time.until-tick_us,1500000-age);
}
#endif
static uint32_t gate_evidence(const struct rc5_stamp *stamp, bool valid);
static uint64_t display_deadline(struct r2_capture now, bool valid, bool locked, bool admitted);
static void snapshot_publish(struct r2_capture now);

#ifdef R2_PC_PROFILE
/* Deliberately stale PC output is not an RX outage. Keep ordinary discovery
 * quiet while fresh admitted ingress is synchronized, using a fresh physical
 * capture rather than the worker's sample from before draining its queue.
 * No map/source/output permission is changed here. */
static void pc_management_scan(bool window) {
  struct r2_capture current;
  const bool ingress=r2_capture_now(&current)&&current.epoch==capture_epoch&&
      pc_ingress_live(parent_known,parent_synced,&timing,current.tick);
  const bool receive_live=upstream_usable||ingress;
  if (parent_synced && receive_live && scanning && !slot_state.scanning && !relay_fallback) {
    check(!bt_le_scan_stop(), "scan stop");
    scanning = false;
  }
  if (node && window && !creating && !scanning && !lt_conn && !lt_paused &&
      (!parent_synced || !receive_live || slot_state.scanning || relay_fallback)) {
    struct bt_le_scan_param q = {
        .type = BT_LE_SCAN_TYPE_PASSIVE, .interval = 32, .window = parent_synced?8:16};
    int rc = bt_le_scan_start(&q, NULL);
    if (!rc)
      scanning = true;
    else if (slot_state.scanning)
      slot_scan_failed = true;
    else if (rc != -EAGAIN && rc != -EBUSY)
      check(false, "scan start");
  }
}
#endif
static inline void check_owner_closed(bool closed) {
  check(closed, "native owners drained");
}
static inline void poll_unicast(uint64_t tick) {
  struct r2_uc_clock offered=clock_offer(tick);
  check(!r2_uc_poll(&offered,offered.valid),"UCS1 advertising gate");
}
static void owner(void *a, void *b, void *c) {
  (void)a;
  (void)b;
  (void)c;
  static bool callbacks_registered;
  if (!callbacks_registered) {
    bt_le_scan_cb_register(&scan_cb);
    bt_le_per_adv_sync_cb_register(&sync_cb);
    callbacks_registered = true;
  }
  lt_init();
  if (transmitter)
    check(!r2_uc_start(&group, self_identity, local_boot), "UCS1 start");
  while (!atomic_get(&stop_requested) && !atomic_get(&fault)) {
    k_mutex_lock(&state_lock, K_FOREVER);
    uint64_t deadline = status.deadline;
    k_mutex_unlock(&state_lock);
    if (deadline && mono_us() >= deadline)
      break;
    struct r2_capture now;
    if (!r2_capture_now(&now)) {
      if (r2_capture_error())
        check(false, "capture owner failed");
      k_sleep(K_MSEC(1));
      continue;
    }
    if (!capture_epoch)
      capture_epoch = (uint32_t)now.epoch;
    else if (capture_epoch != now.epoch) {
      check(false, "capture epoch changed");
      continue;
    }
    /* Consume and publish precision captures before admission/discovery work.
     * Renewal is a background target, never a reason to defer this drain.
     */
#ifdef R2_PC_PROFILE
    if(r2_pc_reset(now.tick,now.epoch)){
      reset_local_fit(local_clock.hold_ticks);fit_rms=RC5_UNKNOWN;fit_rms_valid=false;
      r2_shadow_normal_withdraw();
#ifdef R2_USB_SOURCE_STREAM
      r2_usb_source_withdraw();
#endif
    }
#endif
    captures(now);
    uint64_t search_at=mono_us();
    bool search=(!parent_known || relay_fallback || parent_mobile_search(search_at)) &&
        !forced_parent && !exclude_direct;
    bool scan_owned=search && scanning && !creating && !lt_conn && !lt_paused;
#ifdef R2_RC_PROFILE
    if (!search && !forced_parent && !exclude_direct) {
      candidate_since=0;
      parent_search=(struct rc_search){0};
    }
#endif
    if(scan_owned && !candidate_since)candidate_since=search_at;
    rc_search_observe(&parent_search,scan_owned,search_at);
    discover(now.tick);
#if defined(R2_RC_DYNAMIC_FIXTURE)
    extern bool r2_rc7_fixture_drop_sync(uint64_t, uint64_t);
    if (parent_synced && r2_rc7_fixture_drop_sync(self_identity, now.tick)) {
      if (!sync_close_until(mono_us() + 500000)) {
        check(false, "fixture established sync drain");
        continue;
      }
    }
#endif
    /* Keep the last 500ms of acquisition for cancellation before GATT. */
    if (!sync_acquisition_poll())
      continue;
    bool window = true;
    lt_guard(now.tick, window);
    if(!publication_demand_poll(now.tick)||!advertising_withdraw(now.tick))continue;
    bool listen = upstream_admitted(now.tick) || cold_gm_listen(now.tick);
#ifdef R2_MHAT
    /* The management scanner can survive loss of the periodic train.
     * Retire it before a new create so the ordinary acquisition window
     * below applies to both renewed sync and fresh GM discovery. Never
     * interrupt a pending create, connection or another scanner owner. */
    if (node && !parent_synced && scanning && mhat_management_scan && !mhat_scan_drain_tried &&
        !sync && !creating && !lt_conn && !lt_paused && !slot_state.scanning) {
      mhat_scan_drain_tried = true;
      if (!bt_le_scan_stop())
        scanning = false;
      /* On refusal keep the owned scanner and its original duty cycle. */
    }
#endif
    sync_try_start(listen && lt_live(now.tick));
#ifdef R2_PC_PROFILE
    pc_management_scan(window);
#else
#ifdef R2_TZ_WIRE
    /* Time-zone updates require a passive watch even on a direct GM.
     * Acquisition without a parent already requires the same scanner. */
    const bool management_listen=true;
#else
    /* Ordinary relay followers also need to hear a newly reachable GM. */
    const bool management_listen=parent_known&&parent_relay&&!forced_parent&&!exclude_direct;
#endif
    if (parent_synced && upstream_usable && scanning && !slot_state.scanning && !relay_fallback && !management_listen) {
      check(!bt_le_scan_stop(), "scan stop");
      scanning = false;
    }
    if (node && window && !creating && !scanning && !lt_conn && !lt_paused &&
        (!parent_synced || !upstream_usable || slot_state.scanning || relay_fallback || management_listen)) {
      struct bt_le_scan_param q = {
          .type = BT_LE_SCAN_TYPE_PASSIVE, .interval = 32, .window = parent_synced?8:16};
      int rc = bt_le_scan_start(&q, NULL);
      if (!rc) {
        scanning = true;
#ifdef R2_MHAT
        mhat_management_scan = parent_synced;
        mhat_scan_drain_tried = false;
#endif
      } else if (slot_state.scanning)
        slot_scan_failed = true;
      else if (rc != -EAGAIN && rc != -EBUSY)
        check(false, "scan start");
    }
#endif
    /* Native supervision owns RF loss. Time withdrawal preserves PA sync. */
    if (node && holdover_expired && lt_acquiring) {
      lt_acquiring = false;
      lt_quiesce(false);
      restart_at = 0;
      start_prepared = false;
    }
    if (node)
      parent_recovery_poll(now.tick);
    rc_slots_listen(&slot_state, now.tick / 16,
                    scanning && !creating && !lt_conn && !lt_paused);
    if (node && routes.node[node].transmitter && timing.bound &&
        lt_live(now.tick) && !lt_conn) {
      if (slot_selected && !slot_startup_checked && !slot_state.scanning &&
          !slot_move_pending && downstream_ready() &&
          rc_slots_begin_startup_check(&slot_state, now.tick / 16, (uint32_t)lt_random())) {
        slot_startup_checked = true;
        slot_scan_failed = false;
      }
      if ((!slot_selected || slot_change_requested) && !slot_state.scanning &&
          !slot_move_pending) {
        slot_state.parent_slot = routes.node[parent_index].slot;
        if (rc_slots_begin(&slot_state, now.tick / 16, slot_selected,
                           (uint32_t)lt_random())) {
          slot_change_requested = false;
          slot_scan_failed = false;
        }
      }
      /* The shared scan owner starts a finite window on the next poll.
       * Do not request continuous scanning while the slot survey starts.
       * rc_slots_listen counts only intervals actually owned. */
      uint32_t slot_random = 0;
      if (slot_state.scanning) {
        slot_random = (uint32_t)lt_random();
#if defined(R2_RC_DYNAMIC_FIXTURE)
        extern uint32_t r2_rc7_fixture_slot_random(uint64_t, uint32_t);
        slot_random = r2_rc7_fixture_slot_random(self_identity, slot_random);
#endif
      }
      if (slot_state.scanning &&
          rc_slots_finish(&slot_state, now.tick / 16, slot_random)) {
        if (scanning) {
          int rc = bt_le_scan_stop();
          if (!rc)
            scanning = false;
          else {
            slot_scan_failed = true;
            check(false, "slot scan owner drain");
          }
        }
        if (slot_scan_failed) {
          if (!slot_state.restoring)
            rc_slots_rollback(&slot_state, now.tick / 16);
          slot_scan_failed = false;
        }
        if (slot_state.moving) {
          if (stop()) {
            sent_count = 0;
            if (train == UINT32_MAX) {
              check(false, "train exhausted");
              break;
            }
            ++train;
            ++restarts;
            phase_admitted = false;
            restart_at = 0;
            if (!set_local_slot(slot_state.target)) {
              rc_slots_rollback(&slot_state, now.tick / 16);
              (void)set_local_slot(slot_state.old_slot);
              slot_selected = true;
              continue;
            }
            slot_move_pending = true;
            slot_move_until = now.tick + 32000000;
            slot_hint_update();
          }
        } else {
          slot_selected = slot_selected || slot_state.available;
          if (slot_state.available)
            rc_slots_commit(&slot_state, now.tick / 16);
          if (slot_selected)
            retained_slot = routes.node[node].slot;
          slot_state.rescan = false;
        }
      }
      if (slot_move_pending && downstream_ready()) {
        rc_slots_commit(&slot_state, now.tick / 16);
        slot_move_pending = false;
        slot_selected = true;
        retained_slot = routes.node[node].slot;
        slot_hint_update();
      }
      if (slot_move_pending && now.tick >= slot_move_until) {
        if (stop()) {
          rc_slots_rollback(&slot_state, now.tick / 16);
          check(set_local_slot(slot_state.old_slot), "restore old slot");
          sent_count = 0;
          if (train == UINT32_MAX) {
            check(false, "train exhausted");
            break;
          }
          ++train;
          ++restarts;
          phase_admitted = false;
          restart_at = 0;
          slot_move_pending = false;
          slot_selected = true;
          slot_hint_update();
        }
      }
    }
#if defined(R2_RC_DYNAMIC_FIXTURE)
    struct rc5_stamp st;
    bool ready_clock = node && rc5_clock_capture(&local_clock, &timing, now.tick, &st);
    /* Fixture-only controller disturbance, executed by the normal PA owner.
     * Return a physical-counter pause; no timestamp or source is synthesized.
     */
    extern uint64_t r2_rc7_fixture_pause(unsigned, uint64_t);
    uint64_t pause =
        running && ready_clock ? r2_rc7_fixture_pause(node, now.tick) : 0;
    if (pause && stop()) {
      sent_count = 0;
      ++train;
      restart_at = requested;
      while (restart_at <= now.tick)
        restart_at += RC_RELAY_PERIOD_TICKS;
      restart_at += pause;
    }
#endif
    if (node && routes.node[node].transmitter && !running && !lt_conn &&
        now.tick >= phase_retry.until &&
        precision_synced() && phase_rx && now.tick >= phase_rx &&
        now.tick - phase_rx < local_clock.hold_ticks &&
        rc5_demand_live(&lt_demand, now.tick / 16) &&
        (slot_selected || slot_move_pending) && !slot_state.scanning) {
      if (!pa)
        create();
      /* First request uses slot target with no assumed device start latency.
       * Subsequent placement uses the actual captured request-to-TX duration.
       */
      if (!restart_at) {
        restart_at = phase_rx + (uint64_t)parent_slot_delta_ns * 2 / 125;
        while (restart_at < now.tick + 32000)
          restart_at += RC_RELAY_PERIOD_TICKS;
      }
      /* Encoding and synchronous HCI publication are preparation, not part of
       * the calibrated start request. Finish them before waiting for its tick.
       */
      if (prepare_start()) {
        lt_acquiring = true;
        lt_quiesce(true);
#if defined(R2_RC_DYNAMIC_FIXTURE)
        extern uint32_t r2_rc7_fixture_work(void);
        uint32_t work_us = r2_rc7_fixture_work();
        if (work_us)
          k_busy_wait(work_us);
#endif
        start_at_phase(deadline);
      }
    }
    r2_shadow_poll();
    if (r2_capture_now(&now)) {
      hold_tick(now.tick);
      holdover_poll(now.tick);
      if (running && holdover_expired && published.count) {
        publish();
        (void)r2_capture_now(&now);
      }
      snapshot_publish(now);
    }
    lt_guard(now.tick, window);
    lt_poll(now.tick, window);
#ifdef R2_USB_SOURCE_STREAM
    /* USB consumes the map independently of relay TX ownership. */
    usb_offer_now();
#endif
    if (transmitter)
      poll_unicast(now.tick);
    /* A capture that arrived during control work is already queued.
     * Drain it at loop entry without imposing another polling period. */
    if (!r2_radio_capture_pending())
      k_sleep(K_USEC(1000));
  }
  r2_service_stop();
  r2_shadow_normal_withdraw();
#ifdef R2_USB_SOURCE_STREAM
    r2_usb_source_withdraw();
#endif
  uint64_t acl_until = mono_us()+R2_CLEANUP_US;
  k_mutex_lock(&state_lock,K_FOREVER);
  if(status.close_deadline)acl_until=status.close_deadline;
  k_mutex_unlock(&state_lock);
  /* Issue UCS disconnects before the LT wait so their supervision runs
   * concurrently, inside the same original outer cleanup budget. */
  bool uc_closed = !transmitter || r2_uc_close_begin();
  bool closed = stop();
  if (pa) {
    int rc = bt_le_ext_adv_delete(pa);
    if (!rc)
      pa = NULL;
    else
      closed = false;
  }
  if (sync) {
    uint64_t until = mono_us() + 500000;
    k_mutex_lock(&state_lock, K_FOREVER);
    if (status.close_deadline && status.close_deadline < until)
      until = status.close_deadline;
    k_mutex_unlock(&state_lock);
    if (!sync_close_until(until))
      closed = false;
  }
  if (scanning) {
    int rc = bt_le_scan_stop();
    if (!rc)
      scanning = false;
    else
      closed = false;
  }
  if (!lt_close()) closed = false;
  if (transmitter && !r2_uc_close_until(acl_until,cleanup_progress)) closed = false;
  if (!uc_closed) closed = false;
  k_sleep(K_MSEC(75));
  struct r2_radio_capture_stats capture;
  r2_radio_capture_stats(&capture);
  if (capture.armed) closed = false;
  check_owner_closed(closed);
  k_mutex_lock(&state_lock, K_FOREVER);
  status.error = atomic_get(&fault);
  status.active = !closed;
  status.serving = status.follower = status.follower_clock_valid = false;
  status.closed = closed;
  status.closed_at = closed ? mono_us() : 0;
  k_mutex_unlock(&state_lock);
}
static struct candidate *__attribute__((noinline)) parent_failover_candidate(uint64_t now){
 if(forced_parent||exclude_direct||parent_min_hop||
    !rc_gm_hint_fresh(&gm_failover,(uint32_t)(now/1000))||
    (gm_failover.flags&RC_GM_SELECTED))
  return NULL;
 struct candidate *c=candidate_find(gm_failover.id,false);
 if(!c||!c->serving||now-c->seen>=2000000)
  return NULL;
#if defined(R2_RC_PROFILE) && !defined(R2_MHAT)
 /* A previously timed path lost its root. Give a newly announced replacement GM
  * a direct admission attempt before the ordinary loss timeout. */
 if(!upstream_usable && parent_usable_at && now>=parent_usable_at &&
    now-parent_usable_at>=1500000 && current_origin.root && current_origin.boot &&
    (current_origin.root!=c->id || current_origin.boot!=gm_failover.boot) &&
    c->rssi>=RC_GM_ROAM_MIN_RSSI_DBM && rc_gm_reserve_available(&gm_failover,(uint32_t)(now/1000)) &&
    !rc_stream_blocked(&stream_history,c->id,false,now))
  return c;
#endif
 /* Keep a settled direct path through brief correction gaps. An admitted
  * relay also owns its existing acquisition and loss-recovery allowances. */
 if(parent_known&&!parent_relay&&!parent_ineligible&&
    (upstream_usable||(parent_locked&&parent_synced&&!relay_fallback)))
  return NULL;
 const bool keep_relay=parent_known&&parent_relay&&!relay_fallback;
 /* Weak GMs enter normal collection instead of bypassing relay search. */
 if(!keep_relay)return c->rssi>=RC_GM_ROAM_MIN_RSSI_DBM?c:NULL;
 if(gm_failover.observed_ms<RC_GM_ROAM_DWELL_MS ||
    rc_stream_blocked(&stream_history,c->id,false,now))
  return NULL;
 /* A persistent bad window cannot require lock as a condition of escape.
  * The signed GM locator authorizes only a fresh admission attempt. */
 if(stream_sample.unstable && upstream_bad_since && now>=upstream_bad_since &&
    now-upstream_bad_since>=RC_SEARCH_RELAY_MARGINAL_US)
  return c;
 if(!parent_locked||!parent_synced||!upstream_usable||c->rssi<RC_GM_ROAM_MIN_RSSI_DBM)
  return NULL;
 /* Compare fresh locator signal before giving up the relay's usable time. */
 const struct candidate *incumbent=candidate_find(routes.node[parent_index].id,true);
 return incumbent&&now-incumbent->seen<RC_SEARCH_LOCATOR_US&&c->rssi>=incumbent->rssi
    ?c:NULL;
}
/* Advisory search keeps the current trial when no alternate qualifies.
 * Each acquisition stage has its own grace before a handoff is considered. */
static bool __attribute__((noinline)) parent_mobile_search(uint64_t now) {
  if (forced_parent || exclude_direct || !parent_known || parent_ineligible ||
      !upstream_bad_since || now < upstream_bad_since)
    return false;
  const uint64_t elapsed = now - upstream_bad_since;
  if (parent_relay && parent_usable_at)
    return elapsed >= RC_SEARCH_RELAY_SCAN_US;
#ifdef R2_RC_PROFILE
  if (parent_locked)
    return elapsed >= UINT64_C(750000);
  if (parent_relay && parent_admission >= 2 &&
      now >= parent_stage_at && now - parent_stage_at < RC_SEARCH_RELAY_SYNC_US)
    return false;
  return rc_search_stage_ready(parent_admission, parent_stage_at, now, elapsed);
#else
  (void)now;
  return false;
#endif
}
#ifdef R2_RC_AGE_SHADOW
static struct rc_recovery_shadow recovery_shadow;
static struct rc_recovery_stats recovery_view;

static void recovery_fence(void) { rc_recovery_fence(&recovery_shadow); }
static void recovery_publish(void) { recovery_view = recovery_shadow.stats; }
static void recovery_reset(void) {
  recovery_shadow = (struct rc_recovery_shadow){0};
  recovery_view = (struct rc_recovery_stats){0};
}
void r2_dynamic_recovery_snapshot(uint8_t out[64]) {
  k_mutex_lock(&state_lock, K_FOREVER);
  memcpy(out, &recovery_view, sizeof recovery_view);
  k_mutex_unlock(&state_lock);
}
static void recovery_observe(struct r2_capture current, bool strict) {
  if (!recovery_shadow.established) return;
  uint64_t ns, elapsed;
  const uint64_t tick = current.tick;
  const bool scoped = current.epoch == capture_epoch && phase_admitted &&
      parent_count0_at != UINT64_MAX && timing.bound && tick < timing.context_until &&
      rc5_demand_live(&lt_demand, tick / 16) && local_clock.count &&
      rc5_map_project(&local_clock.map[(local_clock.head + 3) % 4], tick, &ns, &elapsed) &&
      ns >= current_origin.issued && ns < current_origin.expires;
  rc_recovery_observe(&recovery_shadow, tick, phase_rx, discipline_at, scoped,
                      strict, scoped && (strict || precision_current_at(tick)));
}
static void recovery_transmit(uint64_t tick, bool offers, bool strict) {
  if (!rc5_demand_live(&lt_demand, tick / 16)) return;
  if (strict && offers) {
    rc_recovery_tx(&recovery_shadow, tick, phase_rx, true, true);
  } else if (recovery_shadow.fresh && phase_admitted && precision_current_at(tick)) {
    rc_recovery_tx(&recovery_shadow, tick, phase_rx, false, true);
  }
}
#endif
/* Event 28 records the same owner observation that changed the gate.
 * Read only. Never refresh the clock or enqueue a second event here. */
static uint32_t gate_evidence(const struct rc5_stamp *stamp, bool valid) {
  return (valid ? MIN(stamp->age_us, 0xfffffeu) : 0xffffffu) |
         (uint32_t)stamp->pll_tracking << 24 |
         (uint32_t)rc_stream_settled(&stream_sample) << 25 |
         (uint32_t)(parent_count0_at != 0) << 26 |
         (uint32_t)parent_synced << 27 |
         (uint32_t)fit.valid << 28 |
         (uint32_t)(valid && stamp->ns < current_origin.expires) << 29 |
         (uint32_t)parent_relay << 30 | UINT32_C(0x80000000);
}
/* The JOIN time sample can expire during the first PA create. While
 * another ACL start is barred, retry RX for the same authenticated GM.
 * gm_packet still validates the first GR3 before binding. This predicate
 * grants no source permission and never moves a recovery deadline. */
static bool cold_gm_listen(uint64_t tick) {
  return parent_known && !parent_relay && !timing.bound &&
         gm_context.authenticated && gm_context.rebind &&
         gm_context.source.sender == routes.node[parent_index].id &&
         gm_context.source.root == gm_context.source.sender &&
         tick >= gm_context.at_tick &&
         tick - gm_context.at_tick < RC5_CONTEXT_TICKS &&
         !rc_admission_start_allowed(lt_start_history, tick);
}
static bool __attribute__((noinline)) parent_mobile_handoff(uint64_t now, bool searching) {
  /* One stale sample closes service immediately. Keep a recently working
   * parent through short fades, including the gap between two corrections. */
  if (!searching || !parent_recently_usable(now))
    return searching;
  const uint64_t dwell = parent_relay ? RC_SEARCH_RELAY_MARGINAL_US : RC_SEARCH_MARGINAL_US;
  return stream_sample.unstable && now - upstream_bad_since >= dwell;
}
static int parent_mobile_score_floor(uint64_t now) {
  const uint64_t parent_id = routes.node[parent_index].id;
  /* The parent may still be delivering PA without a fresh capability. */
  const struct candidate *c = candidate_find(parent_id, parent_relay);
  int rssi = c && now >= c->seen && now - c->seen < RC_SEARCH_LOCATOR_US ? c->rssi : -75;
  return rc_stream_score(&stream_history, parent_id, parent_relay, rssi, now) +
         RC_SEARCH_MARGINAL_MARGIN;
}
int r2_service_configure(const struct r2_identity *id,
                         const struct r2_enrollment *e) {
  if (!id || id->result || !id->boot || !e || !e->rc_dynamic ||
      !r2_group_valid(&e->group))
    return -EINVAL;
  if (atomic_get(&started)) {
    if (!status.closed || status.active ||
        k_thread_join(&owner_thread, K_NO_WAIT))
      return -EBUSY;
  }
  if (!lt_reset())
    return -EIO;
  identity = *id;
  if(group.id!=e->group.id || group.epoch!=e->group.epoch ||
      memcmp(group.psk,e->group.psk,sizeof group.psk))
    {stream_history=(struct rc_stream_history){0};gm_failover=(struct rc_gm_failover){0};
     ht1_observe_clear();
#ifdef R2_TZ_WIRE
     coarse_tz=(struct r2_tz_lease){0};coarse_tz_sequence=0;
#endif
    }
  group = e->group;
  local_boot = id->boot;
  self_identity = strtoull(id->silicon, NULL, 16);
  if (!self_identity)
    return -EACCES;
  transmitter = !e->rc7_leaf;
  exclude_direct = e->rc7_exclude_direct_gm;
  forced_parent = 0;
  parent_min_hop = 0;
  node = 1;
  parent_index = 0;
  receiver = (struct rc7_receiver){0};
  upstream_path = (struct rc7_path){0};
  publication_path = (struct rc7_path){0};
  rc_transport_hold_clear(&downstream_hold);
  reset_local_fit(RC_FIELD_HOLD_TICKS);
  delivery = (struct r2_link_quality){0};
  hold_reset(2);
  routes = (struct rc5_routes){.count = 2,
                               .node = {{0},
                                        {.id = self_identity,
                                         .slot = transmitter ? 1 : 255,
                                         .depth = transmitter ? 1 : 0,
                                         .transmitter = transmitter}}};
  current_origin = (struct rc5_origin){0};
  memset(current_proof, 0, 16);
  sent_count = publication = rx = tx = restarts = wire_rejected = stale_tx =
      capture_epoch = 0;
#ifdef R2_RC_AGE_SHADOW
  memset(age_trial, 0, sizeof age_trial);
  recovery_reset();
#endif
  train = 1;
  running = scanning = creating = parent_synced = parent_known =
      phase_admitted = start_prepared = awaiting_first_tx = slot_selected =
          slot_change_requested = slot_scan_failed = slot_move_pending =
              holdover_expired = false;
  publish_ticks = discipline_at = discipline_gap_max = usable_tx_from =
      last_rx = phase_rx = phase_step_at = phase_log_at = start_delay = requested = restart_at =
          slot_move_until = upstream_retry_at = 0;
  phase_retry = (struct rc_phase_retry){0};
  delivery_packet_tuple=delivery_correction_tuple[0]=delivery_correction_tuple[1]=0;
  delivery_origin_issued=delivery_origin_expires=delivery_discipline_tuple=0;
  delivery_packet_count=delivery_discipline_rx=0;
  delivery_source_seen=delivery_source_lost=false;
  parent_count0_at=0;
#if defined(R2_LORA) && !defined(R2_PC_PROFILE)
  last_display_rx=0;
#endif
  memset(&delivery_capture_baseline,0,sizeof delivery_capture_baseline);
  reservation_max = prepare_max = window_max = holdover_expiries =
      holdover_recoveries = slot_requests = upstream_recoveries =
          client_quiet_faults = 0;
  rebind_parent_boot = rebind_root_boot = fit_parent_boot = fit_root_boot = 0;
  rebind_root_epoch = rebind_capture_epoch = fit_parent_epoch = fit_root_epoch =
      0;
  fit_rms = RC5_UNKNOWN;
  fit_rms_valid = false;
  pa = NULL;
  sync = NULL;
  sync_sid = 12;
  sync_started = sync_retry_at = 0;
  sync_cancels = 0;
  sync_terms = sync_term_ms = sync_term_reason = 0;
#ifdef R2_MHAT
  mhat_management_scan = mhat_scan_drain_tried = false;
#endif
  sync_close_error = 0;
  memset(acquisition_snapshot, 0, sizeof acquisition_snapshot);
  memset(candidates, 0, sizeof candidates);
  parent_search=(struct rc_search){0};
  candidate_since = upstream_bad_since = 0;
  parent_selected_at = parent_stage_at = mono_us();
  upstream_usable = relay_fallback = false;
  parent_admission = 0;
  parent_failed = parent_locked = parent_ineligible = false;
  parent_usable_at = 0;
  stream_sample = (struct rc_stream_sample){0};
  slot_target_ns = transmitter ? RC_RELAY_SLOT_NS : 0;
  parent_slot_delta_ns = slot_target_ns;
  phase = 0;
  direct_phase_bias = RC_DIRECT_PPS_CORRECTION_NS;
  rc_slots_init(&slot_state, 1, 0);
  /* Existing admission/join/reset gates have passed. Never reuse an old
   * metadata generation; exhaustion disables only this diagnostic. */
  atomic_set(&first_check_site,(atomic_val_t)r2_rc_check_next((uint32_t)atomic_get(&first_check_site)));
  atomic_clear(&fault);
  atomic_clear(&stop_requested);
  atomic_clear(&started);
  k_msgq_purge(&discovery_queue);
  k_msgq_purge(&sync_queue);
  memset(transport_snapshot, 0, sizeof transport_snapshot);
  cap_received = cap_authenticated = cap_usable = 0;
#ifdef R2_LORA
  rf_rc=(struct rf_rc_map){0};
#endif
  k_mutex_lock(&state_lock,K_FOREVER);
#ifdef R2_HT1
  if(mono_us()-status.at>=R2_HT1_PEER_CACHE_MS*1000u)
    ht1_sightings=(struct ht1_peer_scan){0};
#endif
#ifdef RC_LOCAL_MESH
  mesh_trial=(struct rc_mesh_trial){0};
#endif
  status = (struct r2_service_status){.configured = true,
                                      .closed = true,
                                      .normal = true,
                                      .profile_rc = true,
                                      .self = 1,
                                      .root = 0,
                                      .coordinator = 255,
                                      .standby = 255,
                                      .group_id = group.id,
                                      .key_epoch = group.epoch,
                                      .rc_check_generation=(uint16_t)((uint32_t)atomic_get(&first_check_site)>>16)};
#ifdef R2_COMMON_IMAGE
  memcpy(status.name, r2_runtime.name, sizeof status.name);
#else
  snprintf(status.name, sizeof status.name, "%s", id->unit);
#endif
  k_mutex_unlock(&state_lock);
  return 0;
}
/* Called only between configure and start by the dispatcher. Admission still
 * requires the full authenticated path and current root evidence. */
int r2_dynamic_service_parent_target(uint64_t parent,uint8_t minimum) {
  if (atomic_get(&started) || parent == self_identity || minimum>3)
    return -EINVAL;
  forced_parent = parent;
  parent_min_hop = minimum;
  return 0;
}
void r2_service_clock(const struct r2_clock *clock) {
  (void)clock;
  r2_service_supervise();
}
int r2_service_preflight(uint32_t seconds, uint64_t arrival) {
  (void)seconds;
  (void)arrival;
  return status.configured && !atomic_get(&started) ? 0 : -EACCES;
}
static int service_launch(uint64_t arrival, uint64_t deadline, bool normal) {
  int rc = r2_service_preflight(1, arrival);
  if (rc)
    return rc;
  atomic_set(&started, 1);
  k_mutex_lock(&state_lock, K_FOREVER);
  status.active = true;
  /* Every new owner gets a fresh heartbeat before it can be observed. */
  status.at = mono_us();
  status.closed = false;
  status.normal = normal;
  status.deadline = deadline;
  k_mutex_unlock(&state_lock);
  k_thread_create(&owner_thread, owner_stack,
                  K_THREAD_STACK_SIZEOF(owner_stack), owner, NULL, NULL, NULL,
                  8, 0, K_NO_WAIT);
  k_thread_name_set(&owner_thread, "r2_boundary");
  return 0;
}
int r2_service_run(uint64_t arrival) {
  return service_launch(arrival, 0, true);
}
int r2_service_start(uint32_t seconds, uint64_t arrival) {
  if (!seconds) {
    r2_service_stop();
    return 0;
  }
  uint64_t deadline;
  if (!rc5_field_deadline(arrival, seconds, mono_us(), &deadline))
    return -ETIMEDOUT;
  return service_launch(arrival, deadline, false);
}
void r2_service_stop(void) {
  if (!atomic_get(&started))
    return;
  k_mutex_lock(&state_lock, K_FOREVER);
  if (!status.closing) {
    status.closing = true;
    status.close_deadline = mono_us() + R2_CLEANUP_US;
  }
  k_mutex_unlock(&state_lock);
  atomic_set(&stop_requested, 1);
}
void r2_service_supervise(void) {
  if (status.closing && !status.closed && mono_us() >= status.close_deadline)
    atomic_cas(&fault, 0, -ETIMEDOUT);
}
int r2_service_close_result(void) {
  struct r2_service_status s;
  r2_service_snapshot(&s);
/* The lifetime fault stays visible. Successful proved owner closure is a
 * separate result, so a contained fault can use supported maintenance. */
#if defined(R2_SWITCHABLE_FIELD)
  if (s.closed && !s.active && atomic_get(&started) &&
      k_thread_join(&owner_thread, K_NO_WAIT))
    return -EAGAIN;
#endif
  return s.closed && !s.active ? 0 : s.error ? s.error : -EAGAIN;
}
static bool ui_rf_copy(struct r2_rf_clock_sample *out,struct r2_capture at,uint64_t now,bool try_only,r2_ui_read_boundary_fn boundary,void *context){
 if(!out)return true;
 *out=(struct r2_rf_clock_sample){0};
#ifdef R2_LORA
 if(!at.epoch||at.kind!=R2_CAPTURE_NOW||atomic_get(&fault)||atomic_get(&stop_requested))return true;
 struct rf_rc_map p;uint64_t issued,expires,until;bool live;
 if(try_only){if(k_mutex_lock(&state_lock,K_NO_WAIT))return false;}
 else (void)k_mutex_lock(&state_lock,K_FOREVER);
 p=rf_rc;issued=status.relay.source_created_ns;expires=status.relay.source_expires_ns;
 until=status.service_until;
 live=status.active&&!status.closing&&!status.error&&status.follower_clock_valid&&
  now>=status.time_sampled_us&&now<until&&status.relay.root_identity&&status.root_boot&&
  !status.relay.held_time;
 out->root=status.relay.root_identity;out->boot=status.root_boot;
 out->source_epoch=status.source_epoch;out->train=status.relay.upstream_train;
 if(boundary)(void)boundary(context,R2_UI_READ_RC,false);
 (void)k_mutex_unlock(&state_lock);
 if(boundary&&!boundary(context,R2_UI_READ_RC,true))return false;
 if(!live||at.epoch!=p.epoch||at.tick>=p.until_tick||p.ppb< -300000||p.ppb>300000)return true;
 struct rc5_map m={.effective=p.effective,.anchor_tick=p.anchor_tick,.anchor_ns=p.anchor_ns,
  .ppb=p.ppb,.phase_ns=p.phase_ns};
 uint64_t ns,elapsed;
 if(!rc5_map_project(&m,at.tick,&ns,&elapsed)||ns<issued||ns>=expires||ns>INT64_MAX||
    (p.utc_offset>0&&ns>(uint64_t)(INT64_MAX-p.utc_offset))||
    (p.utc_offset<0&&ns<(uint64_t)(-(p.utc_offset+1))+1))return true;
 /* A bounded UI horizon clips the original physical/context and immutable
  * source expiry. It never materializes a new timing permission. */
 uint64_t room=(p.until_tick-at.tick)/16;
 if(room>250000)room=250000;
 if(until-now<room)room=until-now;
 uint32_t lo=0,hi=(uint32_t)room;
 while(lo<hi){uint32_t mid=lo+(hi-lo+1)/2;uint64_t future,dt;
  if(at.tick<=UINT64_MAX-(uint64_t)mid*16&&rc5_map_project(&m,at.tick+(uint64_t)mid*16,&future,&dt)&&future<expires)lo=mid;
  else hi=mid-1;
 }
 if(!lo)return true;
 int64_t phase=elapsed<UINT64_C(1000000000)?p.phase_ns:0;
 int64_t correction=(phase-p.ppb)*INT64_C(1000000000)/(INT64_C(1000000000)+p.ppb);
 *out=(struct r2_rf_clock_sample){.root=out->root,.boot=out->boot,.source_epoch=out->source_epoch,.train=out->train,
  .time_ns=(uint64_t)((int64_t)ns+p.utc_offset),.rate_ppb=(int32_t)correction,.fresh_until_us=now+lo,
  .available=true,.fresh=true,.utc=true,.rate_valid=true};
#else
 (void)at;(void)now;
#endif

 return true;
}
void r2_service_rf_clock(struct r2_rf_clock_sample *out,struct r2_capture at,uint64_t now){(void)ui_rf_copy(out,at,now,false,NULL,NULL);}
bool r2_service_rf_clock_try(struct r2_rf_clock_sample *out,struct r2_capture at,uint64_t now,r2_ui_read_boundary_fn boundary,void *context){return ui_rf_copy(out,at,now,true,boundary,context);}

/* Failure-only helper: keep the ordinary snapshot frame and healthy branch
 * unchanged. Clear the complete typed structure, including future/padding bytes,
 * without a library call or an automatic record-sized scratch object. */
static void __attribute__((noinline)) check_snapshot(struct r2_service_status *out){
  uint32_t word=(uint32_t)atomic_get(&first_check_site);
  uint16_t detail=(uint16_t)(word>>16)==out->rc_check_generation?r2_rc_check_recorded(word):0;
  if(r2_rc_check_site(-EIO,detail)){
    struct r2_transport_fault *f=&out->transport_fault;
    volatile unsigned char *zero=(volatile unsigned char *)f;
    for(unsigned i=0;i<sizeof *f;i++)zero[i]=0;
    f->error=-EIO;f->operation=R2_RC_CHECK_OPERATION;
    f->peer=r2_rc_check_site(-EIO,detail);f->host_detail=detail;
  }
}
static bool ui_snapshot_copy(struct r2_service_status *out,bool try_only,r2_ui_read_boundary_fn boundary,void *context){
  if(try_only){if(k_mutex_lock(&state_lock,K_NO_WAIT))return false;}
 else (void)k_mutex_lock(&state_lock,K_FOREVER);
  *out = status;
  if(boundary)(void)boundary(context,R2_UI_READ_RC,false);
 (void)k_mutex_unlock(&state_lock);
 if(boundary&&!boundary(context,R2_UI_READ_RC,true))return false;
  if (atomic_get(&fault)){
    out->error = atomic_get(&fault);
    if(out->error==-EIO)check_snapshot(out);
  }
  /* A preempted/mismatched metadata read is UNKNOWN; no timestamp is invented. */

 return true;
}
void r2_service_snapshot(struct r2_service_status *out){(void)ui_snapshot_copy(out,false,NULL,NULL);}
bool r2_service_snapshot_try(struct r2_service_status *out,r2_ui_read_boundary_fn boundary,void *context){return ui_snapshot_copy(out,true,boundary,context);}

void r2_dynamic_service_transport_snapshot(uint32_t out[13]) {
  k_mutex_lock(&state_lock, K_FOREVER);
  memcpy(out, transport_snapshot, sizeof transport_snapshot);
  k_mutex_unlock(&state_lock);
}
void r2_dynamic_service_gm_admission_snapshot(uint32_t out[7]) {
  k_mutex_lock(&state_lock, K_FOREVER);
  memcpy(out, gm_admission_diagnostic, sizeof gm_admission_diagnostic);
  k_mutex_unlock(&state_lock);
}
void r2_dynamic_service_connection_snapshot(uint32_t out[20]) {
  k_mutex_lock(&state_lock, K_FOREVER);
  memcpy(out, lt_diagnostic, sizeof lt_diagnostic);
  k_mutex_unlock(&state_lock);
}
void r2_dynamic_service_acquisition_snapshot(uint32_t out[20]) {
  k_mutex_lock(&state_lock, K_FOREVER);
  memcpy(out, acquisition_snapshot, sizeof acquisition_snapshot);
  k_mutex_unlock(&state_lock);
}
#include "rc_depth_display.h"
static uint64_t display_deadline(struct r2_capture now, bool valid, bool locked, bool admitted) {
  if (!status.rc_deep_display) {
#if defined(R2_LORA) && !defined(R2_PC_PROFILE)
    return display_hold_until(now, status.at, admitted);
#else
    (void)now;
    return 0;
#endif
  }
  if (!valid || !admitted || !parent_synced || !fit.valid || parent_ineligible ||
      parent_count0_at || holdover_expired || !current_origin.root ||
      timing.root_boot != current_origin.boot || timing.root_epoch != current_origin.epoch)
    return 0;
  uint64_t at = mono_us();
  struct r2_capture physical;
  if (!r2_capture_now(&physical) || physical.epoch != capture_epoch)
    return 0;
  return rc_depth_display_until(&local_clock, &timing, current_origin.issued,
      current_origin.expires, locked ? rc5_lock_limit(&timing) : RC_DEPTH_DISPLAY_AGE_US,
      discipline_at, physical.tick, at);
}
void r2_service_ui_logic(struct r2_ui_model *m,const struct r2_service_status *s) {
#ifdef R2_TZ_WIRE
  m->tz=s->tz;m->tz_until_us=s->tz_until_us;
#endif
  m->profile_supported = true;
  m->profile_rc = true;
  m->profile_switching = false;
  m->ble_active = s->active && !s->closing;
  m->root = 0;
  m->coordinator = m->standby = 255;
  m->precision = s->precision;
  if (s->rc_ui_rms_q4)
    m->precision.rms_ns = (s->rc_ui_rms_q4 + 8u) >> 4;
  memcpy(m->lamps, s->lamps, sizeof m->lamps);
  r2_ui_reception(m, &s->reception, mono_us());
  m->precision_beat_hz =
      s->active && !s->closing && !s->error && s->follower_clock_valid
          ? R2_PRECISION_HZ
          : 0;
  m->rx = s->rx;
  m->authenticated = s->authenticated;
  m->gm_capable = false;
  m->source_eligible = s->source_eligible;
  m->relay_selected = s->relay.selected;
  bool live = s->active && !s->error && !s->closing;
  bool locked = live && s->follower_clock_valid && s->precision.locked;
  bool publishing = locked && s->relay.active && s->relay.phase_admitted && s->relay.tx_corrections;
#ifdef R2_HT1
  m->time_relay_hops=s->relay.time_relay_hops;
  m->proximity.root=s->relay.root_identity;
  m->proximity.parent=s->relay.parent_identity;
  if(s->relay.role==1 && publishing)
    m->proximity.relay_depth=(uint8_t)(m->time_relay_hops+1);
#else
  m->time_relay_hops = parent_known ? routes.node[parent_index].depth : 0;
#endif
  m->relay_upstream = s->relay.parent;
  m->ble_deep_scope = s->rc_deep_display;
  m->boundary_clock = true;
  m->rc_source_held = s->relay.held_time;
  m->rc_update_age_ms = s->relay.update_age_ms;
  m->rc_source_age_ms = s->relay.source_age_ms;
  m->rc_serving_clients = publishing || (locked && r2_uc_serving_clients());
  m->ble_active = live;
  m->sync_attempt = live && s->relay.selected && !s->follower_clock_valid;
  m->scope_active = live && (s->serving || s->follower);
  m->role =
      m->scope_active ? (s->serving ? R2_UI_GM : R2_UI_FOLLOWER) : R2_UI_NO_ROLE;
  m->authenticated_gm = live && s->follower;
  m->gm_source_fresh = live && s->serving && m->clock.source_available;
  if (node) { /* Local GNSS remains a witness, never selected fallback. */
    m->clock.valid = false;
    m->coarse_valid = false;
    uint64_t until = s->rc_deep_display ? s->rc_display_hold_until : s->service_until;
    r2_ui_select_ble_time(m, s->follower_utc, s->time_sampled_us, mono_us(),
                          until, live && s->follower_clock_valid);
    m->ble_depth_estimate = s->rc_deep_display && !locked && m->ble_time_selected;
    uint64_t held_utc;uint32_t held_age;
    if(!s->rc_deep_display&&live&&hold_read(&held_utc,&held_age)){
      uint64_t at=mono_us();
      m->clock.utc_us=(int64_t)held_utc;m->clock.valid=true;
      uint64_t remaining=(uint64_t)(120000-held_age)*1000;
      m->ble_time_selected=true;m->ble_valid_until_us=at+(remaining<500000?remaining:500000);
      m->ble_local_holdover=!s->follower_clock_valid;
      m->rc_source_held=m->ble_local_holdover||held_age>=500;
      m->rc_update_age_ms=held_age;
    }
#ifdef R2_HT1
    uint64_t at=mono_us();
    if(!s->rc_deep_display&&live&&!m->ble_time_selected&&s->rc_coarse_ttl_us&&at>=s->time_sampled_us&&
       at-s->time_sampled_us<s->rc_coarse_ttl_us&&s->time_sampled_us<=UINT64_MAX-s->rc_coarse_ttl_us){
      m->coarse_valid=true;
      m->coarse_utc_us=s->display_coarse_utc;
      m->coarse_at_us=s->time_sampled_us;
      m->ble_valid_until_us=s->time_sampled_us+s->rc_coarse_ttl_us;
    }
#endif
  }
}
static bool ui_details_copy(struct r2_ui_model *m,const struct r2_service_status *s,bool try_only,r2_ui_read_boundary_fn boundary,void *context){
  uint64_t root,upstream;
  if(try_only){if(k_mutex_lock(&state_lock,K_NO_WAIT))return false;}
 else (void)k_mutex_lock(&state_lock,K_FOREVER);
  root=s->relay.root_identity;
  upstream=s->relay.parent_identity;
#ifdef R2_HT1
  if(m->proximity.peers)ht1_scan_copy(&ht1_sightings,m->proximity.peers,k_uptime_get_32());
#endif
  if(boundary)(void)boundary(context,R2_UI_READ_RC,false);
 (void)k_mutex_unlock(&state_lock);
 if(boundary&&!boundary(context,R2_UI_READ_RC,true))return false;
  r2_ui_identity_name(m->root_name,root,NULL);
  r2_ui_identity_name(m->upstream_name,upstream,NULL);

 return true;
}
void r2_service_ui_details(struct r2_ui_model *m,const struct r2_service_status *s){(void)ui_details_copy(m,s,false,NULL,NULL);}
bool r2_service_ui_details_try(struct r2_ui_model *m,const struct r2_service_status *s,r2_ui_read_boundary_fn boundary,void *context){return ui_details_copy(m,s,true,boundary,context);}

void r2_service_ui(struct r2_ui_model *m) {
  struct r2_service_status s;r2_service_snapshot(&s);
  r2_service_ui_logic(m,&s);
  r2_time_precision_snapshot(&m->pps_precision);
  r2_service_ui_details(m,&s);
}
int r2_service_relay(uint64_t session, uint32_t seconds, uint64_t arrival) {
  (void)session;
  (void)seconds;
  (void)arrival;
  return -ENOTSUP;
}
int r2_service_relay_cancel(uint64_t session) {
  (void)session;
  return -ENOTSUP;
}
int r2_service_name(const char *name) {
  if (!name || strlen(name) >= sizeof status.name)
    return -EINVAL;
  k_mutex_lock(&state_lock, K_FOREVER);
  snprintf(status.name, sizeof status.name, "%s", name);
  k_mutex_unlock(&state_lock);
  return 0;
}
uint32_t r2_service_stack_unused(void) {
#ifdef CONFIG_INIT_STACKS
  size_t unused;
  if (atomic_get(&started) && !k_thread_stack_space_get(&owner_thread, &unused))
    return unused;
#endif
  return UINT32_MAX;
}
uint32_t r2_radio_service_stack_unused(void) {
  return r2_service_stack_unused();
}

/* Main-only nonblocking release witness; no status/source mutation. */
bool r2_dynamic_service_ui_lock_probe(void){
 if(k_mutex_lock(&state_lock,K_NO_WAIT))return false;
 (void)k_mutex_unlock(&state_lock);return true;
}

/* Transition-only snapshots in this serialized owner. Values are cumulative
 * within its current logical scope; journal sequence/boot survives that scope.
 * RX counts authenticated selected-parent records, not RF packets. Absolute
 * ticks are copied, never subtracted here or treated as fresh permission. */
static void delivery_snapshot(unsigned transition,uint64_t tick) {
  struct r2_radio_capture_stats capture={0};
  r2_radio_capture_stats(&capture);
#ifdef R2_TIMING_DIAGNOSTICS
  if(transition==1){
    uint32_t flags=HT1_GAP_FLAGS(receiver,capture,delivery_capture_baseline);
    if(!timing.bound||tick>=timing.context_until)flags|=HT1_GAP_PERMISSION;
    r2_timing_event(R2_TIMING_HOLDOVER_EXPIRE,0,0,holdover_expiries,
                    (uint32_t)((tick-discipline_at)/16),flags);
  }
#endif
  unsigned pending=0;
  for(unsigned i=0;i<RC5_HISTORY;i++)pending+=timing.pending[i].used;
  struct delivery_detail {uint64_t peer;uint32_t a,b;};
  const struct delivery_detail scope[]={
    {last_rx,rx,wire_rejected},
    {timing.reference.completed_at,timing.accepted,timing.rejected},
    {timing.context_until,timing.evicted,pending},
    {tick,capture.invalid,capture.overflow},
    {current_origin.expires,local_clock.generation,capture_epoch},
    {delivery_discipline_tuple,delivery_discipline_rx,rx},
    {delivery_packet_tuple,delivery_packet_count,0},
    {delivery_correction_tuple[0],0,0},
    {delivery_correction_tuple[1],0,0},
    {delivery_origin_issued,0,0},
    {delivery_origin_expires,0,0},
  };
  for(unsigned i=0;i<sizeof scope/sizeof scope[0];i++)
    r2_timing_event(R2_TIMING_RC_DELIVERY,(int)transition,scope[i].peer,1+i,scope[i].a,scope[i].b);
  if(transition!=1&&transition!=3)return;
  const struct r2_radio_rx_stats *r=&capture.rx,*b=&delivery_capture_baseline.rx;
  const struct delivery_detail radio[]={
    {((uint64_t)r->armed<<32)|b->armed,r->completed,b->completed},
    {((uint64_t)r->aborted<<32)|b->aborted,r->no_done,b->no_done},
    {((uint64_t)r->bad_crc<<32)|b->bad_crc,r->malformed,b->malformed},
    {((uint64_t)r->overflow<<32)|b->overflow,r->no_address,b->no_address},
    {r->last_abort,capture.aborted,delivery_capture_baseline.aborted},
    {r->last_arm,capture.completed,delivery_capture_baseline.completed},
    {r->last_complete,r->last_arm_owner,r->last_abort_owner},
  };
  for(unsigned i=0;i<sizeof radio/sizeof radio[0];i++)
    r2_timing_event(R2_TIMING_RC_DELIVERY,(int)transition,radio[i].peer,12+i,radio[i].a,radio[i].b);
}

#ifdef R2_MHAT
#include "pps_loss.h"
/* Report the same fences on the pre-commit and regular publication paths.
 * Only the M-HAT's local pin can carry a gap or an RF quality dip. */
static void publish_leaf(struct r2_capture current,const struct r2_uc_clock *o){
  uint32_t gate=0;
  if(current.epoch!=capture_epoch)gate|=MHAT_CAPTURE;
  if(parent_ineligible||!timing.bound||current.tick>=timing.context_until||
     timing.root_boot!=current_origin.boot||timing.root_epoch!=current_origin.epoch)
    gate|=MHAT_CONTEXT;
  if(!o->valid){
    if(!rc_stream_settled(&stream_sample))gate|=MHAT_SETTLING;
    if(!parent_known||!parent_synced||parent_count0_at)gate|=MHAT_RF;
    if(holdover_expired||(o->estimate&&current.tick>=o->until_tick))gate|=MHAT_EXPIRED;
    if(!fit.valid||!o->estimate||!o->map.continuous)gate|=MHAT_FIT;
    /* Rounded age may reach HELD just before the nominal tick cutoff. */
    struct rc5_stamp st;
    if((!gate||gate==MHAT_SETTLING)&&rc5_clock_capture(&local_clock,&timing,current.tick,&st)&&
       st.state==RC5_HELD&&st.pll_tracking)gate|=MHAT_EXPIRED;
    /* A fresh local update may bypass only the rolling score. Require
     * all instantaneous receiver fences, including the full source lease. */
    if(gate==MHAT_SETTLING&&!precision_current_at(current.tick))gate|=MHAT_UNKNOWN;
    if(!gate)gate=MHAT_UNKNOWN;
  }
  mhat_publish(o,gate,stream_sample.count,stream_sample.total,current.tick);
}
#endif
#ifdef R2_USB_SOURCE_STREAM
static void prepare_offer(struct r2_capture activation,const struct r2_uc_clock *previous){
#ifdef R2_MHAT
  publish_leaf(activation,previous);
#else
  r2_usb_source_prepare(activation.tick,activation.epoch,previous);
#endif
}
#endif
static void usb_offer_now(void) {
#ifdef R2_USB_SOURCE_STREAM
  struct r2_capture current;
  if(!r2_capture_now(&current)){r2_usb_source_withdraw();return;}
  struct r2_uc_clock offered=clock_offer(current.tick);
#ifdef R2_MHAT
  publish_leaf(current,&offered);
#else
  r2_usb_source_publish(&offered);
#endif
  struct r2_capture after;
  if(r2_capture_now(&after)&&after.epoch==offered.capture_epoch)
    delivery_source_poll(&offered,after.tick);
#endif
}

static void snapshot_publish(struct r2_capture now) {
  struct rc5_stamp stamp = {0};
  bool valid = node && rc5_clock_read(&local_clock, &timing, now.tick, &stamp);
  ht1_permission_observe(now.tick);
  uint64_t utc = 0;
  if (valid) {
    if (stamp.ns > INT64_MAX)
      valid = false;
    else {
      int64_t ns = (int64_t)stamp.ns, off = current_origin.utc_offset;
      if ((off > 0 && ns > INT64_MAX - off) ||
          (off < 0 && (uint64_t)ns < (uint64_t)(-(off + 1)) + 1))
        valid = false;
      else
        utc = (uint64_t)(ns + off) / 1000;
    }
  }
#ifdef R2_HT1
  uint64_t coarse_utc=0;
  uint64_t coarse_at=valid?0:mono_us();
  uint32_t coarse_ttl=valid?0:ht1_coarse_sample(now,&coarse_utc);
#endif
  uint8_t lamps[8];
  r2_ble_lamps(lamps, mono_us());
  bool locked = valid && precision_synced_at(now.tick);
  uint32_t advertising_flags=(lt_server?1u:0u)|(lt_paused?2u:0u)|
      (lt_advertising?4u:0u)|(locked?8u:0u)|
      (running?16u:0u)|(r2_uc_advertising()?32u:0u);
#ifdef R2_MHAT
  if (scanning)
    advertising_flags |= mhat_management_scan ? 64u : 128u;
#endif
  static uint32_t previous_advertising_flags=UINT32_MAX;
  if(advertising_flags!=previous_advertising_flags){
    previous_advertising_flags=advertising_flags;
    r2_timing_event(R2_TIMING_RC_ADVERTISING,0,self_identity,
        advertising_flags,RC_DISCOVERY_ADV_INTERVAL,gate_evidence(&stamp,valid));
  }
  k_mutex_lock(&state_lock, K_FOREVER);
#ifdef R2_RC_AGE_SHADOW
  for (unsigned i = 0; i < RC_TRIAL_COUNT; ++i)
    age_view[i] = age_trial[i].stats;
  recovery_publish();
#endif
  memcpy(status.lamps, lamps, sizeof lamps);
  const uint32_t control[13] = {lt_requests,
                                lt_responses,
                                lt_bindings,
                                lt_initiations,
                                lt_disconnects,
                                lt_rejects,
                                lt_adv_recoveries,
                                lt_phase,
                                lt_conn != NULL,
                                advertising_flags,
                                cap_received,
                                cap_authenticated,
                                cap_usable};
  memcpy(transport_snapshot, control, sizeof control);
  uint64_t selected = parent_known ? routes.node[parent_index].id : 0;
  uint64_t age = sync_started && mono_us() >= sync_started
      ? (mono_us() - sync_started) / 1000 : 0;
  struct rc_stream_row *quality = rc_stream_find(&stream_history, selected, parent_relay, mono_us());
  unsigned entries = 0;
  for (unsigned i = 0; i < RC_STREAM_CAPACITY; i++) entries += stream_history.row[i].id != 0;
  uint32_t retry = quality && rc_stream_blocked(&stream_history, selected, parent_relay, mono_us())
      ? quality->retry_at - (uint32_t)(mono_us() / 1000000) : 0;
  const uint32_t acquisition[20] = {4, (uint32_t)selected,
      (uint32_t)(selected >> 32), age > UINT32_MAX ? UINT32_MAX : (uint32_t)age,
      sync_cancels, (uint32_t)sync_close_error, creating, parent_synced,
      upstream_admitted(now.tick), sync_terms, sync_term_reason, sync_term_ms,
      entries, sizeof stream_history + sizeof stream_sample,
      quality && quality->usable_samples ? quality->usable : UINT32_MAX,
      quality && quality->delivery_samples ? quality->delivery : UINT32_MAX,
      quality ? quality->usable_samples : 0, quality ? quality->delivery_samples : 0,
      quality ? quality->failures : 0, retry};
  memcpy(acquisition_snapshot, acquisition, sizeof acquisition);
  for (unsigned i = 0; i < routes.count && i < 4; i++)
    status.identities[i] = routes.node[i].id;
  status.self = node < 4 ? node : 3;
  if (node >= 4)
    status.identities[status.self] = self_identity;
  status.at = mono_us();
#ifdef R2_TZ_WIRE
  status.tz=r2_tz_current(&coarse_tz,mono_us());
  status.tz_until_us=coarse_tz.until_us;
#endif
  status.cycles++;
  status.rx = rx;
  status.authenticated = timing.accepted;
  status.rejected = wire_rejected + timing.rejected;
  status.serving = false;
  status.follower = node && valid;
  status.follower_clock_valid = valid;
#ifdef RC_LOCAL_MESH
  if (valid) {
    mesh_trial.until=mono_us()+RC_STREAM_RELAY_LOSS_US;
    mesh_trial.request=0;
  }
#endif
  status.follower_utc = utc;
  status.time_sampled_us = status.at;
#ifdef R2_HT1
  /* Leave display_coarse_valid to the GM backend's GNSS-aid contract. */
  uint64_t coarse_age=status.at>=coarse_at?status.at-coarse_at:UINT64_MAX;
  if(coarse_age<coarse_ttl&&coarse_utc<=(uint64_t)INT64_MAX-coarse_age){
    status.display_coarse_utc=coarse_utc+coarse_age;
    status.rc_coarse_ttl_us=coarse_ttl-(uint32_t)coarse_age;
  }else{
    status.display_coarse_utc=0;
    status.rc_coarse_ttl_us=0;
  }
#endif
  status.source_epoch = current_origin.epoch;
  status.root_boot = current_origin.boot;
  status.source_frame_ns = current_origin.frame;
  uint64_t remaining = valid && now.tick >= discipline_at &&
                               now.tick - discipline_at < local_clock.hold_ticks
                           ? local_clock.hold_ticks - (now.tick - discipline_at)
                           : 0;
  status.service_until = valid && status.at <= UINT64_MAX - remaining / 16
                             ? status.at + remaining / 16
                             : 0;
  status.rc_deep_display = upstream_path.depth >= 2;
  status.rc_display_hold_until = display_deadline(now, valid, locked, acquisition[8]);
  status.authority_until = status.service_until;
  status.source_eligible = false;
  status.peer_delivery_confirmed = lt_responses > 0;
  status.service_receipts = lt_bindings;
  status.rc_ui_rms_q4 = rc_ui_rms_update(status.rc_ui_rms_q4, fit_rms,
      valid && fit_rms_valid, status.precision.accepted != timing.accepted);
  status.precision.accepted = timing.accepted;
  status.precision.rejected = status.rejected;
  status.precision.map_valid = valid;
  status.precision.authorized = locked;
  status.precision.locked = locked;
  status.precision.fit_valid = fit.valid;
  status.precision.samples = fit.count;
  status.reception = delivery.view;
  status.precision.rms_valid = valid && fit_rms_valid;
  status.precision.rms_ns = fit_rms;
  status.precision.drift_valid = fit.valid;
  status.precision.drift_ppb = fit.ppb;
  status.precision.trim_ppb =
      local_clock.count ? local_clock.map[(local_clock.head + 3) % 4].ppb : 0;
  status.precision.correction_age_valid = valid;
  status.precision.correction_age_ms = stamp.age_us / 1000;
  status.relay.selected = parent_known && timing.bound && !parent_ineligible &&
                          now.tick < timing.context_until;
  status.relay.active = running;
  status.relay.parent = parent_index;
  status.relay.accepted = timing.accepted;
  status.relay.tx_corrections = tx;
  uint64_t update_ms =
      timing.reference.valid && now.tick >= timing.reference.completed_at
          ? (now.tick - timing.reference.completed_at) / 16000
          : UINT64_MAX;
  uint64_t source_ms = valid && stamp.ns >= current_origin.issued
                           ? (stamp.ns - current_origin.issued) / 1000000
                           : UINT64_MAX;
  status.relay.update_age_ms =
      update_ms > UINT32_MAX ? UINT32_MAX : (uint32_t)update_ms;
  status.relay.source_age_ms =
      source_ms > UINT32_MAX ? UINT32_MAX : (uint32_t)source_ms;
  status.relay.held_time = valid && stamp.ns >= current_origin.expires;
  status.relay.root_identity = valid ? current_origin.root : 0;
  status.relay.parent_identity =
      status.relay.selected ? routes.node[parent_index].id : 0;
  status.relay.root_boot = current_origin.boot;
  status.relay.source_epoch = current_origin.epoch;
  status.relay.source_created_ns = current_origin.issued;
  status.relay.source_expires_ns = current_origin.expires;
  status.relay.source_frame_ns = current_origin.frame;
  status.relay.upstream_train = timing.parent_train;
  status.relay.train = train;
  status.relay.map_generation = stamp.generation;
  status.relay.root = 0;
  status.relay.deep_hold = local_clock.hold_ticks == RC7_DEEP_HOLD_TICKS;
  status.relay.role = routes.node[node].transmitter ? 1 : 2;
  status.relay.phase_ns = phase;
  status.relay.target_ns = slot_target_ns;
  status.relay.error_ns = slot_phase_error();
  status.relay.phase_admitted = phase_admitted;
  status.relay.upstream_recoveries = upstream_recoveries;
  status.relay.sync_creating = creating;
  status.relay.sync_active = parent_synced;
  status.relay.phase_acquiring = lt_acquiring;
  status.relay.quiet = false;
  status.relay.slot = routes.node[node].slot;
  status.relay.slot_scans = slot_state.scans;
  status.relay.slot_scan_verified = slot_state.verified;
  status.relay.slot_scan_failures = slot_state.scan_failures;
  status.relay.slot_scan_owned_us = slot_state.scan_owned_total_us;
  status.relay.slot_changes = slot_state.changes;
  status.relay.slot_rollbacks = slot_state.rollbacks;
  status.relay.slot_busy = slot_state.busy;
  status.relay.slot_requests = slot_requests;
  status.relay.client_quiet_faults = client_quiet_faults;
  status.relay.retries = restarts;
  status.relay.start_delay_ticks = start_delay;
  status.relay.publish_ticks = publish_ticks;
  status.relay.stale_tx = stale_tx;
  status.relay.discipline_gap_max_ticks = discipline_gap_max;
  status.relay.holdover_expiries = holdover_expiries;
  status.relay.holdover_recoveries = holdover_recoveries;
  status.relay.reservation_max_us = reservation_max;
  status.relay.prepare_max_us = prepare_max;
  status.relay.rx_window_max_us = window_max;
  status.relay.correction_age_ms = stamp.age_us / 1000;
  status.relay.map_valid = valid;
  status.relay.utc_us = utc;
  status.relay.bound_ns = RC5_UNKNOWN;
  ht1_observe_publish();
#ifdef R2_LORA
  rf_clock_publish(now,status.precision.locked,&stamp);
#endif
  k_mutex_unlock(&state_lock);
}
