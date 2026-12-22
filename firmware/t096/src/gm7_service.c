#ifdef R2_COMMON_IMAGE
#include "mesh_boot.h"
#endif
#include "bounded_json.h"
#include "console_formats.h"
/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
 * Normal GM owner. RC7 remains in its separate unchanged backend. */
#include "gm7_service.h"
#include "../protocol/gm7_bridge.h"
#include "../protocol/gm7_phase.h"
#include "ble_service.h"
#include "rf_clock.h"
#include "ble_transport.h"
#include "capture.h"
#include "cleanup_budget.h"
#include "gm7_clock.h"
#include "gm7_controller.h"
#include "gm7_source.h"
#include "gm7_timing.h"
#include "gm_diagnostics.h"
#include "gnss_diagnostics.h"
#include "health.h"
#include "group_admission.h"
#include "lora_service.h"
#include "owner_budget.h"
#include "radio_service.h"
#include "rc_shadow.h"
#include "role_announcement.h"
#include "runtime_profile.h"
#include "time_service.h"
#include "timing_events.h"
#ifdef R2_TZ_WIRE
#define GM7_DIAG_PROTOCOL "GM7v4+S2+C1+TZ1"
#else
#define GM7_DIAG_PROTOCOL "GM7v3+S2+C1"
#endif
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/sys/atomic.h>
#define R2_LOCK_UNIT 2u
#include "health_lock.h"
static struct gm7_owner owner;
#ifdef R2_LORA_PASSIVE_SLOW
#include "build_identity.h"
#include "../protocol/lora_gm_admission.h"
static uint32_t lora_admitted_epoch;
#endif
#ifdef R2_TZ_WIRE
static struct r2_tz_lease coarse_tz;
#ifdef R2_TZ_AUTO
#include "time_zone_config.h"
#endif
#endif
static struct gm7_scheduler scheduler;
/* Descriptive publication only; until is conservatively converted kernel time.
 * Original sender sample/durations are never incremented by a receiver. */
static struct {
  struct gm7_reported_role report;
  uint64_t identity, boot;
  bool valid, current;
  uint8_t state, kind;
  int16_t admission_rc;
} peer_display[GM7_PEERS];
enum { PEER_HEARD=1, PEER_FRESH=2, PEER_ELIGIBLE_CLAIM=4, PEER_TIMING=8,
       PEER_ROLE_REPORT=16 };
static struct {
  struct r2_clock_view view;
  int64_t translated_utc_us, translated_at_us, last_pps, last_rmc, last_rmc_utc,
      last_pair_edge, last_pair_utc;
  uint32_t translated_epoch;
  bool stopped, fatal, pps_established;
} input;
/* One retained delivered coordinate; raw GNSS remains in the time owner and
 * input metadata. Promotion never becomes evidence of GNSS eligibility. */
static struct r2_source_clock functional_source;
static bool promoted_valid, takeover_preparing;
static uint64_t takeover_bound, promoted_pps, phase_step_at;
static struct {
  uint64_t identity[2];
  uint8_t address[2][6];
  uint32_t map_bound_us;
} roster;
/* GM publication only. The public compatibility snapshot is constructed on
 * read; unused RC/retired coordinator fields consume no persistent GM RAM. */
static struct {
#ifdef R2_TZ_WIRE
  struct r2_tz tz;uint64_t tz_until_us;
#endif
  struct r2_supervision supervision;
  struct r2_transport_fault transport_fault;
  struct r2_radio_precision_view precision;
  struct r2_link_quality_view reception;
  struct r2_clock_quality quality;
  uint64_t at, profile_incarnation, group_id, root_boot, follower_utc,
      time_sampled_us, source_frame_ns, service_until, authority_until,
      display_coarse_utc, display_coarse_at, close_deadline, closed_at,
      deadline;
  uint64_t identities[2];
  uint32_t key_epoch, admission_ms, hot_refusal, source_epoch,
      local_source_epoch, rx, authenticated, rejected, drops, errors, backlog,
      cycles, worker_max_us, profile_changes;
  unsigned root;
  int error;
  char name[25];
  uint8_t lamps[8];
  bool serving, hot_ready, gm_cold, gm_capable, source_eligible, follower,
      follower_clock_valid, display_coarse_valid, closed, active, closing,
      configured, normal, profile_pending;
} status;
static struct {
  uint64_t nominee, nominee_boot;
  uint32_t published_generation, expected_generation, requested_ms;
  int16_t result;
  bool pending;
} yield_request;
_Static_assert(sizeof(yield_request)==32,"One bounded owner request");
static struct r2_group_config group;
/* Service worker owns writes. Publish a coherent USB snapshot under lock. */
static struct status_trace {
  uint32_t queued, completed, failed, sequence, flags, rejected;
} status_tx;
static struct {
  uint64_t birth, founder, term, active, active_boot, at;
  uint64_t preferred_hot,preferred_hot_boot,hot_confirmation_until;
  uint64_t previous_hot, previous_hot_boot, hot_changed_at;
  uint32_t hot_changes, hot_change_reason, hot_hold_ms;
  uint32_t peer_evictions;
  uint32_t hot_ms, active_ms, pps_ms, reason;
  uint16_t blockers;
  uint8_t role, known;
  uint8_t flags; /* Reserved, failed, functional UTC and physical source. */
  uint8_t event_queued, event_completed, event_failed, event_unsent;
  uint8_t reservation_stage;
  int16_t reservation_rc;
  uint32_t reservation_failures;
  uint32_t time_rejects;
  uint32_t missed_bounds; /* Latency observation, never precision qualification. */
  struct status_trace status;
  uint32_t nominee_sequence, nominee_flags, nominee_age_ms;
} diagnostic;
_Static_assert(sizeof(diagnostic) == 192, "Coherent observational nominee/counter snapshot");
enum {
  RESERVE_ADMITTED = 1,
  RESERVE_CONTROL,
  RESERVE_SCHEDULER,
  RESERVE_NATIVE,
  RESERVE_COMPLETE,
  RESERVE_EXPIRED
};
/* CPU construction lead only. Actual RF windows and native>=3ms admission
 * remain unchanged; packet sample/horizon are never moved after construction.
 */
#define CONTROL_PREPARE_US 100000u
static struct {
  uint64_t sequence;
  /* Bounded negative-only phase lease; occupies existing alignment padding. */
  uint32_t phase_sample_ms;
  uint8_t queued, completed, failed;
} event_evidence;
_Static_assert(sizeof(event_evidence) == 16, "Retain event evidence storage");

static uint64_t identity, boot, close_until, primary_frame = UINT64_MAX,
                                             status_cycle = UINT64_MAX,
                                             diag_frame = UINT64_MAX;
static atomic_t management_rx, management_mac, management_accepted;
_Static_assert(sizeof(atomic_t) == sizeof(uint32_t),
               "Management counters retain storage");
/* Single owner updates; console readers use atomic loads, not a reader-only
 * mutex. Saturation preserves evidence across runtime role transitions. */
static void management_count(atomic_t *counter) {
  uint32_t value = (uint32_t)atomic_get(counter);
  if (value != UINT32_MAX)
    atomic_set(counter, (int32_t)(value + 1));
}
static uint32_t clock_epoch, event_generation, overflow_seen, reset_generation,
    last_phase, last_enclosure;
static bool phase_known, stop_begun;
static uint8_t own_address[6];
static char name[25];
static bool configured, started, used, transport_stopped, scan_aligned,
    resource_fault;
static atomic_t stopping, busy;
static bool resuming;
static uint64_t resume_boot;
static int start(uint64_t, uint32_t);
K_SEM_DEFINE(supervise_requested, 0, 1);
K_THREAD_STACK_DEFINE(supervisor_stack, 2048);
static struct k_thread supervisor_thread;
static void supervisor_owner(void *a, void *b, void *c) {
  (void)a;
  (void)b;
  (void)c;
  for (;;) {
    (void)k_sem_take(&supervise_requested, K_FOREVER);
    r2_service_supervise();
  }
}
K_MUTEX_DEFINE(lock);
#if defined(R2_GM7_NATIVE) && defined(R2_RC_PROFILE)
#include "rc_mesh.h"
static uint64_t discovered_group;
uint64_t r2_gm7_mesh_request(void) {
  (void)k_mutex_lock(&lock, K_FOREVER);
  uint64_t mesh = atomic_get(&stopping) ? 0 : discovered_group;
  (void)k_mutex_unlock(&lock);
  return mesh;
}
#endif
K_THREAD_STACK_DEFINE(owner_stack, 8192);
static struct k_work_q owner_queue;
static uint64_t kernel_now(void) {
  return k_ticks_to_us_floor64(k_uptime_ticks());
}
static int read_bridge(struct gm7_bridge *b) {
  /* Single-core, no zero-latency IRQs: pair the software clocks without a
   * scheduler/IRQ gap or a competing CC2 capture. The HF reader is bounded,
   * read-only and never waits/requests a clock. Restore even a nested key
   * before validating the unchanged100us enclosure; real domain faults still
   * fail. */
  unsigned int key = irq_lock();
  b->kernel_lo = kernel_now();
  int result = r2_gm7_clock_sample(&b->hf, &b->epoch);
  if (!result)
    b->kernel_hi = kernel_now();
  irq_unlock(key);
  if (result)
    return result;
  if (b->kernel_hi < b->kernel_lo)
    return -ESTALE;
  return gm7_bridge_valid(*b) ? 0 : -EAGAIN;
}
static bool bridge(struct gm7_bridge *b) {
  return !read_bridge(b);
}
/* An unavailable bracket grants no new timing work. Preserve the existing
 * owner's deadlines and retry on its next cycle unless the capture driver
 * has faulted or a different counter generation was actually observed. */
static int active_bridge(struct gm7_bridge *b) {
  b->epoch = 0;
  int result = read_bridge(b);
  if ((b->epoch && b->epoch != clock_epoch) || r2_capture_error())
    return -ESTALE;
  return result;
}
static bool continue_bridge(struct gm7_bridge *b) {
  int result = active_bridge(b);
  if (result == -ESTALE)
    resource_fault = true;
  return !result;
}
static uint64_t hf_read(void *context) {
  (void)context;
  uint64_t now;
  uint32_t epoch;
  return r2_gm7_clock_now(&now, &epoch) && epoch == clock_epoch ? now
                                                                : UINT64_MAX;
}

static bool reservation_fence(void *context) {
  (void)context;
  r2_gm7_controller_cancel(0);
  const struct gm7_job *j = &scheduler.job[GM7_PRIMARY];
  return j->state != GM7_JOB_EMPTY &&
         r2_gm7_controller_exposed(GM7_PRIMARY, j->ticket);
}
static void fence(unsigned reason, uint64_t now) {
#ifdef R2_LORA_PASSIVE_SLOW
  lora_admitted_epoch=0;r2_lora_gm_admission(false,0,false,0,0);
#endif
  gm7_owner_withdraw(&owner, reason, now);
  gm7_scheduler_cancel_positive(&scheduler, now);
  r2_gm7_controller_cancel(now);
#ifdef R2_BLE_CAUSAL_EVENTS
  r2_radio_service_gm7_withdraw_cause(reason,owner.event_generation);
#else
  r2_radio_service_withdraw();
#endif
}
static __attribute__((noinline)) int source_read(struct gm7_source *s,
                                                  struct r2_source_clock *map,
                                                  struct r2_clock *clock,
                                                  struct gm7_bridge *b) {
  (void)k_mutex_lock(&lock, K_FOREVER);
  memset(clock, 0, sizeof *clock);
  clock->view = input.view;
  clock->translated_utc_us = input.translated_utc_us;
  clock->translated_at_us = input.translated_at_us;
  clock->translated_epoch = input.translated_epoch;
  clock->last_pps = input.last_pps;
  clock->last_rmc = input.last_rmc;
  clock->last_rmc_utc = input.last_rmc_utc;
  clock->last_pair_edge = input.last_pair_edge;
  clock->last_pair_utc = input.last_pair_utc;
  clock->stopped = input.stopped;
  clock->fatal = input.fatal;
  clock->pps_established = input.pps_established;
  *map = functional_source;
  /* Main may publish a PPS/UTC sample after the cycle's earlier bridge. Pair
   * processing time after this coherent copy so fresh input is not evaluated
   * as future. Its original timestamps and freshness horizons stay unchanged.
   * Return the same bridge for subsequent source/owner decisions. */
  struct gm7_bridge fresh;
  int result = active_bridge(&fresh);
  if (!result)
    *b = fresh;
  (void)k_mutex_unlock(&lock);
  if (result == -ESTALE)
    resource_fault = true;
  if (result)
    return result;

  if (clock->view.mono_us >= 0 &&
      b->kernel_hi >= (uint64_t)clock->view.mono_us) {
    uint64_t elapsed = b->kernel_hi - (uint64_t)clock->view.mono_us;
    int64_t *ages[4] = {&clock->view.gps_age_us, &clock->view.pps_age_us,
                        &clock->view.gga_age_us, &clock->view.rx_age_us};
    for (unsigned i = 0; i < 4; i++)
      if (*ages[i] >= 0 && elapsed <= (uint64_t)(INT64_MAX - *ages[i]))
        *ages[i] += (int64_t)elapsed;
    clock->view.mono_us = (int64_t)b->kernel_hi;
  }
  struct r2_capture current = {0};
  bool captured = r2_capture_now(&current) && current.epoch == b->epoch;
  result = gm7_source_snapshot(s, clock, map, current, b->kernel_hi);
  if (result)
    return result;
#ifdef R2_LORA_PASSIVE_SLOW
  if(identity==(uint64_t)R2_LORA_TRANSMITTER_FACTORY)s->quality.priority1=1;
  else if(identity==(uint64_t)R2_LORA_BACKUP_TRANSMITTER_FACTORY)s->quality.priority1=2;
#endif
  uint64_t until = 0, pps = 0;
  bool live = gm7_bridge_to_hf(*b, s->until_us, &until);
  if (s->pps_healthy && !gm7_bridge_past(*b, s->pps_at, &pps))
    s->pps_healthy = false;
  s->until_us = live ? until : 0;
  s->pps_at = pps;
  s->physical_ready &= captured && live;
  /* Physical UTC was evaluated at this capture, not at the earlier software
   * bridge. A coarse fallback instead belongs to the original kernel sample. */
  s->sampled_us = s->physical_ready ? current.tick / 16 : b->hf;
  s->gnss_healthy &= live;
  return 0;
}
static bool source_phase(const struct gm7_source *s, struct gm7_bridge b,
                         uint64_t *utc) {
  if (!s->utc_available || s->sampled_us > b.hf ||
      s->utc_us > UINT64_MAX - (b.hf - s->sampled_us))
    return false;
  *utc = s->utc_us + b.hf - s->sampled_us;
  return gm7_utc_valid(*utc);
}
/* Root UTC and the local HF coordinate meet only through an actual selected
 * G1 delivered map. Receipt-origin ANN timestamps never become phase evidence. */
static bool phase_at(const struct r2_gm7_timing *t, struct gm7_bridge b,
                     uint64_t *utc, uint32_t *width) {
  int64_t relative;
  if (!t->retained || t->counter_epoch != b.epoch || !t->map.valid ||
      t->utc_offset_ns < 0 || !r2_servo_mapped(&t->map, b.hf * 16, &relative) ||
      relative < 0 || relative > INT64_MAX - t->utc_offset_ns ||
      t->phase_enclosure_us > 8000)
    return false;
  *utc = (uint64_t)(relative + t->utc_offset_ns) / 1000;
  *width = t->phase_enclosure_us;
  return true;
}
/* An original physical phase may place already immutable negative copies
 * after eligibility disappears. It never supplies UTC, positive authority or
 * source permission. The owner last-processing64 proves a bounded polling gap;
 * modulo32 ms is used only within this <=1s lease, never as a wrap extender.
 * Expiry retires the cache even when no negative event is pending. */
static bool negative_phase(struct gm7_bridge b, uint64_t *base,
                           uint32_t *enclosure) {
  if (!phase_known)
    return false;
  uint32_t elapsed_ms =
      (uint32_t)(b.hf / 1000) - event_evidence.phase_sample_ms;
  if (b.epoch != clock_epoch || b.hf < owner.now ||
      b.hf - owner.now > 1000000 || elapsed_ms >= 1000) {
    phase_known = false;
    return false;
  }
  /* Cached floor(ms) and current floor(ms) give outward age <(delta+1)ms.
   * Include CPU preparation lead plus the4ms complete-event endpoint. */
  uint32_t end_age = (elapsed_ms + 1) * 1000 + CONTROL_PREPARE_US + 4000;
  if (end_age > 1000000)
    return false;
  uint32_t growth = (end_age + 4999) / 5000;
  if (last_enclosure > 2000 || growth > 2000 - last_enclosure) {
    phase_known = false;
    return false;
  }
  *enclosure = last_enclosure + growth;
  *base = (b.hf / GM7_FRAME_US) * GM7_FRAME_US + last_phase;
  if (*base > b.hf && *base >= GM7_FRAME_US)
    *base -= GM7_FRAME_US;
  return true;
}
static bool promoted_reservation_current(struct gm7_bridge b,
    const struct gm7_source *source) {
  return promoted_valid && takeover_preparing &&
      owner.armed && owner.reserved && !owner.serving &&
      b.hf <= owner.reserved_end && takeover_bound &&
      b.hf >= owner.selected_contact &&
      b.hf-owner.selected_contact < GM7_ARM_RETAIN_US &&
      owner.selected.hot == identity && owner.selected.hot_boot == boot &&
      gm7_scope_same(owner.preparation.scope,owner.scope) &&
      owner.reserved_scope.active == identity && owner.reserved_scope.boot == boot &&
      owner.reserved_scope.birth == owner.scope.birth &&
      owner.reserved_scope.founder == owner.scope.founder &&
      owner.reserved_scope.source_gen == source->source_gen &&
      owner.reserved_scope.capture_gen == source->capture_gen &&
      owner.now <= b.hf && b.hf <= UINT64_MAX/16 &&
      source->physical_ready && source->gnss_healthy && source->pps_healthy;
}
static void preparation(struct gm7_preparation *p, struct gm7_bridge b,
                        const struct r2_gm7_timing *t) {
  *p = (struct gm7_preparation){.correction_age_us = UINT32_MAX,
                                .phase_enclosure_us = UINT32_MAX,
                                .retained_enclosure_us = UINT32_MAX};
  if (!owner.scope.active || owner.scope.active == identity ||
      t->scope.root_identity != owner.scope.active ||
      t->scope.boot != owner.scope.boot ||
      t->scope.source_epoch != owner.scope.timing_epoch ||
      t->scope.publication_epoch != owner.scope.train ||
      t->capture_gen != owner.scope.capture_gen || t->counter_epoch != b.epoch)
    return;
  p->scope = owner.scope;
  p->shadow_gen = t->shadow_gen;
  p->map_valid = t->view.map_valid;
  p->fit_valid = t->view.fit_valid;
  p->locked = t->view.locked;
  if (t->last_correction && b.hf * 16 >= t->last_correction)
    p->correction_age_us = (uint32_t)((b.hf * 16 - t->last_correction) / 16);
  uint64_t utc;
  uint32_t width;
  if (phase_at(t, b, &utc, &width)) {
    p->phase_available = width <= 2000;
    p->phase_enclosure_us = width;
    p->retained_prediction = true;
    p->retained_enclosure_us = width;
    if (owner.selected.yield_utc_us && owner.selected.yield_utc_us >= utc &&
        owner.selected.yield_utc_us - utc < 1000000) {
      uint64_t delta = owner.selected.yield_utc_us - utc;
      p->yield_sequence = owner.selected.sequence;
      p->yield_before_us = b.hf + delta;
      if (p->yield_before_us >= width)
        p->yield_before_us -= width;
      else
        return;
      p->yield_after_us = b.hf + delta + width;
      p->yield_phase_valid = width <= 2000;
    }
  }
}
static struct gm7_window window(uint64_t nominal, uint32_t enclosure) {
  return (struct gm7_window){.nominal = nominal,
                             .latest_start = nominal + 2000,
                             .latest_end = nominal + 4000,
                             .enclosure_us = enclosure,
                             .channel = 37,
                             .physical = true};
}
static void reservation_note(unsigned stage, int rc, bool failed) {
  (void)k_mutex_lock(&lock, K_FOREVER);
  diagnostic.reservation_stage = (uint8_t)stage;
  diagnostic.reservation_rc = rc < INT16_MIN   ? INT16_MIN
                              : rc > INT16_MAX ? INT16_MAX
                                               : (int16_t)rc;
  if (failed && diagnostic.reservation_failures != UINT32_MAX)
    ++diagnostic.reservation_failures;
  (void)k_mutex_unlock(&lock);
}
static void reservation_fail(uint64_t nominal, uint64_t sequence,
                             unsigned stage, int rc, bool exposed,
                             uint64_t now) {
  if (!owner.reserved || owner.reserved_nominal != nominal ||
      owner.reserved_sequence != sequence)
    return;
  reservation_note(stage, rc, true);
  /* Cancellation fences native work before checking possible AUX exposure. */
  r2_gm7_controller_cancel(now);
  gm7_owner_reservation_failed(&owner, exposed, now);
  gm7_scheduler_cancel_positive(&scheduler, now);
}
static int queue_at(unsigned slot, const struct gm7_packet *p,
                    struct gm7_window w, uint64_t deadline,
                    uint64_t request_utc, struct gm7_bridge b) {
#ifdef R2_TZ_AUTO
  /* Snapshot at encoding, including immutable negative-event copies. Only
   * metadata changes; event sequence/UTC/scope and reservation remain intact. */
  struct gm7_packet local=*p;
  if(p->kind<=GM7_WITHDRAW){
    local.body.control.tz=r2_time_tz_at(b.kernel_hi,p->body.control.sent_utc_us,
      gm7_utc_valid(p->body.control.sent_utc_us));
    p=&local;
  }
#endif
  bool first = slot == GM7_PRIMARY && owner.reserved &&
               owner.reserved_nominal == w.nominal && p->kind == GM7_ANNOUNCE &&
               owner.reserved_sequence == p->body.control.sequence;
  uint64_t ticket;
  int rc =
      gm7_scheduler_submit(&scheduler, slot, p, &group, w,
                           owner.source.until_us, deadline, 0, b.hf, &ticket);
  if (rc) {
    if (first)
      reservation_fail(w.nominal, p->body.control.sequence, RESERVE_SCHEDULER,
                       rc, false, b.hf);
    return rc;
  }
  if (owner.event.valid &&
      p->body.control.sequence == owner.event.packet.body.control.sequence &&
      (p->kind == GM7_WITHDRAW ||
       (p->kind == GM7_ANNOUNCE && (p->flags & GM7_YIELD)))) {
    if (event_evidence.sequence != p->body.control.sequence) {
      event_evidence.queued = event_evidence.completed = event_evidence.failed =
          0;
      event_evidence.sequence = p->body.control.sequence;
    }
    ++event_evidence.queued;
  }
  rc = r2_gm7_controller_submit(slot, &scheduler, own_address, b.hf);
  if (rc) {
    if (first)
      reservation_fail(w.nominal, p->body.control.sequence, RESERVE_NATIVE, rc,
                       false, b.hf);
    gm7_scheduler_abort(&scheduler, slot, ticket, b.hf);
    if (!r2_gm7_controller_drain(slot, b.hf)) {
      if (event_evidence.sequence == scheduler.job[slot].sequence)
        ++event_evidence.failed;
      gm7_scheduler_release(&scheduler, slot, ticket, true, b.hf);
    }
  } else if (first)
    reservation_note(RESERVE_NATIVE, 0, false);
  return rc;
}
static int queue(unsigned slot, const struct gm7_packet *p, struct gm7_window w,
                 uint64_t deadline, struct gm7_bridge b) {
  return queue_at(slot, p, w, deadline, 0, b);
}
/* Ordinary visibility can use the local functional PPS phase while the
 * remote matcher acquires. It does not qualify precision or HOT takeover. */
static void ordinary_controls(struct gm7_bridge b,uint64_t frame_start,
                               uint64_t frame,uint32_t enclosure) {
    /* Prepare current or next aligned frame up to100ms ahead. Native ticker
     * execution retains the original RF windows; owner polling need not hit a
     * four-ms construction interval or wait for primary completion. */
    for (unsigned look=0;look<2;look++) {
      uint64_t control_frame=frame+look;
      uint64_t control_base=frame_start+look*GM7_FRAME_US;
      uint64_t cycle=control_frame/8;
      uint32_t offset;
      if (!owner.serving && !owner.reserved && cycle!=status_cycle &&
          !gm7_status_offset(&offset,identity,boot,cycle,
                              gm7_status_jitter(identity,boot,cycle))) {
        uint64_t tx=control_base+offset;
        if (tx>=b.hf+3000 && tx<=b.hf+CONTROL_PREPARE_US &&
            scheduler.job[GM7_STANDBY].state==GM7_JOB_EMPTY) {
          struct gm7_packet p;
          if (!gm7_owner_control(&owner,&p,b.hf) && p.kind==GM7_STATUS &&
              !queue(GM7_STANDBY,&p,window(tx,enclosure),0,b)) {
            status_cycle=cycle;
            if (status_tx.queued < UINT32_MAX) ++status_tx.queued;
          }
        }
      }
      unsigned slot=gm7_status_slot(identity,boot,cycle);
      bool diagnostic_due=control_frame%8==1+slot%3+4*((slot/3)&1);
      uint32_t offset2=diagnostic_due ? GM7_SECONDARY_US :
          gm7_discovery_offset(identity,boot,control_frame);
      uint64_t secondary=control_base+offset2;
      if (!offset2 || secondary<b.hf+3000 ||
          secondary>b.hf+CONTROL_PREPARE_US || diag_frame==control_frame ||
          scheduler.job[GM7_SECONDARY].state!=GM7_JOB_EMPTY) continue;
      struct gm7_packet p;
      bool discovery_allowed=owner.serving && !resource_fault &&
          !owner.event.valid && !owner.withdrawn;
      if (diagnostic_due && !owner.event.valid &&
          !gm7_role_snapshot(&owner,&p,b.hf)) {
        if (!queue(GM7_SECONDARY,&p,window(secondary,enclosure),0,b))
          diag_frame=control_frame;
      } else if (!diagnostic_due && discovery_allowed &&
          primary_frame==control_frame &&
          scheduler.job[GM7_PRIMARY].state!=GM7_JOB_EMPTY &&
          scheduler.job[GM7_PRIMARY].state!=GM7_JOB_ABORTED &&
          !gm7_ad_decode(&p,scheduler.job[GM7_PRIMARY].ad,
                         scheduler.job[GM7_PRIMARY].length,&group)) {
        if (!queue(GM7_SECONDARY,&p,window(secondary,enclosure),0,b))
          diag_frame=control_frame;
      }
    }
}
static bool results(struct gm7_bridge *current) {
  struct gm7_bridge b = *current;
  /* A failed read consumes no callback. Retry the same original completion on
   * a later valid cycle; the cycle's explicit domain fence remains separate. */
  if (!bridge(&b) || b.epoch != clock_epoch)
    return false;
  /* Completion handling can advance owner.now. Its caller must retain this
   * same-domain processing bridge before its next owner entry point. */
  *current = b;
  struct r2_gm7_tx result;
  for (unsigned count = 0;
       count < GM7_JOB_SLOTS && r2_gm7_controller_result(&result); count++) {
    if (result.slot >= GM7_JOB_SLOTS)
      continue;
    struct gm7_job *job = &scheduler.job[result.slot];
    if (job->ticket != result.ticket || job->generation != result.generation ||
        job->buffer_version != result.buffer_version)
      continue;
    uint64_t start_lo, start_hi, aux_lo, aux_hi, end_lo, end_hi;
    bool valid = result.complete &&
                 r2_gm7_clock_bounds(result.primary_address, result.epoch, 40,
                                     1, &start_lo, &start_hi) &&
                 r2_gm7_clock_bounds(result.aux_address, result.epoch, 24, 1,
                                     &aux_lo, &aux_hi) &&
                 r2_gm7_clock_bounds(result.aux_end, result.epoch, 0, 1,
                                     &end_lo, &end_hi) &&
                 aux_lo >= start_hi && aux_lo - start_hi >= 510 * 16 &&
                 aux_hi >= start_lo && aux_hi - start_lo <= 540 * 16 &&
                 end_lo > aux_hi;
    uint64_t first = valid ? start_lo / 16 : 0,
             end = valid ? (end_hi + 15) / 16 : 0;
    if (valid)
      valid = !gm7_scheduler_started(&scheduler, result.slot, result.ticket,
                                     result.generation, result.buffer_version,
                                     first) &&
              gm7_scheduler_aux_allowed(
                  &scheduler, result.slot, result.ticket, result.generation,
                  result.buffer_version, first, 1, true) &&
              !gm7_scheduler_complete(&scheduler, result.slot, result.ticket,
                                      result.generation, result.buffer_version,
                                      end, true);
    struct gm7_packet packet;
    bool decoded=!gm7_ad_decode(&packet, job->ad, job->length, &group);
    if (valid && decoded) {
      if (result.slot == GM7_STANDBY && packet.kind == GM7_STATUS) {
        if (status_tx.completed < UINT32_MAX) ++status_tx.completed;
        status_tx.sequence = (uint32_t)packet.body.control.sequence;
        status_tx.flags = packet.flags;
      }

      if (owner.reserved && result.slot == GM7_PRIMARY &&
          job->sequence == owner.reserved_sequence) {
#ifdef R2_LORA_PASSIVE_SLOW
        bool handoff=identity==(uint64_t)R2_LORA_BACKUP_TRANSMITTER_FACTORY&&
            lp_gm_handoff(&owner,(uint64_t)R2_LORA_TRANSMITTER_FACTORY,first,b.hf);
#endif
        int rc = gm7_owner_reservation_commit(&owner, first, end, b.hf);
#ifdef R2_LORA_PASSIVE_SLOW
        if(!rc)lora_admitted_epoch=handoff?owner.scope.timing_epoch:0;
#endif
        if (rc)
          reservation_fail(job->window.nominal, job->sequence, RESERVE_COMPLETE,
                           rc, true, b.hf);
        else
          reservation_note(RESERVE_COMPLETE, 0, false);
      }
      r2_ble_note_lamp(R2_LAMP_GM,true,b.kernel_hi);
    } else {
      gm7_scheduler_abort(&scheduler, result.slot, result.ticket, b.hf);
      if (result.slot == GM7_PRIMARY)
        reservation_fail(job->window.nominal, job->sequence, RESERVE_COMPLETE,
                         -EIO, result.exposed, b.hf);
    }
    bool terminal_copy=job->kind==GM7_WITHDRAW ||
        (decoded && packet.kind==GM7_ANNOUNCE && (packet.flags&GM7_YIELD));
    if (terminal_copy || (job->kind!=GM7_ANNOUNCE || !(job->sequence%4))) {
      int outcome=valid&&decoded?0:-EIO;
      r2_timing_event(R2_TIMING_GM_CONTROL,outcome,identity,
          R2_GM7_JOURNAL(R2_GM7_J_SEQUENCE,job->kind),
          (uint32_t)job->sequence,(uint32_t)(job->sequence>>32));
      r2_timing_event(R2_TIMING_GM_CONTROL,outcome,identity,
          R2_GM7_JOURNAL(R2_GM7_J_TX,job->kind),
          result.primary_address,result.aux_end);
      if (terminal_copy && decoded) {
        uint64_t deadline=packet.body.control.sent_mono_us+
            (job->kind==GM7_WITHDRAW?1000000:750000);
        r2_timing_event(R2_TIMING_GM_CONTROL,outcome,identity,
            R2_GM7_JOURNAL(R2_GM7_J_EVENT_DEADLINE,job->kind),
            (uint32_t)deadline,(uint32_t)(deadline>>32));
      }
    }
  }
  for (unsigned slot = 0; slot < GM7_JOB_SLOTS; slot++) {
    struct gm7_job *j = &scheduler.job[slot];
    if (j->state == GM7_JOB_EMPTY)
      continue;
    /* Queued/preempted/aborted jobs have an original finite retirement point.
     */
    if (j->state == GM7_JOB_COMPLETE || j->state == GM7_JOB_ABORTED ||
        b.hf > j->window.latest_end) {
      if (!r2_gm7_controller_drain(slot, b.hf)) {
        if (j->state != GM7_JOB_COMPLETE && j->state != GM7_JOB_ABORTED)
          gm7_scheduler_abort(&scheduler, slot, j->ticket, b.hf);
        if (slot == GM7_PRIMARY)
          reservation_fail(j->window.nominal, j->sequence, RESERVE_EXPIRED,
                           -ETIME, true, b.hf);
        if (slot == GM7_STANDBY && j->kind == GM7_STATUS &&
            j->state != GM7_JOB_COMPLETE && status_tx.failed < UINT32_MAX)
          ++status_tx.failed;
        if (event_evidence.sequence == j->sequence &&
            (j->kind == GM7_WITHDRAW || j->negative ||
             (owner.event.valid && (owner.event.packet.flags & GM7_YIELD)))) {
          if (j->state == GM7_JOB_COMPLETE)
            ++event_evidence.completed;
          else
            ++event_evidence.failed;
        }
        (void)gm7_scheduler_release(&scheduler, slot, j->ticket, true, b.hf);
      }
    }
  }
  /* Process measured results before original-end retirement: worker latency
   * cannot turn a valid original RF completion into a missed event. Unknown
   * exposure remains conservative, including an orphan without a ticket. */
  if (owner.reserved && b.hf > owner.reserved_end)
    reservation_fail(owner.reserved_nominal, owner.reserved_sequence,
                     RESERVE_EXPIRED, -ETIME, true, b.hf);
  return true;
}
static struct r2_gm7_admission_source admission(struct gm7_bridge b) {
  uint64_t until = 0, utc = owner.source.utc_us;
  bool source = !atomic_get(&stopping) && !resuming &&
                gm7_owner_output(&owner, b.hf) &&
                gm7_bridge_to_kernel(b, owner.source.until_us, &until);
  if (b.hf >= owner.source.sampled_us &&
      utc <= UINT64_MAX - (b.hf - owner.source.sampled_us))
    utc += b.hf - owner.source.sampled_us;
  else
    source = false;
  return (struct r2_gm7_admission_source){.group = &group,
#ifdef R2_TZ_AUTO
                                          .tz=r2_time_tz_at(b.kernel_hi,utc,source),
#endif
                                          .identity = identity,
                                          .boot = boot,
                                          .utc_us = utc,
                                          .sampled_us = b.kernel_hi,
                                          .until_us = until,
                                          .timing_epoch =
                                              owner.scope.timing_epoch,
                                          .train = owner.scope.train,
                                          .map_bound_us = roster.map_bound_us,
                                          .name = name,
                                          .serving = source};
}
static __attribute__((noinline)) void
timing(struct gm7_bridge b, const struct gm7_source *s,
       const struct r2_source_clock *map, const struct r2_clock_view *clock) {
  struct r2_radio_scope scope = {0};
  struct r2_group_client anchor = {0};
  uint64_t until = 0;
  uint64_t resume_until = 0;
  int64_t utc = -1;
  if (gm7_owner_output(&owner, b.hf) &&
      gm7_bridge_to_kernel(b, s->until_us, &until)) {
#ifdef R2_LORA_PASSIVE_SLOW
    uint64_t yield_until;
    if(owner.yield_deadline&&gm7_bridge_to_kernel(b,owner.yield_deadline,&yield_until)&&yield_until<until)until=yield_until;
#endif
    scope = (struct r2_radio_scope){.root = 0,
                                    .root_identity = identity,
                                    .boot = boot,
                                    .source_epoch = owner.scope.timing_epoch,
                                    .local_source_epoch = s->source_gen,
                                    .publication_epoch = owner.scope.train,
                                    .until_us = until,
                                    .gm = true};
    utc = (int64_t)s->utc_us;
    resume_until = until;
  } else if (owner.scope.active && owner.scope.active != identity) {
    /* A selected broadcast identity opens listening, not a timed control
     * session. Only authenticated G1 packets and their real map/expiry can
     * produce time. Ordinary RC still uses its unchanged JOIN path. */
    uint64_t remote=owner.scope.active;
    if (roster.identity[1]!=remote) {
      roster.identity[1]=remote;
      uint8_t derived[16];r2_group_pair_key(derived,&group,remote,remote);
      memcpy(roster.address[1],derived,6);roster.address[1][5]|=0xc0;
    }
    scope=(struct r2_radio_scope){.root=1,.root_identity=remote,
        .boot=owner.scope.boot,.source_epoch=owner.scope.timing_epoch,
        .publication_epoch=owner.scope.train,
        .remote_capture_epoch=owner.scope.capture_gen,
        .until_us=INT64_MAX,.follower=true,.broadcast=true};
    resume_until=INT64_MAX;

  }
  struct r2_enrollment path = {.group = group,
                               .count = 2,
                               .map_bound_us = roster.map_bound_us,
                               .local_capabilities = 3,
                               .gm_mask = 1,
                               .gnss_mask = 1};
  memcpy(path.identity, roster.identity, sizeof roster.identity);
  memcpy(path.address, roster.address, sizeof roster.address);
  struct r2_role_record role = {.sender = identity,
                                .sender_boot = boot,
                                .root = scope.root_identity,
                                .root_boot = scope.boot,
                                .source_epoch = scope.source_epoch,
                                .created_us = b.kernel_hi,
                                .valid_us = 1500000,
                                .flags = scope.gm ? R2_ROLE_SERVING : 0,
                                .members = 1};
  r2_radio_service_role(&role, &group);
  struct r2_gnss_record reference = {0};
  struct gm7_packet diagnostic_packet;
  if (scope.gm && !gm7_gnss_snapshot(&owner, &diagnostic_packet, clock, b.hf)) {
    const struct gm7_gnss *g = &diagnostic_packet.body.gnss;
    gm7_legacy_gnss(&reference, g, b.kernel_hi);
  }
  (void)map; /* Physical revisions arrive from the independent clock owner. */
  (void)k_mutex_lock(&lock, K_FOREVER);
  if (atomic_get(&stopping) || resource_fault || input.stopped || input.fatal) {
    scope = (struct r2_radio_scope){0};
    anchor = (struct r2_group_client){0};
    resume_until = 0;
  }
  r2_radio_service_gm7_publish(
      scope, &anchor, &path,
      utc >= 0 && utc <= INT64_MAX / 1000 ? utc * 1000 : -1,
      b.kernel_hi, resume_until);
  (void)k_mutex_unlock(&lock);
  /* The consumer does not rewrite the grant or clear stopped after this
   * lifecycle check. HCI runs without the service lock. */
  r2_radio_service_gm7_tick(b.kernel_hi, scope.gm ? &reference : NULL);
  r2_ble_serving(scope.gm);
#ifdef R2_LORA_PASSIVE_SLOW
  if(!scope.gm)lora_admitted_epoch=0;
  if(scope.gm&&identity==(uint64_t)R2_LORA_TRANSMITTER_FACTORY&&
     lora_admitted_epoch!=owner.scope.timing_epoch&&
     lp_gm_readmitted(&owner,(uint64_t)R2_LORA_BACKUP_TRANSMITTER_FACTORY,b.hf))lora_admitted_epoch=owner.scope.timing_epoch;
  r2_lora_gm_admission(scope.gm&&lora_admitted_epoch==owner.scope.timing_epoch,
                       scope.until_us,lora_admitted_epoch==owner.scope.timing_epoch,scope.source_epoch,owner.scope.capture_gen);
#endif
  r2_lora_origin(scope.gm, boot, scope.source_epoch);
}
#ifdef R2_TZ_WIRE
/* Fixed mesh metadata uses kernel uptime, not a future timing permission. */
static void observe_coarse_tz(const struct gm7_packet *packet, int received,
                              uint64_t now) {
  if (!received && packet->kind == GM7_ANNOUNCE &&
      packet->body.control.active == owner.scope.active &&
      packet->body.control.active_boot == owner.scope.boot)
    (void)r2_tz_observe(&coarse_tz, packet->body.control.tz, now, now,
                       R2_TZ_GM_PERIOD_US);
}
#endif
static __attribute__((noinline)) void receive(struct gm7_bridge b, uint64_t utc,
                                              uint64_t frame_start,
                                              uint64_t frame,
                                              uint32_t enclosure,
                                              bool physical_aligned) {
  struct r2_gm7_rx r;
  for (unsigned count = 0; count < 2 && r2_gm7_capture_pop(&r); count++) {
    management_count(&management_rx);
    uint64_t lo, hi;
    if (!r2_gm7_clock_bounds(r.raw, r.epoch, 0, 5, &lo, &hi) ||
        r.epoch != b.epoch)
      continue;
    uint64_t rx = (hi + 15) / 16;
    struct gm7_packet packet;
    if (gm7_ad_decode(&packet, r.ad, r.length, &group)) {
#if defined(R2_GM7_NATIVE) && defined(R2_RC_PROFILE)
      if (physical_aligned) {
        uint64_t mesh = gm7_discover_group(&owner, r.ad, r.length, rx, b.hf, utc);
        if (mesh) {
          (void)k_mutex_lock(&lock, K_FOREVER);
          if (!discovered_group) discovered_group = mesh;
          (void)k_mutex_unlock(&lock);
        }
      }
#endif
      continue;
    }
    management_count(&management_mac);
    if (!bridge(&b) || b.epoch != clock_epoch)
      return;
    uint32_t generation = owner.event_generation;
    bool was_serving=owner.serving;
    int received = gm7_owner_receive(&owner, r.ad, r.length, r.address, rx, b.hf);
#ifdef R2_LORA_PASSIVE_SLOW
    if(was_serving&&!owner.serving)r2_lora_gm_admission(false,0,false,0,0);
#endif
    if (received && was_serving && packet.kind == GM7_STATUS &&
        packet.body.control.sender == owner.nominee && packet.body.control.boot == owner.nominee_boot &&
        status_tx.rejected < UINT32_MAX)
      ++status_tx.rejected;
    if (!received){
      management_count(&management_accepted);
      r2_ble_note_lamp(R2_LAMP_GM,false,b.kernel_hi);
    }
#ifdef R2_TZ_WIRE
    observe_coarse_tz(&packet, received, b.kernel_hi);
#endif
    uint64_t peer = packet.kind <= GM7_WITHDRAW ? packet.body.control.sender
        : packet.kind == GM7_ROLE ? packet.body.role.sender
        : packet.body.gnss.sender;
    uint64_t sequence = packet.kind <= GM7_WITHDRAW ? packet.body.control.sequence
        : packet.kind == GM7_ROLE ? packet.body.role.sequence
        : packet.body.gnss.sequence;
    uint64_t peer_boot = packet.kind<=GM7_WITHDRAW?packet.body.control.boot
        : packet.kind==GM7_ROLE?packet.body.role.boot:packet.body.gnss.boot;
    bool terminal_copy=packet.kind==GM7_WITHDRAW ||
        (packet.kind==GM7_ANNOUNCE && (packet.flags&GM7_YIELD));
    for (unsigned i=0;i<GM7_PEERS;i++) {
      struct gm7_peer *p=&owner.peer[i];
      if (!p->used || p->identity!=peer || p->boot!=peer_boot) continue;
      unsigned stage=received?2u:3u;
      uint32_t stamp=(uint32_t)(b.hf/1000);
      bool changed=p->heard_stage!=stage || p->heard_rc!=received;
      if (terminal_copy || (received!=-EALREADY && (changed ||
          !p->journal_at_ms || stamp-p->journal_at_ms>=1000))) {
        r2_timing_event(R2_TIMING_GM_CONTROL,received,peer,
            R2_GM7_JOURNAL(R2_GM7_J_RX,packet.kind),
            (uint32_t)sequence,r.raw);
        p->journal_at_ms=stamp;
        if (terminal_copy) {
          uint64_t deadline=packet.body.control.sent_mono_us+
              (packet.kind==GM7_WITHDRAW?1000000:750000);
          r2_timing_event(R2_TIMING_GM_CONTROL,received,peer,
              R2_GM7_JOURNAL(R2_GM7_J_SEQUENCE,packet.kind),
              (uint32_t)sequence,(uint32_t)(sequence>>32));
          r2_timing_event(R2_TIMING_GM_CONTROL,received,peer,
              R2_GM7_JOURNAL(R2_GM7_J_EVENT_DEADLINE,packet.kind),
              (uint32_t)deadline,(uint32_t)(deadline>>32));
        }
      }
      if (received!=-EALREADY) {
        p->heard_stage=(uint8_t)stage;
        p->heard_rc=(int16_t)received;
      }
      break;
    }
    if (was_serving && !owner.serving)
      r2_timing_event(R2_TIMING_GM_CONTROL,owner.reason,peer,
          R2_GM7_JOURNAL(R2_GM7_J_MERGE,packet.kind),
          (uint32_t)owner.source.until_us,(uint32_t)b.hf);
    /* Owner receive re-samples processing time after decode. Its next API
     * must use a contemporary bridge; captured RX and leases stay original. */
    if (!bridge(&b) || b.epoch != clock_epoch)
      return;
    if (generation != owner.event_generation) {
      if(!owner.serving){
#ifdef R2_BLE_CAUSAL_EVENTS
      r2_radio_service_gm7_withdraw_cause(owner.reason,owner.event_generation);
#else
      r2_radio_service_withdraw();
#endif
    }
      gm7_scheduler_cancel_positive(&scheduler, b.hf);
      r2_gm7_controller_cancel(b.hf);
    }
  }
}
/* The command can arrive after bridge() and before this lock. Measure its
 * age under the lock. Never schedule it from an earlier owner snapshot. */
static bool yield_expired(void) {
  return (uint32_t)(kernel_now() / 1000) - yield_request.requested_ms >= 300;
}

static __attribute__((noinline)) void publish(struct gm7_bridge b) {
  struct r2_radio_precision_view v;
  struct r2_group_client t, c;
  uint64_t frame;
  r2_radio_service_snapshot(&v, &t, &c, &frame, b.kernel_hi);
  struct r2_link_quality_view quality;
  r2_radio_service_link_quality(&quality);
  (void)k_mutex_lock(&lock, K_FOREVER);
  diagnostic.birth = owner.scope.birth;
  diagnostic.founder = owner.scope.founder;
  diagnostic.term = owner.scope.term;
  diagnostic.active = owner.scope.active;
  diagnostic.active_boot = owner.scope.boot;
  yield_request.published_generation=owner.event_generation;
  if (yield_request.pending &&
      (yield_request.expected_generation!=owner.event_generation ||
       yield_request.nominee!=owner.nominee ||
       yield_request.nominee_boot!=owner.nominee_boot ||
       yield_expired() ||
       !owner.serving || atomic_get(&stopping) || resuming)) {
    yield_request.pending=false;yield_request.result=-ESTALE;
  }
  if (!yield_request.pending) {
    yield_request.nominee=owner.nominee;
    yield_request.nominee_boot=owner.nominee_boot;
  }
  uint64_t next_hot=owner.serving?owner.nominee:0;
  uint64_t next_boot=owner.serving?owner.nominee_boot:0;
  if(next_hot!=diagnostic.preferred_hot || next_boot!=diagnostic.preferred_hot_boot) {
    diagnostic.previous_hot=diagnostic.preferred_hot;
    diagnostic.previous_hot_boot=diagnostic.preferred_hot_boot;
    diagnostic.hot_changed_at=b.kernel_hi;
    if(diagnostic.hot_changes<UINT32_MAX)++diagnostic.hot_changes;
    diagnostic.hot_change_reason=owner.serving?owner.nominee_reason:GM7_N_LEADER_CHANGED;
    r2_timing_event(R2_TIMING_GM_CONTROL,diagnostic.hot_change_reason,
        diagnostic.previous_hot,R2_GM7_JOURNAL(R2_GM7_J_HOT_OLD,0),
        (uint32_t)diagnostic.previous_hot_boot,(uint32_t)(diagnostic.previous_hot_boot>>32));
    r2_timing_event(R2_TIMING_GM_CONTROL,diagnostic.hot_change_reason,
        next_hot,R2_GM7_JOURNAL(R2_GM7_J_HOT_NEW,0),
        (uint32_t)next_boot,(uint32_t)(next_boot>>32));
  }
  diagnostic.hot_hold_ms=owner.serving&&owner.nominee&&b.hf>=owner.nominee_ready_at?
      gm7_duration_ms(b.hf,owner.nominee_ready_at):0;
  diagnostic.preferred_hot=owner.serving?owner.nominee:0;
  diagnostic.preferred_hot_boot=owner.serving?owner.nominee_boot:0;
  diagnostic.hot_confirmation_until=0;
  diagnostic.status = status_tx;
  diagnostic.nominee_sequence = diagnostic.nominee_flags = 0;
  diagnostic.nominee_age_ms = UINT32_MAX;
  if(gm7_owner_output(&owner,b.hf))for(unsigned i=0;i<GM7_PEERS;i++){
    const struct gm7_peer *p=&owner.peer[i];
    if (!p->used || p->identity != owner.nominee || p->boot != owner.nominee_boot ||
        p->kind != GM7_STATUS) continue;
    diagnostic.nominee_sequence = (uint32_t)p->received.control.sequence;
    diagnostic.nominee_flags = p->flags;
    if (p->received.control_until >= p->received.control.max_age_us)
      diagnostic.nominee_age_ms = gm7_duration_ms(b.hf,
          p->received.control_until - p->received.control.max_age_us);
    if((p->flags&(GM7_ELIGIBLE|GM7_SHADOW|GM7_HOT|GM7_CAPABLE))==
         (GM7_ELIGIBLE|GM7_SHADOW|GM7_HOT|GM7_CAPABLE)&&
       p->received.control.hot==p->identity&&p->received.control.hot_boot==p->boot&&
       gm7_candidate_mesh_current(p,&owner.scope,b.hf)){
      uint64_t until=p->received.control_until;
      if(until>owner.source.until_us)until=owner.source.until_us;
      (void)gm7_bridge_to_kernel(b,until,&diagnostic.hot_confirmation_until);
      break;
    }
  }
  diagnostic.at = b.kernel_hi;
  uint8_t previous_role=diagnostic.role;
  diagnostic.role =
      owner.armed     ? GM7_W_HOT
      : owner.serving ? GM7_W_ACTIVE
      : (owner.selected.hot == identity && owner.selected.hot_boot == boot)
          ? GM7_W_PREPARING
          : GM7_W_STANDBY;
  if(previous_role!=diagnostic.role)
    r2_timing_event(R2_TIMING_GM_CONTROL,owner.reason,identity,
        R2_GM7_JOURNAL(R2_GM7_J_HOT_ROLE,0),previous_role,diagnostic.role);
  diagnostic.known = 0;
  diagnostic.reason = owner.reason;
  diagnostic.peer_evictions=owner.peer_evictions;
  diagnostic.blockers = owner.blockers;
  bool local_fresh = b.hf >= owner.source.sampled_us && b.hf < owner.source.until_us;
  diagnostic.flags = (owner.reserved ? 1u : 0u) | (owner.failed ? 2u : 0u) |
      (local_fresh && owner.source.utc_available ? 4u : 0u) |
      (local_fresh && owner.source.physical_ready ? 8u : 0u) |
      (owner.armed ? 16u : 0u) | (owner.takeover_due ? 32u : 0u) |
      (promoted_valid ? 64u : 0u);
  diagnostic.time_rejects = owner.time_rejects;
  diagnostic.missed_bounds = owner.missed_bounds;
  bool event_match =
      owner.event.valid &&
      event_evidence.sequence == owner.event.packet.body.control.sequence;
  diagnostic.event_queued = event_match ? event_evidence.queued : 0;
  diagnostic.event_completed = event_match ? event_evidence.completed : 0;
  diagnostic.event_failed = event_match ? event_evidence.failed : 0;
  diagnostic.event_unsent = owner.event.valid && diagnostic.event_queued < 3
                                ? 3 - diagnostic.event_queued
                                : 0;
  diagnostic.hot_ms = diagnostic.active_ms = diagnostic.pps_ms = UINT32_MAX;
  if (owner.armed && b.hf >= owner.armed_since) {
    diagnostic.known |= 1;
    diagnostic.hot_ms = gm7_duration_ms(b.hf, owner.armed_since);
  }
  if (gm7_owner_output(&owner, b.hf)) {
    diagnostic.known |= 2;
    diagnostic.active_ms = gm7_duration_ms(b.hf, owner.active_since);
  }
  if (owner.pps_observing && owner.source.pps_healthy &&
      b.hf >= owner.pps_since && b.hf >= owner.source.pps_at &&
      b.hf - owner.source.pps_at < R2_PPS_FRESH_US) {
    diagnostic.known |= 4;
    diagnostic.pps_ms = gm7_duration_ms(b.hf, owner.pps_since);
  }
  for (unsigned i = 0; i < GM7_PEERS; i++) {
    peer_display[i].valid = false;
    peer_display[i].current = false;
    peer_display[i].state = 0;
    peer_display[i].kind = 0;
    peer_display[i].admission_rc = 0;
    const struct gm7_peer *peer=&owner.peer[i];
    if(peer->used && peer->quarantined && peer->identity==owner.scope.active &&
       peer->boot==owner.scope.boot) diagnostic.flags |= 128u;
    uint64_t heard_until;
    if (peer->used && peer->heard && b.hf>=peer->heard_at &&
        b.hf-peer->heard_at<4500000 &&
        gm7_bridge_to_kernel(b,peer->heard_at+4500000,&heard_until)) {
      peer_display[i].valid=true;
      peer_display[i].identity=peer->identity;
      peer_display[i].boot=peer->boot;
      peer_display[i].kind=peer->heard_kind;
      peer_display[i].admission_rc=peer->heard_rc;
      peer_display[i].state=PEER_HEARD |
          ((peer->heard_flags&GM7_ELIGIBLE)?PEER_ELIGIBLE_CLAIM:0);
      if (peer->kind && !peer->quarantined &&
          gm7_control_live(&peer->received,b.hf) &&
          b.hf<peer->received.control_until)
        peer_display[i].state |= PEER_FRESH;
      if (gm7_control_timing_current(&peer->received))
        peer_display[i].state |= PEER_TIMING;
      peer_display[i].report=(struct gm7_reported_role){.until=heard_until,
          .hot_ms=UINT32_MAX,.active_ms=UINT32_MAX,.pps_ms=UINT32_MAX,.role=255};
    }
    struct gm7_reported_role report;
    bool current;
    uint64_t expires;
    if (gm7_peer_role(&owner, i, b.hf, &report, &current) &&
        gm7_bridge_to_kernel(b, report.until, &expires)) {
      report.until = expires;
      peer_display[i].report = report;
      peer_display[i].identity = owner.peer[i].identity;
      peer_display[i].boot = owner.peer[i].boot;
      peer_display[i].valid = true;
      peer_display[i].current = current;
      peer_display[i].state |= PEER_ROLE_REPORT;
    }
  }
  status.at = b.kernel_hi;
  if (owner.failed && !status.error)
    status.error = owner.reason == GM7_R_EXHAUSTED ? -EOVERFLOW : -EIO;
  status.profile_incarnation = boot;
  status.group_id = group.id;
  status.key_epoch = group.epoch;
  status.serving =
      gm7_owner_output(&owner, b.hf) && r2_radio_service_serving(b.kernel_hi);
  status.hot_ready = owner.armed;
  status.gm_cold = !owner.serving && !owner.armed && !owner.prepared;
  status.gm_capable = true;
  status.source_eligible = owner.eligible;
  uint64_t dwell = gm7_dwell_us(&owner);
  uint64_t observed = owner.source_observing && b.hf >= owner.source_since
                          ? b.hf - owner.source_since : dwell;
  status.admission_ms = observed < dwell ? (uint32_t)((dwell - observed + 999) / 1000) : 0;
  status.quality = (struct r2_clock_quality){
      .identity = identity,
      .priority1 = owner.source.quality.priority1,
      .clock_class = owner.eligible ? owner.source.quality.clock_class : 255,
      .accuracy = 255,
      .variance = 65535,
      .priority2 = owner.source.quality.priority2};
  status.hot_refusal = owner.blockers;
  status.precision = v;
  status.reception = quality;
  status.identities[0] = identity;
  status.identities[1] =
      owner.scope.active == identity ? 0 : owner.scope.active;
  status.root = owner.scope.active == identity ? 0
                : owner.scope.active           ? 1
                                               : 255;
  status.root_boot = owner.scope.boot;
  status.source_epoch = owner.scope.timing_epoch;
  status.local_source_epoch = owner.source.source_gen;
  status.follower = t.source;
  status.follower_clock_valid = t.source;
  status.follower_utc = t.utc_us;
#ifdef R2_TZ_WIRE
  status.tz=r2_tz_current(&coarse_tz,b.kernel_hi);
  status.tz_until_us=coarse_tz.until_us;
  /* A serving GM uses the own-UTC admission snapshot for its local label. */
  if(owner.scope.active==identity && owner.scope.timing_epoch)
#ifdef R2_TZ_AUTO
    {status.tz=admission(b).tz;status.tz_until_us=UINT64_MAX;}
#else
    {status.tz=r2_tz_manual();status.tz_until_us=UINT64_MAX;}
#endif
#endif
  status.time_sampled_us = t.at;
  status.source_frame_ns = frame;
  status.service_until = t.map_until;
  status.authority_until = t.map_until; /* Actual data bound, not listening lifetime. */
  status.display_coarse_valid = c.source;
  status.display_coarse_utc = c.utc_us;
  status.display_coarse_at = c.at;
  uint32_t join_rx = r2_ble_receipts();
  uint32_t received = (uint32_t)atomic_get(&management_rx);
  status.rx = received > UINT32_MAX - join_rx ? UINT32_MAX : received + join_rx;
  status.authenticated = (uint32_t)atomic_get(
      &management_mac); /* Verified GM7 MACs, never local TX sequences. */
  status.rejected = owner.drops;
  uint32_t transport_drops=r2_ble_drops();
  status.drops=transport_drops>UINT32_MAX-overflow_seen?UINT32_MAX:transport_drops+overflow_seen;
  status.errors = r2_ble_errors();
  status.backlog = r2_ble_backlog();
  memcpy(status.name, name, 25);
  r2_ble_lamps(status.lamps, b.kernel_hi);
  r2_ble_fault_snapshot(&status.transport_fault);
  if (status.cycles != UINT32_MAX)
    ++status.cycles;
  (void)k_mutex_unlock(&lock);
}
/* Existing seven diagnostic bins measure wall time, including preemption and
 * waits, never CPU occupancy. Stages: source/bridge, results/snapshot,
 * receive/update, BLE polling, admission/results, timing/control, publish. */
static void worker_stage_locked(uint64_t now,unsigned next){
 struct r2_supervision *d=&status.supervision;
 uint64_t elapsed=now>=d->stage_at?now-d->stage_at:0;
 uint32_t bounded=elapsed>UINT32_MAX?UINT32_MAX:(uint32_t)elapsed;
 if(d->stage&&d->stage<=7&&bounded>d->stage_max_us[d->stage-1])d->stage_max_us[d->stage-1]=bounded;
 d->stage=next;d->stage_at=now;
}
static void worker_stage(unsigned next){
 (void)k_mutex_lock(&lock,K_FOREVER);worker_stage_locked(kernel_now(),next);(void)k_mutex_unlock(&lock);
}
#ifdef R2_GM7_SURVEY
#include "gm7_channel_survey.h"
#include "r2_ppi.h"

/* Single GM worker. No survey work in the handoff, no new election timer.
 * Only a complete cold survey can supply a new periodic set. */
static struct gm7_survey survey;
static struct gm7_scope leader;
static nrf_ppi_channel_t survey_route;
static bool routed, pending;
static uint64_t next_sample, completed_dwell;
static unsigned survey_channel;
static uint8_t scan_page[64];

/* Diagnostic 030d. Only the survey worker updates the staging copy.
 * Publish one complete little-endian snapshot under the IRQ lock. */
static struct survey_diagnostics {
  uint32_t schema, ms, attempts, received, busy_samples, map_kind;
  uint8_t chosen[5], coverage[2], reserved;
  uint32_t skipped, late, no_rssi;
  uint8_t distribution[19], pad;
} scan;
_Static_assert(sizeof scan == sizeof scan_page, "survey diagnostic size");

void r2_gm7_survey_snapshot(uint8_t out[64]) {
  unsigned key = irq_lock();
  memcpy(out, scan_page, 64);
  irq_unlock(key);
}

static void survey_report(uint32_t ms) {
  scan.schema = 1;
  scan.ms = ms;
  unsigned key = irq_lock();
  memcpy(scan_page, &scan, sizeof scan);
  irq_unlock(key);
}

static void survey_map(unsigned kind, const uint8_t *map) {
  scan.map_kind = kind;
  if (kind)
    memcpy(scan.chosen, map, 5);
  else
    memset(scan.chosen, 0, 5);
  r2_gm7_train_map(scan.chosen);
}

static void survey_retire(void) {
  gm7_survey_cancel(&survey);
  if (!routed || r2_gm7_energy_collect(true, NULL) == -EAGAIN)
    return;
  nrfx_ppi_channel_free(survey_route);
  routed = pending = false;
}

static void survey_stop(void) {
  survey_retire();
  completed_dwell = 0;
  leader = (struct gm7_scope){0};
  survey_map(0, NULL);
  survey_report(0);
}

static void survey_poll(uint64_t now) {
  if (owner.serving || owner.reserved || takeover_preparing ||
      gm7_survey_local_scope(owner.scope.active, owner.scope.boot,
                             owner.identity, owner.boot, owner.armed,
                             owner.incumbent)) {
    if (routed || survey.token)
      survey_retire();
    return;
  }
  if (owner.armed || owner.scope.active || owner.incumbent) {
    completed_dwell = 0;
    if (routed || survey.token)
      survey_retire();
    if (scan.map_kind == 1 || !gm7_scope_same(leader, owner.scope)) {
      leader = owner.scope;
      survey_map(0, NULL);
      survey_report(0);
    }
    /* Cache while following. A stop/drain can retire the receiver before
     * the first new periodic advertising set is allocated. */
    uint8_t map[5];
    if (owner.scope.active && owner.scope.active != identity &&
        r2_radio_service_leader_map(owner.scope.active, owner.scope.boot,
                                   owner.scope.train, map) &&
        (scan.map_kind != 2 || memcmp(map, scan.chosen, 5))) {
      survey_map(2, map);
      survey_report(0);
    }
    return;
  }
  /* Energy is independent of UTC. Collect once per cold GM startup,
   * including acquisition and transient PPS gaps. The owner still requires
   * its separate continuous healthy-source dwell before it may serve. */
  if (!owner.gm_capable || !now || (survey.token && now < survey.token) ||
      owner.failed || owner.stopped) {
    if (survey.token || routed || scan.map_kind || completed_dwell)
      survey_stop();
    return;
  }
  if (completed_dwell) {
    if (routed)
      survey_retire();
    return;
  }
  uint64_t token = survey.token ? survey.token : now;
  if (!survey.token) {
    survey_stop();
    if (routed)
      return;
    gm7_survey_begin(&survey, token);
    memset(&scan, 0, sizeof scan);
    survey_channel = 0;
    memset(scan.distribution, 0xff, sizeof scan.distribution);
    next_sample = now;
  }
  uint32_t ms = (now - token) / 1000;
  gm7_survey_extend(&survey, ms);
  if (ms >= survey.end_ms) {
    uint8_t map[5];
    memset(scan.distribution, 0, sizeof scan.distribution);
    /* Low nibble first. 0..14 in 2% bins, 15 means too few samples. */
    for (unsigned i = 0; i < 37; ++i) {
      unsigned n = survey.heard[0][i] + survey.heard[1][i];
      unsigned count = survey.busy[0][i] + survey.busy[1][i];
      unsigned bin = !gm7_survey_covered(&survey,0,i) || !gm7_survey_covered(&survey,1,i)
                         ? 15 : MIN(14u, 50 * count / n);
      scan.distribution[i / 2] |= bin << (4 * (i % 2));
    }
    if (gm7_survey_finish(&survey, token, true, ms, map))
      survey_map(1, map);
    completed_dwell = token;
    survey_retire();
    survey_report(ms);
    return;
  }
  if (pending) {
    uint64_t sample_us = 0;
    int level = r2_gm7_energy_collect(false, &sample_us);
    if (level == -EAGAIN)
      return;
    pending = false;
    if (level > 0 && level < 127 && sample_us >= token && sample_us - token < 2000u * GM7_SURVEY_HALF_MS) {
      /* nRF52 RSSISAMPLE is the absolute value of received dBm. */
      bool busy = level <= 75;
      unsigned half = (sample_us - token) / 1000 >= survey.split_ms;
      bool was_covered = gm7_survey_covered(&survey, half, survey_channel);
      gm7_survey_observe(&survey, token, sample_us - token, survey_channel, busy);
      if (!was_covered && gm7_survey_covered(&survey, half, survey_channel))
        ++scan.coverage[half];
      /* Provisional energy bins are visible before the final coverage
       * check. The classifier uses the original two halves, not these bins. */
      unsigned ch = survey_channel, shift = 4 * (ch % 2);
      unsigned hits = survey.busy[0][ch] + survey.busy[1][ch];
      unsigned n = survey.heard[0][ch] + survey.heard[1][ch];
      scan.distribution[ch / 2] = (scan.distribution[ch / 2] & ~(15u << shift)) |
                              (MIN(14u, 50 * hits / n) << shift);
      ++scan.received;
      scan.busy_samples += busy;
      survey_channel = (survey_channel + 13) % 37;
    } else if (level == -ETIME) {
      ++scan.late;
    } else if (level == -EBUSY || level == -ECANCELED) {
      next_sample = now;
      ++scan.skipped;
    } else {
      ++scan.no_rssi;
    }
  }
  if (now < next_sample || ms + 10 >= survey.end_ms)
    return;
  /* Aim for 48 readings per channel per half. Retry a veto
   * at the next normal owner tick without spinning or delaying discovery. */
  unsigned half = ms >= survey.split_ms;
  unsigned next = gm7_survey_next(&survey, half, survey_channel, scan.coverage[half]);
  if (next == 37) {
    next_sample = token + (uint64_t)(half ? survey.end_ms : survey.split_ms) * 1000;
    return;
  }
  next_sample = now + 6500 + (now ^ (scan.attempts * 2654435761u)) % 4501;
  if (!routed) {
    if (nrfx_ppi_channel_alloc(&survey_route) != NRFX_SUCCESS)
      return;
    if (nrfx_ppi_channel_assign(survey_route,
        r2_gm7_energy_trigger(),
        (uint32_t)(uintptr_t)&NRF_RADIO->TASKS_RSSISTART) != NRFX_SUCCESS) {
      nrfx_ppi_channel_free(survey_route);
      return;
    }
    routed = true;
  }
  /* Rotate only after a completed measurement. A repeating collision
   * must not starve the same subset of frequencies on every pass. */
  survey_channel = next;
  ++scan.attempts;
  pending = r2_gm7_energy_request(survey_channel, survey_route);
  if (!pending) {
    next_sample = now;
    ++scan.skipped;
  }
  survey_report(ms);
}
#endif
static void cycle(struct k_work *work) {
  (void)work;
  uint64_t cycle_started = kernel_now();
  (void)k_mutex_lock(&lock, K_FOREVER);
  status.supervision.started = cycle_started;
  status.supervision.stage_at = cycle_started;
  status.supervision.state = 2;
  status.supervision.stage = 1;
  uint64_t queued = cycle_started >= status.supervision.submitted
                        ? cycle_started - status.supervision.submitted
                        : 0;
  if (queued > status.supervision.queue_max_us)
    status.supervision.queue_max_us =
        queued > UINT32_MAX ? UINT32_MAX : (uint32_t)queued;
  (void)k_mutex_unlock(&lock);
  struct gm7_bridge b;
  int bridge_result = active_bridge(&b);
  if (bridge_result == -EAGAIN && !atomic_get(&stopping))
    goto finished;
  if (bridge_result) {
    phase_known = false;
    r2_radio_service_withdraw();
    r2_gm7_controller_cancel(0);
    r2_gm7_controller_precision(false, 0, 0, 0);
    gm7_owner_stop(&owner, UINT64_MAX);
#ifdef R2_GM7_SURVEY
    survey_stop();
#endif
    if (bridge_result == -ESTALE) {
      resource_fault = true;
      status.error = bridge_result;
    }
    r2_service_stop();
    r2_gm7_controller_scan(false, false, 0);
    r2_ble_stop();
    r2_ble_poll(kernel_now());
    r2_radio_service_stop(kernel_now());
    r2_relay_service_stop(kernel_now());
    for (unsigned slot = 0; slot < GM7_JOB_SLOTS; slot++)
      (void)r2_gm7_controller_drain(slot, 0);
    if (r2_ble_closed() && r2_radio_service_closed() &&
        r2_relay_service_closed() && r2_gm7_controller_idle()) {
      status.closed = true;
      status.active = false;
      status.closed_at = kernel_now();
      r2_ble_gm7_server(false);
    }
    goto finished;
  }
  uint64_t negative_base = 0;
  uint32_t negative_enclosure = 0;
  bool negative_aligned =
      negative_phase(b, &negative_base, &negative_enclosure);
  r2_ble_owner_deadline(cycle_started + 100000);
  if (resuming) {
    int rc = r2_radio_service_reset(reset_generation);
    if (rc == -EAGAIN)
      goto finished;
    if (!rc)
      rc = r2_relay_service_profile_reset(resume_boot);
    (void)k_mutex_lock(&lock, K_FOREVER);
    /* A stop may arrive during either asynchronous reset. It wins before
     * committing the next incarnation; the worker never clears that stop. */
    if (!resuming || atomic_get(&stopping)) {
      (void)k_mutex_unlock(&lock);
      goto finished;
    }
    if (rc) {
      status.error = rc;
      resuming = status.profile_pending = false;
      (void)k_mutex_unlock(&lock);
      r2_service_stop();
      goto finished;
    }
    r2_group_admission_reset();
    boot = resume_boot;
    used = started = transport_stopped = stop_begun = false;
    resuming = false;
    status.profile_pending = false;
    status.error = 0;
    rc = start(kernel_now() / 1000, 0);
    if (rc) {
      status.error = rc;
      /* A failed start may have acquired transport resources. Retain the
       * worker's cleanup ownership until the ordinary drain completes. */
      started = true;
    }
    (void)k_mutex_unlock(&lock);
    if (rc)
      r2_service_stop();
    goto finished;
  }
  if (atomic_get(&stopping)) {
#ifdef R2_GM7_SURVEY
    survey_stop();
#endif
    if (!stop_begun) {
      r2_health_gm_witness(false);
      fence(GM7_R_STOP, b.hf);
      r2_gm7_controller_scan(false, false, 0);
      r2_gm7_controller_precision(false, 0, 0, 0);
      r2_ble_stop();
      stop_begun = true;
    }
    r2_ble_poll(kernel_now());
    r2_radio_service_stop(kernel_now());
    r2_relay_service_stop(kernel_now());
    if (!results(&b)) {
      goto finished;
    }
    if (owner.event.valid && owner.event.negative && owner.event.sent < 3 &&
        b.hf < owner.event.deadline && negative_aligned) {
      uint64_t nominal = negative_base + GM7_PRIMARY_US;
      if (nominal < b.hf + 3000)
        nominal += GM7_FRAME_US;
      if (owner.event.first == UINT64_MAX)
        (void)gm7_owner_event_align(&owner, nominal, b.hf);
      if (nominal >= owner.event.first &&
          (nominal - owner.event.first) % GM7_FRAME_US == 0) {
        uint64_t copy = (nominal - owner.event.first) / GM7_FRAME_US;
        if (copy < 3 && copy >= owner.event.sent &&
            nominal <= b.hf + CONTROL_PREPARE_US &&
            scheduler.job[GM7_PRIMARY].state == GM7_JOB_EMPTY) {
          owner.event.sent = (uint8_t)(copy + 1);
          (void)queue(GM7_PRIMARY, &owner.event.packet,
                      window(nominal, negative_enclosure), owner.event.deadline,
                      b);
        }
      }
    }
    bool copies_done = !owner.event.valid || !owner.event.negative ||
                       owner.event.sent >= 3 || b.hf >= owner.event.deadline ||
                       !negative_aligned;
    if (copies_done) {
      gm7_owner_stop(&owner, b.hf);
      transport_stopped = true;
    }
    bool idle = transport_stopped && r2_ble_closed() &&
                r2_radio_service_closed() && r2_relay_service_closed() &&
                r2_gm7_controller_idle();
    if (idle) {
      r2_ble_gm7_server(false);
      (void)k_mutex_lock(&lock, K_FOREVER);
      status.closed = true;
      status.active = false;
      status.closed_at = kernel_now();
      (void)k_mutex_unlock(&lock);
    }
    goto finished;
  }
  struct r2_clock clock;
  struct r2_source_clock map;
  struct gm7_source source;
  int source_result = source_read(&source, &map, &clock, &b);
  if (source_result) {
    if (source_result != -EAGAIN)
      fence(GM7_R_SOURCE, b.hf);
    goto finished;
  }
  /* Capture may have been delayed by other work. Use a contemporary same-domain
   * coordinate for phase, while retaining the source's actual sample and its
   * original expiry for owner freshness/dwell. */
  if (!continue_bridge(&b))
    goto finished;
  if (r2_gm7_capture_overflows() != overflow_seen) {
    overflow_seen = r2_gm7_capture_overflows();
    /* Optional control observations may be lost under owner delay. Count the
     * drop; existing source and precision owners retain their own hard faults. */
  }
  if (resource_fault) {
    source.physical_ready = source.gnss_healthy = false;
  }
  /* Complete RF evidence must be consumed before update can retire a
   * reservation/consumed handoff solely because callback processing is late.
   * Fresh source and merge negatives still run before publishing any G1. */
  worker_stage(2);
  if (!results(&b)) {
    goto finished;
  }
  struct r2_gm7_timing t;
  r2_radio_service_gm7_timing(&t, b.kernel_hi);
  uint64_t heard_root=0,heard_boot=0,heard_tick=0,heard_epoch=0;
  r2_radio_service_gm7_contact(&heard_root,&heard_boot,&heard_tick,&heard_epoch);
  if (heard_epoch==b.epoch && heard_tick && heard_tick<=b.hf*16)
    gm7_owner_contact(&owner,heard_root,heard_boot,heard_tick/16,b.hf);
  /* CONTROL owns its authenticated selected scope. PT is an independently
   * published timing snapshot; it must not roll ANN context backward. Exact
   * PT/CONTROL agreement is still required by preparation() below. */
  struct gm7_preparation prep;
  preparation(&prep, b, &t);
  bool promoted_reservation = promoted_reservation_current(b,&source) &&
      !prep.health_lost && (!t.counter_epoch || t.counter_epoch==b.epoch);
  if (promoted_reservation) {
    uint32_t width;
    prep = owner.preparation;
    prep.map_valid=prep.fit_valid=prep.locked=prep.phase_available=false;
    prep.retained_prediction = prep.retained_prediction &&
        gm7_phase_grow(prep.retained_enclosure_us,owner.now*16,b.hf*16,&width);
    if (prep.retained_prediction)prep.retained_enclosure_us=width;
  }
  uint64_t utc = 0;
  uint32_t enclosure = 100;
  bool projected = source_phase(&source, b, &utc);
  bool aligned = projected && source.physical_ready && b.hf < source.until_us;
  bool local_controls=aligned;
  uint64_t local_control_base=b.hf-utc%GM7_FRAME_US;
  uint64_t local_control_frame=utc/GM7_FRAME_US;
  if (owner.scope.active && owner.scope.active != identity) {
    if (promoted_reservation) {
      enclosure=prep.retained_enclosure_us;
      aligned=aligned&&prep.retained_prediction&&enclosure<=2000;
    } else aligned = phase_at(&t, b, &utc, &enclosure) && enclosure <= 2000;
  }
  uint64_t frame = utc / GM7_FRAME_US, phase = utc % GM7_FRAME_US;
  uint64_t frame_start = b.hf >= phase ? b.hf - phase : 0;
  if (aligned) {
    phase_known = true;
    last_phase = (uint32_t)(frame_start % GM7_FRAME_US);
    last_enclosure = enclosure;
    event_evidence.phase_sample_ms = (uint32_t)(b.hf / 1000);
  }
  worker_stage(3);
  receive(b, utc, frame_start, frame, enclosure, aligned);
  if (promoted_reservation && !promoted_reservation_current(b,&source)) {
    promoted_reservation=false;
    preparation(&prep,b,&t);
    aligned=phase_at(&t,b,&utc,&enclosure)&&enclosure<=2000;
    frame=utc/GM7_FRAME_US;phase=utc%GM7_FRAME_US;
    frame_start=b.hf>=phase?b.hf-phase:0;
  }
  if (!continue_bridge(&b))
    goto finished;
  gm7_owner_update(&owner, &source, &prep, b.hf);
#ifdef R2_GM7_SURVEY
  survey_poll(b.hf);
#endif
#ifdef R2_LORA_PASSIVE_SLOW
  if(!gm7_owner_output(&owner,b.hf))r2_lora_gm_admission(false,0,false,0,0);
#endif
  if (owner.event_generation != event_generation) {
    event_generation = owner.event_generation;
    gm7_scheduler_cancel_positive(&scheduler, b.hf);
    r2_gm7_controller_cancel(b.hf);
    r2_timing_event(R2_TIMING_GM_CONTROL,owner.reason,identity,
        R2_GM7_JOURNAL(R2_GM7_J_SOURCE,0),
        (uint32_t)owner.source.until_us,(uint32_t)b.hf);
  }
  worker_stage(4);
  r2_gm7_controller_source(owner.source.until_us, owner.source.physical_ready &&
                                                      owner.eligible &&
                                                      !resource_fault);
  if (scan_aligned != aligned) {
    int rc = r2_ble_gm7_scan(aligned);
    if (!rc)
      scan_aligned = aligned;
    else if (rc != -EAGAIN) {
      resource_fault = true;
      fence(GM7_R_RESOURCE, b.hf);
    }
  }
  struct r2_gm7_admission_source join = admission(b);
  r2_ble_gm7_source(r2_gm7_admission_live(&join,b.kernel_hi));
  r2_ble_poll(b.kernel_hi);
  int transport_error = r2_ble_stop_error();
  int precision_error = r2_radio_service_error();
  if (!precision_error)
    precision_error = r2_radio_service_supervise(b.kernel_hi);
  if (transport_error || precision_error) {
    status.error = transport_error ? transport_error : precision_error;
    r2_service_stop();
    goto finished;
  }
  worker_stage(5);
  r2_group_admission_gm7_tick(&join, kernel_now());
  struct r2_ble_event event;
  for (unsigned count = 0;
       count < R2_OWNER_CONTROL_RX && r2_ble_receive(&event); count++)
    if (event.peer == r2_ble_admission_peer())
      r2_group_admission_gm7_receive(&join, &event, kernel_now());
  if (!results(&b)) {
    goto finished;
  }
  worker_stage(6);
  const uint64_t closure_lead = GM7_CLOSURE_LEAD_US;
  bool fixed_yield_lead = owner.selected.yield_utc_us &&
      owner.remote_yield_sequence == owner.selected.sequence && owner.remote_yield_after &&
      (b.hf >= owner.remote_yield_after || owner.remote_yield_after-b.hf <= closure_lead);
  /* Ask PT to retain its own advancing fit while listening. The snapshot
   * becomes transferable only after the actual stop/drain acknowledgement;
   * ANN expiry by itself must not close an advancing G1 receiver. */
  bool retained_takeover = owner.armed && !owner.serving &&
      owner.selected.hot == identity && owner.selected.hot_boot == boot &&
      !owner.preparation.health_lost &&
      b.hf >= owner.selected_contact && b.hf-owner.selected_contact < GM7_ARM_RETAIN_US;
  if (retained_takeover)
    r2_radio_service_handoff_request(owner.scope.active,owner.scope.boot,
                                     owner.scope.timing_epoch);
  if (retained_takeover && (owner.withdrawn || fixed_yield_lead ||
      (b.hf>=owner.selected_contact &&
       b.hf-owner.selected_contact >= GM7_BLACKOUT_US-GM7_CLOSURE_LEAD_US))) {
    if (!takeover_preparing) {
      r2_radio_service_handoff_request(owner.scope.active, owner.scope.boot,
                                       owner.scope.timing_epoch);
      takeover_preparing = true;
      r2_radio_service_stop(b.kernel_hi);
    } else if (!r2_radio_service_closed())
      r2_radio_service_stop(b.kernel_hi);
  } else if (takeover_preparing && !owner.reserved && !owner.serving) {
    takeover_preparing = false;
    takeover_bound = 0; /* Resumed contact cancels this silence-only deadline. */
    r2_radio_service_activate();
  }
  if (!continue_bridge(&b))
    goto finished;
  r2_gm7_controller_precision(
      owner.serving && aligned, (uint32_t)(frame_start % 62500),
      owner.source.until_us,
      owner.scope.train);
  if (!takeover_preparing || owner.serving)
    timing(b, &source, &map, &clock.view);
  if (owner.serving && takeover_bound) {
    struct r2_gm7_timing onair;
    r2_radio_service_gm7_timing(&onair, b.kernel_hi);
    if ((onair.first_tx_observed_complete &&
         (onair.first_tx_derived_end_hi + 15) / 16 > takeover_bound) ||
        (!onair.first_tx_observed_complete && b.hf >= takeover_bound)) {
      /* The three-second target measures handover latency. Once the new
       * ACTIVE announcement is committed, a late/missed first-G1 observation
       * must not withdraw a healthy GM and impose the cold-election delay.
       * Precision publication still requires its own fresh source/capture. */
      if (owner.missed_bounds != UINT32_MAX) ++owner.missed_bounds;
      r2_timing_event(R2_TIMING_GM_CONTROL, -ETIME, identity,
          R2_GM7_JOURNAL(R2_GM7_J_FIRST_G1, 1),
          (uint32_t)takeover_bound, (uint32_t)b.hf);
      takeover_bound = 0;
    } else if (onair.first_tx_observed_complete) {
      r2_timing_event(R2_TIMING_GM_CONTROL,0,identity,
          R2_GM7_JOURNAL(R2_GM7_J_FIRST_G1,0),
          (uint32_t)(onair.first_tx_hi+623),
          (uint32_t)onair.first_tx_derived_end_hi);
      takeover_bound = 0;
    }
  }
  if (owner.serving) {
    struct r2_gm7_timing onair;
    r2_radio_service_gm7_timing(&onair, b.kernel_hi);
    bool recent = onair.last_tx && b.hf * 16 >= onair.last_tx &&
                  b.hf * 16 - onair.last_tx <= 4000000;
    /* Train placement is a preferred management schedule, not source health.
     * A captured, timestamped G1 outside that phase still provides time.
     * Keep serving and slew the schedule with the existing bounded nudges;
     * occasional control collisions must not force a30s cold election. */
    if (recent) {
      int step = gm7_phase_nudge(onair.tx_phase_us, onair.last_tx, b.hf * 16,
                                 phase_step_at);
      if (step) {
        int rc = r2_radio_service_gm7_phase_step(step);
        phase_step_at = onair.last_tx;
        if (rc && rc != -EAGAIN)
          fence(GM7_R_MISSED_BOUND, b.hf);
      }
    }
  }
  /* An expired remote lineage remains recorded for election term/floor
   * inheritance. Its missing delivered map cannot suppress an independently
   * qualified initial election. Choose local phase only AFTER update/receive
   * granted initial_due; reserve still checks incumbent, rank and source.
   * A previously qualified HOT also uses its live local source when the
   * dead leader's retained phase is unavailable. Ordinary following does not. */
  bool hot_local_phase = owner.armed && takeover_preparing && !aligned &&
      b.hf >= owner.selected_contact &&
      b.hf-owner.selected_contact >= GM7_BLACKOUT_US-GM7_CLOSURE_LEAD_US;
  if (!owner.serving && !owner.reserved &&
      ((owner.initial_due && !owner.armed) || hot_local_phase)) {
    if (!continue_bridge(&b))
      goto finished;
    aligned = source.physical_ready && b.hf < source.until_us &&
              source_phase(&source, b, &utc);
    if (aligned) {
      enclosure = 100;
      frame = utc / GM7_FRAME_US;
      phase = utc % GM7_FRAME_US;
      frame_start = b.hf >= phase ? b.hf - phase : 0;
      phase_known = true;
      last_phase = (uint32_t)(frame_start % GM7_FRAME_US);
      last_enclosure = enclosure;
      event_evidence.phase_sample_ms = (uint32_t)(b.hf / 1000);
    }
  }
  /* Receive/drain work can advance processing-now. Recheck the original
   * phase lease at the contemporary bridge before constructing a negative. */
  if (!aligned)
    negative_aligned = negative_phase(b, &negative_base, &negative_enclosure);
  bool negative_only =
      !aligned && negative_aligned && owner.event.valid && owner.event.negative;
  if (negative_only) {
    frame_start = negative_base;
    frame = b.hf / GM7_FRAME_US;
    enclosure = negative_enclosure;
  }
  if ((aligned || negative_only) && frame_start) {
    uint64_t nominal = frame_start + GM7_PRIMARY_US;
    uint64_t tx_frame=frame;
    if (nominal < b.hf+3000) { nominal+=GM7_FRAME_US; ++tx_frame; }
    if (nominal >= b.hf + 3000 && nominal <= b.hf + CONTROL_PREPARE_US &&
        primary_frame != tx_frame &&
        scheduler.job[GM7_PRIMARY].state == GM7_JOB_EMPTY) {
      if (!owner.serving &&
          (owner.initial_due ||
           gm7_owner_takeover_at(&owner, nominal, nominal + 4000, b.hf))) {
        bool ready = true;
#ifdef R2_GM7_SURVEY
        /* Only defer a new cold reservation. Never delay a handoff or
         * modify source admission, scheduling or an existing train. */
        if (owner.initial_due && survey.token && !owner.armed)
          ready = false;
#endif
        if (owner.armed) {
          ready = takeover_preparing && r2_radio_service_closed() &&
                  r2_radio_service_handoff_ready(owner.scope.active,
                                                 owner.scope.boot,
                                                 owner.scope.timing_epoch);
          uint64_t bound = owner.selected_contact + GM7_BLACKOUT_BOUND_US;
          /* Retry within the retained HOT control lease. The three-second
           * first-G1 target is diagnostic, not a cold-election trigger. */
          if (nominal + 4000 >= owner.selected_contact + GM7_ARM_RETAIN_US) {
            ready = false;
            ++owner.missed_bounds;
            owner.reason = GM7_R_MISSED_BOUND;
          }
          if (ready && !promoted_valid && gm7_can_promote_pps(&source)) {
            uint64_t raw_pps = map.last_edge;
            struct r2_capture current;
            bool inherited = r2_capture_now(&current) &&
                    !r2_radio_service_gm7_promote(
                        &map, owner.scope.active, owner.scope.boot,
                        owner.scope.timing_epoch, owner.scope.train,
                        source.source_gen, map.utc_association, current);
            /* No usable retained fit: continue on the already qualified
             * local source. Never manufacture a precision-map promotion. */
            if (inherited) {
              (void)k_mutex_lock(&lock, K_FOREVER);
              ready = !input.stopped && !input.fatal &&
                      input.view.source_epoch == source.source_gen &&
                      functional_source.epoch == current.epoch &&
                      functional_source.last_edge == raw_pps;
              if (ready) {
                functional_source = map;
                /* This deliberate switch inherits the leader's UTC map.
                 * Do not compare it against the prior local GNSS UTC sample:
                 * a normal offset would falsely revoke healthy source dwell.
                 * Subsequent samples use the normal monotonic guard again. */
                owner.last_utc_at = 0;
                promoted_valid = true;
                promoted_pps = raw_pps;
              }
              (void)k_mutex_unlock(&lock);
            }
          }
          if (ready)
            takeover_bound = bound;
        }
        if (ready) {
          primary_frame = tx_frame; /* Consume this original attempt on refusal. */
          int rc = gm7_owner_reserve(&owner, nominal, nominal + 4000, b.hf);
          reservation_note(RESERVE_ADMITTED, rc, rc != 0);
        }
      }
      bool administrative_yield = false;
      (void)k_mutex_lock(&lock,K_FOREVER);
      if (yield_request.pending &&
          (uint32_t)(b.kernel_hi/1000) - yield_request.requested_ms < 300) {
        bool current=yield_request.expected_generation==owner.event_generation &&
            yield_request.nominee==owner.nominee &&
            yield_request.nominee_boot==owner.nominee_boot &&
            !yield_expired() &&
            !atomic_get(&stopping) && !resuming && !resource_fault;
        yield_request.pending=false;
        yield_request.result=(int16_t)(current?
            gm7_owner_request_yield(&owner,b.hf):-ESTALE);
        administrative_yield = !yield_request.result;
      }
      (void)k_mutex_unlock(&lock);
      struct gm7_packet p;
      int rc = owner.reserved ? gm7_owner_planned_control(&owner, &p, b.hf)
                              : gm7_owner_control(&owner, &p, b.hf);
      if (administrative_yield && rc) {
        owner.yield_ready = false; /* A rejected one-shot cannot become latent. */
        (void)k_mutex_lock(&lock,K_FOREVER);
        yield_request.result = (int16_t)rc;
        (void)k_mutex_unlock(&lock);
      }
      if (rc && owner.failed)
        reservation_note(RESERVE_CONTROL, rc, true);
      else if (rc && owner.reserved)
        reservation_fail(nominal, owner.reserved_sequence, RESERVE_CONTROL, rc,
                         false, b.hf);
      if (!rc && (p.kind == GM7_ANNOUNCE || p.kind == GM7_WITHDRAW)) {
        primary_frame = tx_frame;
        bool aligned_event = true;
        if (owner.event.valid && !owner.event.sent &&
            (owner.event.first == UINT64_MAX ||
             owner.event.first == owner.event.packet.body.control.sent_mono_us))
          aligned_event = !gm7_owner_event_align(&owner, nominal, b.hf);
        uint64_t copy = owner.event.valid && nominal >= owner.event.first
                            ? (nominal - owner.event.first) / GM7_FRAME_US
                            : 0;
        if (aligned_event &&
            (!owner.event.valid ||
             (copy < 3 && copy >= owner.event.sent &&
              nominal == owner.event.first + copy * GM7_FRAME_US))) {
          /* One original opportunity, including queue refusal. Retrying it at
           * another poll cannot create an extra fourth event/counter. */
          if (owner.event.valid)
            owner.event.sent = (uint8_t)(copy + 1);
          if (!queue(GM7_PRIMARY, &p, window(nominal, enclosure), 0, b)) {
            primary_frame = tx_frame;

          }
        }
      }
    }
    /* A retained negative phase cannot schedule STATUS/bootstrap/diagnostics.
     */


  }
  if (aligned) ordinary_controls(b,frame_start,frame,enclosure);
  else if (local_controls) {
    while(local_control_base+GM7_FRAME_US<=b.hf){local_control_base+=GM7_FRAME_US;++local_control_frame;}
    ordinary_controls(b,local_control_base,local_control_frame,100);
  } else {
    /* Visibility needs no precision qualification. GM37 discovery is
     * continuous; these are best-effort local HF windows, not mesh UTC or
     * timing authority. Precision/HOT primary uses the physical phase above. */
    ordinary_controls(b,b.hf-b.hf%GM7_FRAME_US,b.hf/GM7_FRAME_US,100);
  }
  worker_stage(7);
  publish(b);
finished:
  (void)k_mutex_lock(&lock, K_FOREVER);
  uint64_t end = kernel_now();
  worker_stage_locked(end,0);
  if (end >= cycle_started && end - cycle_started > status.worker_max_us)
    status.worker_max_us = end - cycle_started > UINT32_MAX
                               ? UINT32_MAX
                               : (uint32_t)(end - cycle_started);
  uint64_t total = end >= status.supervision.submitted
                       ? end - status.supervision.submitted
                       : UINT64_MAX;
  if (total > status.supervision.owner_max_us)
    status.supervision.owner_max_us =
        total > UINT32_MAX ? UINT32_MAX : (uint32_t)total;
  status.supervision.stage = 0;
  status.supervision.state = 0;
  atomic_clear(&busy);
  (void)k_mutex_unlock(&lock);
}
K_WORK_DEFINE(service_work, cycle);
static void timer(struct k_timer *timer) {
  (void)timer;
  k_sem_give(&supervise_requested);
}
K_TIMER_DEFINE(service_timer, timer, NULL);
int r2_service_configure(const struct r2_identity *id,
                         const struct r2_enrollment *e) {
  if (configured || !id || id->result || !id->boot || !e ||
      !r2_group_valid(&e->group) || !e->map_bound_us || e->map_bound_us > 50000)
    return -EINVAL;
  identity = strtoull(id->silicon, NULL, 16);
  if (!identity)
    return -EINVAL;
  boot = id->boot;
  group = e->group;
  roster.map_bound_us = e->map_bound_us;
  memset(roster.identity, 0, sizeof roster.identity);
  memset(roster.address, 0, sizeof roster.address);
  roster.identity[0] = identity;
  uint8_t derived[16];
  r2_group_pair_key(derived, &group, identity, identity);
  memcpy(own_address, derived, 6);
  own_address[5] |= 0xc0;
  memcpy(roster.address[0], own_address, 6);
  bt_addr_le_t address = {.type = BT_ADDR_LE_RANDOM};
  memcpy(address.a.val, own_address, 6);
  int rc = bt_id_create(&address, NULL);
  if (rc < 0)
    return rc;
#ifdef R2_COMMON_IMAGE
  memcpy(name, r2_runtime.name, sizeof name);
#else
  snprintf(name, sizeof name, "Clock-%016llx", (unsigned long long)identity);
#endif
  struct r2_enrollment path = {.group = group,
                               .count = 2,
                               .map_bound_us = roster.map_bound_us,
                               .local_capabilities = 3,
                               .gm_mask = 1,
                               .gnss_mask = 1};
  memcpy(path.identity, roster.identity, sizeof roster.identity);
  memcpy(path.address, roster.address, sizeof roster.address);
  rc = r2_radio_service_init(0, &path);
  if (rc)
    return rc;
  rc = r2_relay_service_init(0, &path, boot, NULL);
  if (rc)
    return rc;
  r2_radio_service_continuous(true);
  k_work_queue_start(&owner_queue, owner_stack,
                     K_THREAD_STACK_SIZEOF(owner_stack), 9, NULL);
  k_thread_name_set(k_work_queue_thread_get(&owner_queue), "gm7_owner");
  rc = r2_ble_owner_bind(k_work_queue_thread_get(&owner_queue));
  if (rc)
    return rc;
  k_thread_create(&supervisor_thread, supervisor_stack,
                  K_THREAD_STACK_SIZEOF(supervisor_stack), supervisor_owner,
                  NULL, NULL, NULL, 5, 0, K_NO_WAIT);
  k_thread_name_set(&supervisor_thread, "gm7_supervisor");
  configured = status.configured = true;
  status.closed = true;
  status.root = 255;
  return 0;
}
void r2_service_clock(const struct r2_clock *clock) {
  struct r2_source_clock raw;
  r2_time_source_snapshot(&raw);
  struct r2_capture current = {0};
  uint64_t relative, generation;
  bool captured = r2_capture_now(&current);
  bool raw_live =
      captured && r2_source_clock_read(&raw, current, &relative, &generation);
  (void)k_mutex_lock(&lock, K_FOREVER);
  input.view = clock->view;
  input.translated_utc_us = clock->translated_utc_us;
  input.translated_at_us = clock->translated_at_us;
  input.translated_epoch = clock->translated_epoch;
  input.last_pps = clock->last_pps;
  input.last_rmc = clock->last_rmc;
  input.last_rmc_utc = clock->last_rmc_utc;
  input.last_pair_edge = clock->last_pair_edge;
  input.last_pair_utc = clock->last_pair_utc;
  input.stopped = clock->stopped;
  input.fatal = clock->fatal;
  input.pps_established = clock->pps_established;
  bool healthy = raw_live && !clock->stopped && !clock->fatal &&
                 (clock->view.source_available ||
                  (clock->view.valid && clock->view.fix_active && clock->view.pps_present)
                  || (clock->view.state == R2_TIME_PPS_HOLD && raw.utc_bound &&
                      raw.utc_source_epoch == clock->view.source_epoch)
                 );
  if (promoted_valid) {
    /* Serialize main refresh and promotion. Only a NEW physical PPS may
     * discipline the retained delivered affine coordinate. A duplicate raw
     * fit cannot renew its original horizon or overwrite its UTC/phase. */
    bool same =
        healthy && functional_source.epoch == current.epoch &&
        raw.epoch == current.epoch && raw.utc_bound &&
        raw.utc_source_epoch == clock->view.source_epoch &&
        functional_source.utc_source_epoch == clock->view.source_epoch &&
        raw.utc_association == functional_source.utc_association;
    if (!same || raw.last_edge < promoted_pps) {
      promoted_valid = false;
      healthy = false;
      r2_source_clock_invalidate(&functional_source);
    } else if (raw.last_edge != promoted_pps) {
      const struct r2_source_map *latest =
          &raw.maps[(raw.head + R2_SOURCE_MAP_HISTORY - 1) %
                    R2_SOURCE_MAP_HISTORY];
      struct r2_pps_precision pps = {.epoch = raw.epoch,
                                     .last = raw.last_edge,
                                     .rate_q16 = latest->rate_q16,
                                     .seen = true,
                                     .rate_valid = true};
      if (!r2_source_clock_publish(&functional_source, &pps, current)) {
        promoted_valid = false;
        healthy = false;
      } else {
        promoted_pps = raw.last_edge;
      }
    }
  } else {
    functional_source = raw;
  }
  r2_radio_service_source(&functional_source, healthy,
                          clock->view.source_epoch);
  if (!healthy) {
    status.serving = false;
    r2_gm7_controller_source(0, false);
    r2_gm7_controller_cancel(0);
  }
  (void)k_mutex_unlock(&lock);
}
int r2_gm7_start_ready(void) {
  (void)k_mutex_lock(&lock, K_FOREVER);
  int rc = status.error          ? status.error
           : !configured || used ? -EACCES
           : input.fatal         ? -EIO
           : input.stopped       ? -ECANCELED
                                 : 0;
  (void)k_mutex_unlock(&lock);
  if (!rc)
    rc = r2_capture_error();
  if (!rc)
    rc = r2_gnss_input_error();
  if (rc)
    return rc;
  struct gm7_bridge b;
  return bridge(&b) ? 0 : -EAGAIN;
}
void r2_gm7_start_failed(int error) {
  (void)k_mutex_lock(&lock, K_FOREVER);
  if (!started && error < 0) {
    status.error = error;
    status.active = status.serving = status.follower = false;
    status.normal = status.closed = true;
  }
  (void)k_mutex_unlock(&lock);
}
int r2_service_preflight(uint32_t seconds, uint64_t arrival) {
  uint64_t now = kernel_now();
  return !configured || used || !seconds || seconds > 120 ||
                 arrival > now / 1000 || now / 1000 - arrival >= R2_REPLY_MS
             ? -EACCES
             : 0;
}
static int start(uint64_t arrival, uint32_t seconds) {
  int rc = r2_service_preflight(seconds ? seconds : 1, arrival);
  if (rc)
    return rc;
  struct gm7_bridge b;
  if (!bridge(&b))
    return -ESTALE;
  rc = gm7_owner_init(&owner, &group, identity, boot, true, b.hf);
  if (rc)
    return rc;
#ifdef R2_TZ_WIRE
  coarse_tz=(struct r2_tz_lease){0};
#endif
  clock_epoch = b.epoch;
  phase_known = false;
  gm7_owner_clock(&owner, hf_read, NULL);
  gm7_owner_reservation_guard(&owner, reservation_fence, NULL);
  gm7_scheduler_init(&scheduler, b.hf);
  status_tx = (struct status_trace){0};
  (void)k_mutex_lock(&lock,K_FOREVER);
#if defined(R2_GM7_NATIVE) && defined(R2_RC_PROFILE)
  discovered_group = 0;
#endif
  memset(&yield_request,0,sizeof yield_request);
  yield_request.published_generation=owner.event_generation;
  yield_request.result=-ENODATA;
  (void)k_mutex_unlock(&lock);
  rc = r2_ble_group_start(identity, group.id, group.epoch, own_address);
  if (rc)
    return rc;
  r2_ble_gm7_server(true);
  /* The callback lifetime bug is now covered by a targeted regression.
   * Keep ordinary crash capture; disable the per-call register witness. */
  r2_health_gm_witness(false);
  r2_gm7_controller_scan(r2_ble_rx_enabled(), false, 0);
  r2_radio_service_activate();
  used = started = true;
  status.active = true;
  status.closed = status.closing = false;
  status.normal = !seconds;
  status.deadline = seconds ? arrival * 1000 + (uint64_t)seconds * 1000000 : 0;
  k_timer_start(&service_timer, K_MSEC(2), K_MSEC(2));
  return 0;
}
int r2_service_start(uint32_t seconds, uint64_t at) {
  if (!seconds) {
    r2_service_stop();
    return 0;
  }
  return start(at, seconds);
}
int r2_service_run(uint64_t at) { return start(at, 0); }
void r2_service_stop(void) {
  r2_health_gm_witness(false);
  r2_ble_gm7_source(false);
  (void)k_mutex_lock(&lock,K_FOREVER);
  yield_request.pending=false;yield_request.result=-ECANCELED;
  (void)k_mutex_unlock(&lock);
  if (!started)
    return;
  (void)k_mutex_lock(&lock, K_FOREVER);
  resuming = status.profile_pending = false;
  if (!atomic_get(&stopping)) {
    close_until = kernel_now() + R2_CLEANUP_US;
    status.close_deadline = close_until;
    status.closing = true;
    status.serving = status.follower = false;
    atomic_set(&stopping, 1);
  }
  r2_radio_service_withdraw();
  (void)k_mutex_unlock(&lock);
  r2_gm7_controller_cancel(0);
}
void r2_service_supervise(void) {
  if (!started)
    return;
  (void)k_mutex_lock(&lock, K_FOREVER);
  uint64_t now = kernel_now();
  bool closed = status.closed;
  if (atomic_get(&stopping) && !closed && now >= close_until && !status.error)
    status.error = -ETIMEDOUT;
  bool expired = status.deadline && now >= status.deadline;
  /* Cycle wall/queue costs are diagnostic. The original accepted CONTROL
   * watchdog bounds a stalled owner; transport and source deadlines do not
   * change when this supervisor observes progress. */
  bool submit = (!closed || resuming) && atomic_cas(&busy, 0, 1);
  if (submit) {
    status.supervision.submitted = now;
    status.supervision.state = 1;
  }
  (void)k_mutex_unlock(&lock);
  if (expired)
    r2_service_stop();
  if (submit) {
    int rc = k_work_submit_to_queue(&owner_queue, &service_work);
    if (rc < 0) {
      atomic_clear(&busy);
      status.error = rc;
      r2_service_stop();
    }
  }
}
int r2_service_close_result(void) {
  struct r2_service_status s;
  r2_service_snapshot(&s);
  return s.error ? s.error : s.closed || !started ? 0 : -EAGAIN;
}
static bool ui_rf_copy(struct r2_rf_clock_sample *out,struct r2_capture at,uint64_t now,bool try_only,r2_ui_read_boundary_fn boundary,void *context){
 if(!out)return true;
 if(try_only){if(k_mutex_lock(&lock,K_NO_WAIT))return false;}
 else (void)k_mutex_lock(&lock,K_FOREVER);
 bool live=configured&&started&&!status.error&&!status.closing&&!atomic_get(&stopping)&&!resuming;
 bool copied=true;
 if(live){if(try_only)copied=r2_radio_service_rf_clock_try(out,at,now);else r2_radio_service_rf_clock(out,at,now);}
 else *out=(struct r2_rf_clock_sample){0};
 if(boundary)(void)boundary(context,R2_UI_READ_GM,false);
 (void)k_mutex_unlock(&lock);
 if(boundary&&!boundary(context,R2_UI_READ_GM,true))return false;

 return copied;
}
void r2_service_rf_clock(struct r2_rf_clock_sample *out,struct r2_capture at,uint64_t now){(void)ui_rf_copy(out,at,now,false,NULL,NULL);}
bool r2_service_rf_clock_try(struct r2_rf_clock_sample *out,struct r2_capture at,uint64_t now,r2_ui_read_boundary_fn boundary,void *context){return ui_rf_copy(out,at,now,true,boundary,context);}

static bool ui_snapshot_copy(struct r2_service_status *out,bool try_only,r2_ui_read_boundary_fn boundary,void *context){
  if(try_only){if(k_mutex_lock(&lock,K_NO_WAIT))return false;}
 else (void)k_mutex_lock(&lock,K_FOREVER);
  memset(out, 0, sizeof *out);
#define P(field) out->field = status.field
#ifdef R2_TZ_WIRE
  P(tz);P(tz_until_us);
#endif
  P(supervision);
  P(transport_fault);
  P(precision);
  P(reception);
  P(quality);
  P(at);
  P(profile_incarnation);
  P(group_id);
  P(root_boot);
  P(follower_utc);
  P(time_sampled_us);
  P(source_frame_ns);
  P(service_until);
  P(authority_until);
  P(display_coarse_utc);
  P(display_coarse_at);
  P(close_deadline);
  P(closed_at);
  P(deadline);
  P(key_epoch);
  P(admission_ms);
  P(hot_refusal);
  P(source_epoch);
  P(local_source_epoch);
  P(rx);
  P(authenticated);
  P(rejected);
  P(drops);
  P(errors);
  P(backlog);
  P(cycles);
  P(worker_max_us);
  P(profile_changes);
  P(root);
  out->self=0;
  out->coordinator=255;
  out->standby=status.hot_ready?0:255;
  P(error);
  P(serving);
  P(hot_ready);
  P(gm_cold);
  P(gm_capable);
  P(source_eligible);
  P(follower);
  P(follower_clock_valid);
  P(display_coarse_valid);
  P(closed);
  P(active);
  P(closing);
  P(configured);
  P(normal);
  P(profile_pending);
#undef P
  memcpy(out->identities, status.identities, sizeof status.identities);
  memcpy(out->name, status.name, sizeof status.name);
  memcpy(out->lamps, status.lamps, sizeof status.lamps);
  if(boundary)(void)boundary(context,R2_UI_READ_GM,false);
 (void)k_mutex_unlock(&lock);
 if(boundary&&!boundary(context,R2_UI_READ_GM,true))return false;
  if (out->closing || atomic_get(&stopping)) {
    out->serving = out->follower = out->follower_clock_valid = out->hot_ready =
        false;
    out->precision.authorized = out->precision.map_valid =
        out->precision.locked = false;
  }

 return true;
}
void r2_service_snapshot(struct r2_service_status *out){(void)ui_snapshot_copy(out,false,NULL,NULL);}
bool r2_service_snapshot_try(struct r2_service_status *out,r2_ui_read_boundary_fn boundary,void *context){return ui_snapshot_copy(out,true,boundary,context);}

int r2_gm7_request_yield(void) {
  (void)k_mutex_lock(&lock,K_FOREVER);
  int rc;
  if (!configured || !started || !status.active || !status.serving ||
      status.closing || atomic_get(&stopping) || resuming)
    rc=-EACCES;
  else if (yield_request.pending)
    rc=-EALREADY;
  else {
    yield_request.expected_generation=yield_request.published_generation;
    yield_request.requested_ms=(uint32_t)(kernel_now()/1000);
    yield_request.result=-EINPROGRESS;yield_request.pending=true;
    rc=-EINPROGRESS;
  }
  (void)k_mutex_unlock(&lock);
  return rc;
}
int r2_service_name(const char *next) {
  size_t n = next ? strlen(next) : 0;
  if (!r2_group_name(next, n))
    return -EINVAL;
  (void)k_mutex_lock(&lock, K_FOREVER);
  memset(name, 0, 25);
  memcpy(name, next, n);
  (void)k_mutex_unlock(&lock);
  return 0;
}
uint32_t r2_service_stack_unused(void) {
#ifdef CONFIG_INIT_STACKS
  size_t unused;
  if (configured && !k_thread_stack_space_get(k_work_queue_thread_get(&owner_queue), &unused) &&
      unused <= UINT32_MAX)
    return (uint32_t)unused;
#endif
  return UINT32_MAX;
}
int r2_service_relay(uint64_t session, uint32_t seconds, uint64_t at) {
  (void)session;
  (void)seconds;
  (void)at;
  return -ENOTSUP;
}
int r2_service_relay_cancel(uint64_t session) {
  (void)session;
  return -ENOTSUP;
}
int r2_service_profile(unsigned mode, uint64_t arrival) {
  (void)mode;
  (void)arrival;
  return -ENOTSUP;
}
void r2_service_profile_status(uint32_t out[5]) {
  out[0] = out[1] = out[2] = out[3] = out[4] = 0;
}

#if defined(R2_GM7_NATIVE) && defined(R2_RC_PROFILE)
#include "rc_mesh.h"
/* The dispatcher has joined the previous profile. The existing GM resume
 * path resets the controller, admission, source and election before start. */
int r2_gm7_mesh_select(uint64_t mesh) {
  if (!mesh || !configured || resuming || !r2_ble_closed() ||
      !r2_radio_service_closed() || !r2_relay_service_closed() ||
      !r2_gm7_controller_idle()) return -EBUSY;
  if (mesh == group.id) return 0;
  group.id = mesh;
  uint8_t key[16];
  r2_group_pair_key(key, &group, identity, identity);
  memcpy(own_address, key, 6);
  own_address[5] |= 0xc0;
  memcpy(roster.address[0], own_address, 6);
  roster.identity[1] = 0;
  memset(roster.address[1], 0, 6);
  struct r2_enrollment path = {.group=group, .count=2, .map_bound_us=roster.map_bound_us,
                               .local_capabilities=3, .gm_mask=1, .gnss_mask=1};
  memcpy(path.identity, roster.identity, sizeof roster.identity);
  memcpy(path.address, roster.address, sizeof roster.address);
  r2_radio_service_roster(&path);
  r2_relay_service_roster(&path);
  return 0;
}
#endif

int r2_normal_service_resume_gm(uint64_t incarnation, uint32_t changes) {
  if (!configured || !incarnation || resuming || !r2_ble_closed() ||
      !r2_radio_service_closed() || !r2_relay_service_closed() ||
      !r2_gm7_controller_idle())
    return -EBUSY;
  if (reset_generation == UINT32_MAX)
    return -EOVERFLOW;
  struct gm7_bridge b;
  if (!bridge(&b))
    return -ESTALE;
  (void)k_mutex_lock(&lock, K_FOREVER);
  reset_generation++;
  resume_boot = incarnation;
  /* Only this explicit, fully drained lifecycle may bind a new capture domain.
   * The ordinary worker comparison remains strict, including before reset. */
  clock_epoch = b.epoch;
  atomic_clear(&stopping);
  resuming = true;
  /* A real accepted, fully drained handoff is CONTROL progress. The dormant
   * GM publication may belong to boot or an earlier incarnation. Publish this
   * sample once; reset EAGAIN, queries and supervision cannot renew it. Retire
   * completed close state and old authority before making that sample fresh. */
  status.at = b.kernel_hi;
  status.closing = false;
  status.close_deadline = 0;
  status.serving = status.follower = status.follower_clock_valid =
      status.hot_ready = false;
  status.precision.map_valid = status.precision.authorized =
      status.precision.locked = status.precision.rms_valid = false;
  status.service_until = status.authority_until = 0;
  status.closed = false;
  status.profile_pending = true;
  status.profile_changes = changes + 1;
  status.profile_incarnation = incarnation;
  started = true;
  (void)k_mutex_unlock(&lock);
  k_timer_start(&service_timer, K_MSEC(2), K_MSEC(2));
  return 0;
}

void r2_service_ui_logic(struct r2_ui_model *m,const struct r2_service_status *s) {
  uint64_t now = kernel_now();
  (void)k_mutex_lock(&lock, K_FOREVER);
  m->gm7_owner = true;

  m->gm7_known = diagnostic.known;
  if (diagnostic.flags & 2u)
    m->gm7_known |= R2_UI_GM7_OWNER_FAULT;
  m->gm7_at_ms = diagnostic.at / 1000;
  m->gm7_hot_ms = diagnostic.hot_ms;
  m->gm7_active_ms = diagnostic.active_ms;
  m->gm7_pps_ms = diagnostic.pps_ms;
#ifdef R2_HT1
  /* The preference can outlast a HOT report. Bind it to the active scope
   * because the caller copied its service snapshot before taking this lock. */
  if (s->serving && status.serving && !status.closing && !status.profile_pending &&
      !status.error && !atomic_get(&stopping) &&
      s->profile_changes == status.profile_changes && s->root_boot == status.root_boot &&
      s->source_epoch == status.source_epoch &&
      diagnostic.preferred_hot && diagnostic.preferred_hot_boot)
    m->gm7_known |= R2_UI_GM7_HOT_SELECTED;
#endif
  (void)k_mutex_unlock(&lock);

#ifdef R2_TZ_WIRE
  m->tz=s->tz;m->tz_until_us=s->tz_until_us;
#endif
  m->ble_active = s->active && !s->closing;
  m->root = s->root;
  m->rx = s->rx;
  m->authenticated = s->authenticated;
  m->precision = s->precision;
  m->quality = s->quality;
  m->coordinator = s->coordinator;
  m->standby = s->standby;
  m->profile_supported = true;
  m->profile_rc = s->profile_rc;
  m->profile_switching = s->profile_pending;
  m->relay_selected = s->relay.selected;
  m->relay_upstream = s->relay.parent;
  m->time_relay_hops = s->relay.selected ? s->relay.time_relay_hops : 0;
  m->boundary_clock = s->relay.selected;
  m->rc_source_held = s->relay.held_time;
  m->rc_update_age_ms = s->relay.correction_age_ms;
  m->rc_source_age_ms = s->relay.source_age_ms;
  /* Presentation-only settling state. Progress refreshes it; stale permission
   * never grants time or analog eligibility. Keep identity for at most5s after
   * the last accepted correction, and clear immediately on stop/root change. */
  static uint64_t ui_root_boot, ui_root_id, ui_progress_at;
  static uint32_t ui_source_epoch, ui_accepted;
  uint64_t candidate = s->root < 4 ? s->identities[s->root] : 0;
  bool candidate_live = s->active && !s->error && !s->closing &&
                        !atomic_get(&stopping) && !s->serving && s->root_boot &&
                        s->source_epoch && candidate && s->root != s->self &&
                        (s->self >= 4 || candidate != s->identities[s->self]);
  if (!candidate_live || ui_root_boot != s->root_boot ||
      ui_root_id != candidate || ui_source_epoch != s->source_epoch) {
    ui_root_boot = s->root_boot;
    ui_root_id = candidate;
    ui_source_epoch = s->source_epoch;
    ui_accepted = s->precision.accepted;
    ui_progress_at = 0;
  }
  if (candidate_live && s->precision.accepted != ui_accepted) {
    ui_accepted = s->precision.accepted;
    ui_progress_at = now;
  }
  m->sync_attempt =
      candidate_live &&
      (now < s->authority_until || (ui_progress_at && now >= ui_progress_at &&
                                   now - ui_progress_at < 5000000));
  if (s->profile_rc) {
    m->clock.valid = false;
  }
  m->source_eligible = s->source_eligible;
  m->gm_capable = s->gm_capable;
  m->gm_cold = s->gm_cold;
  m->admission_ms = s->admission_ms;
  m->hot_ready = s->hot_ready;
  m->hot_refusal = s->hot_refusal;
  m->precision_beat_hz = s->active && !s->closing && !s->error &&
                                 (s->serving || s->follower_clock_valid)
                             ? R2_PRECISION_HZ
                             : 0;
  r2_ui_reception(m, &s->reception, now);
  memcpy(m->lamps, s->lamps, 8);
  /* UI may project the frozen delivered map only through its independently
   * computed deadline. Worker cadence is not source evidence, and does not
   * shorten an otherwise valid map to an arbitrary50ms presentation lease. */
  bool fresh = !s->error && !s->closing && !atomic_get(&stopping);
  /* Authenticated source role and valid delivered time are independent.
   * Loss of a precision map need not erase an unchanged live root identity. */
  uint64_t self_id = s->self < 4 ? s->identities[s->self] : 0;
  uint64_t root_id = s->root < 4 ? s->identities[s->root] : 0;
  m->scope_active =
      fresh && (s->serving || (root_id && self_id && root_id != self_id &&
                              now < s->authority_until));
  m->role =
      m->scope_active ? (s->serving ? R2_UI_GM : R2_UI_FOLLOWER) : R2_UI_NO_ROLE;
  m->authenticated_gm = m->scope_active && !s->serving;
  m->local_hot_standby = fresh && s->hot_ready;
  m->gm_source_fresh = m->scope_active && s->serving &&
                       s->local_source_epoch == m->clock.source_epoch &&
                       (m->clock.fix_active || m->clock.state == R2_TIME_PPS_HOLD) && m->clock.pps_present;
  /* A nonbootstrap authenticated GR3 origin comes from the root physical
   * PPS-derived source map. Captured
   * corrections plus the locked receiver map establish synchronization to
   * that GM counter, independently of local GNSS. This is no absolute UTC or
   * output accuracy qualification, and public coarse JOIN alone cannot pass. */
  m->follower_pps_valid = m->authenticated_gm && s->follower_clock_valid &&
                          s->source_frame_ns && s->root_boot && s->source_epoch &&
                          s->precision.authorized && s->precision.locked &&
                          s->precision.fit_valid && s->precision.map_valid &&
                          now < s->service_until;
  m->sync_age_ms = UINT32_MAX;
  r2_ui_select_ble_time(m, s->follower_utc, s->time_sampled_us, now,
                        s->service_until, fresh && s->follower_clock_valid);
  /* One UI producer owns this boot-local display anchor. Permission expiry,
   * root changes and reacquisition withdraw authority above, not elapsed time.
   * Only validated local, delivered BLE or authenticated JOIN time seeds it. */
  static uint64_t display_utc, display_at;
  static bool display_valid;
  static uint32_t display_profile;
  if (s->profile_pending || display_profile != s->profile_changes) {
    display_valid = false;
    display_profile = s->profile_changes;
  }
  if (display_valid && now < display_at)
    display_valid = false;
  if (m->clock.valid && m->clock.utc_us >= 0) {
    display_utc = (uint64_t)m->clock.utc_us;
    display_at = now;
    display_valid = true;
  } else if (!display_valid && fresh && s->display_coarse_valid &&
             now >= s->display_coarse_at &&
             now - s->display_coarse_at <= INT64_MAX &&
             s->display_coarse_utc <=
                 (uint64_t)INT64_MAX - (now - s->display_coarse_at)) {
    display_utc = s->display_coarse_utc;
    display_at = s->display_coarse_at;
    display_valid = true;
  }
  m->coarse_valid = display_valid;
  m->coarse_utc_us = display_utc;
  m->coarse_at_us = display_at;
  /* Operator UI policy: <=200ns delivered RMS, with <=500ms visual loss
   * tolerance. This never modifies servo lock, map expiry or output authority.
   */
  static uint64_t face_root, face_boot, face_at, face_until;
  static uint32_t face_epoch, face_rms;
  bool changed = (candidate && face_root && candidate != face_root) ||
                 (s->root_boot && face_boot && s->root_boot != face_boot) ||
                 (s->source_epoch && face_epoch && s->source_epoch != face_epoch);
  bool hard_loss = !fresh || !s->active || s->serving || now < face_at || changed;
  if (hard_loss || (s->precision.rms_valid && s->precision.rms_ns > 200))
    face_until = 0;
  bool measured = fresh && candidate_live && m->authenticated_gm &&
                  s->follower_clock_valid && s->source_frame_ns &&
                  s->precision.authorized && s->precision.fit_valid &&
                  s->precision.map_valid && s->precision.rms_valid &&
                  s->precision.rms_ns <= 200 && now < s->service_until;
  if (measured && now <= UINT64_MAX - 500000) {
    face_root = candidate;
    face_boot = s->root_boot;
    face_epoch = s->source_epoch;
    face_at = now;
    face_until = now + 500000;
    face_rms = s->precision.rms_ns;
  }
  m->face_lock_until_us = face_until;
  m->face_rms_ns = face_rms;
}
static bool ui_details_copy(struct r2_ui_model *m,const struct r2_service_status *s,bool try_only,r2_ui_read_boundary_fn boundary,void *context){
  (void)try_only;(void)boundary;(void)context; /* Names use the supplied snapshot. */
  unsigned labels[3] = {s->root, s->root, s->coordinator};
  char *names[3] = {m->root_name, m->upstream_name, m->coordinator_name};
  for (unsigned j = 0; j < 3; j++) {
    unsigned p = labels[j];
    uint64_t id = p < 4 ? s->identities[p] : 0;
    bool known = p == s->self ||
                 ((s->follower_clock_valid || m->sync_attempt) && p == s->root) ||
                 (p < 4 && (s->authenticated_mask & (1u << p)));
    r2_ui_identity_name(names[j], known ? id : 0,
                        known ? (p == s->self ? s->name
                                 : p < 4     ? s->peer_names[p]
                                             : NULL)
                              : NULL);
  }
  if (s->relay.selected)
    r2_ui_identity_name(m->upstream_name, s->relay.parent_identity, NULL);

 return true;
}
void r2_service_ui_details(struct r2_ui_model *m,const struct r2_service_status *s){(void)ui_details_copy(m,s,false,NULL,NULL);}
bool r2_service_ui_details_try(struct r2_ui_model *m,const struct r2_service_status *s,r2_ui_read_boundary_fn boundary,void *context){return ui_details_copy(m,s,true,boundary,context);}

void r2_service_ui(struct r2_ui_model *m) {
  struct r2_service_status s;r2_service_snapshot(&s);
  r2_service_ui_logic(m,&s);
#if defined(CONFIG_BT_PER_ADV)
  r2_time_precision_snapshot(&m->pps_precision);
#endif
  r2_service_ui_details(m,&s);
}

static int follow_causal_append(char *out,size_t capacity,int start,
 const struct r2_gm7_follow_diagnostic *d,const struct gm7_scope *control,
 uint32_t control_flags,uint32_t control_role,uint32_t control_reason){
 static const char *const causes[]={"UNSUPPORTED_OWNER_PATH","CONTROL_STOPPED",
  "PT_NOT_MANAGED","PT_OWNER_ERROR","PT_CONTROL_BINDING_REFUSED","QUERY_CAPTURE_UNAVAILABLE",
  "CAPTURE_EPOCH_MISMATCH","QUERY_BEFORE_PUBLICATION","PT_SCOPE_EXPIRED","CONTROL_GRANT_EXPIRED",
  "NO_MATCHED_PHYSICAL_MAP","PHYSICAL_MAP_EXPIRED","NO_MATCHED_DATA_PERMISSION","SIGNED_DATA_PERMISSION_EXPIRED",
  "FIT_UNAVAILABLE_AT_PT_SAMPLE","OUTPUT_UNAVAILABLE_AT_PT_SAMPLE","SERVO_FAULT_AT_PT_SAMPLE",
  "UTC_UNAVAILABLE_AT_PT_SAMPLE","EFFECTIVE_PERMISSION_EXPIRED"};
 bool pt_known=d->scope.follower&&!d->scope.gm&&d->scope.broadcast&&d->scope.root_identity&&d->scope.boot;
 bool grant_known=d->grant.root_identity&&d->grant.boot&&d->grant.source_epoch&&d->grant.publication_epoch;
 bool control_known=(control_flags&1)&&control->active&&control->boot&&control->timing_epoch&&control->train;
 bool header_known=d->header_root&&d->header_boot&&d->header_source&&d->header_train&&d->header_capture&&d->header_epoch;
 bool control_match=control->active==d->grant.root_identity&&control->boot==d->grant.boot&&
  control->timing_epoch==d->grant.source_epoch&&control->train==d->grant.publication_epoch&&control->capture_gen==d->grant.remote_capture_epoch;
 bool header_match=d->header_root==d->scope.root_identity&&d->header_boot==d->scope.boot&&
  d->header_source==d->scope.source_epoch&&d->header_train==d->train&&d->header_capture==d->capture_gen&&d->header_epoch==d->counter_epoch;
 bool hf_known=pt_known&&d->paired&&d->query_epoch==d->counter_epoch;
 if(start<=0||(size_t)start>=capacity)return -ENOSPC;
 int n=start-1;
 int extra=r2_console_snprintf(out+n,capacity-(size_t)n,gm_causal,
  ",\"causal\":{\"query_kernel_us\":%llu,\"query_hf_tick\":%llu,\"query_hf_epoch\":%llu,\"capture_available\":%s,"
  "\"physical_until_hf_tick\":%llu,\"data_until_hf_tick\":%llu,\"hf_bounds_known\":%s,"
  "\"pt_scope_until_kernel_us\":%llu,\"current_grant_until_kernel_us\":%llu,\"effective_until_kernel_us\":%llu,"
  "\"utc_at_pt_sample\":%s,\"map_at_pt_sample\":%s,\"utc_readable_at_query\":%s,\"rms_ns_at_pt_sample\":%u,\"quality_bins_at_pt_sample\":%u,"
  "\"pt_managed\":%s,\"pt_stopped\":%s,\"pt_owner_error\":%d,\"binding_current\":%s,"
  "\"pt_declared_train\":%u,\"pt_declared_capture_gen\":%u,"
  "\"grant_root\":\"%016llx\",\"grant_boot\":\"%016llx\",\"grant_source_epoch\":%u,\"grant_train\":%u,\"grant_capture_gen\":%u,"
  "\"control_root\":\"%016llx\",\"control_boot\":\"%016llx\",\"control_source_epoch\":%u,\"control_train\":%u,\"control_capture_gen\":%u,\"control_flags\":%u,\"control_role\":%u,\"control_reason\":%u,"
  "\"header_root\":\"%016llx\",\"header_boot\":\"%016llx\",\"header_source_epoch\":%u,\"header_train\":%u,\"header_capture_gen\":%u,\"header_publication\":%u,\"header_hf_tick\":%llu,\"header_hf_epoch\":%llu,"
  "\"control_matches_grant\":%s,\"grant_matches_pt\":%s,\"header_matches_pt\":%s,\"refusal_bits\":%u,\"causes\":[",
  (unsigned long long)d->query_us,(unsigned long long)d->query_tick,(unsigned long long)d->query_epoch, r2_json_bool(d->paired),
  (unsigned long long)d->physical_until_tick,(unsigned long long)d->data_until_tick, r2_json_bool(hf_known),
  (unsigned long long)d->scope.until_us,(unsigned long long)d->grant.until_us,(unsigned long long)d->effective_until_us,
 r2_json_bool(d->utc_at_sample), r2_json_bool(d->map_at_sample), r2_json_bool(d->utc_readable_now),d->rms_ns,d->quality_bins,
 r2_json_bool(d->managed), r2_json_bool(d->stopped),d->owner_error, r2_json_bool(d->binding_current),
  d->scope.publication_epoch,d->scope.remote_capture_epoch,
  (unsigned long long)d->grant.root_identity,(unsigned long long)d->grant.boot,d->grant.source_epoch,d->grant.publication_epoch,d->grant.remote_capture_epoch,
  (unsigned long long)control->active,(unsigned long long)control->boot,control->timing_epoch,control->train,control->capture_gen,control_flags,control_role,control_reason,
  (unsigned long long)d->header_root,(unsigned long long)d->header_boot,d->header_source,d->header_train,d->header_capture,d->header_publication,(unsigned long long)d->header_tick,(unsigned long long)d->header_epoch,
  control_known&&grant_known?( r2_json_bool(control_match)):"null",grant_known&&pt_known?( r2_json_bool(d->scope_equal)):"null",header_known&&pt_known?( r2_json_bool(header_match)):"null",d->refusals);
 if(extra<0||(size_t)extra>=capacity-(size_t)n)return -ENOSPC;
 n+=extra;
 unsigned emitted=0;
 for(unsigned i=0;i<sizeof causes/sizeof causes[0];i++)if(d->refusals&(1u<<i)){
  extra=snprintf(out+n,capacity-(size_t)n,"%s\"%s\"",emitted?",":"",causes[i]);
  if(extra<0||(size_t)extra>=capacity-(size_t)n)return -ENOSPC;
  n+=extra;++emitted;
 }
 extra=snprintf(out+n,capacity-(size_t)n,
  "],\"signed_origin_expiry_ns\":null,\"lora_return_policy\":\"SEPARATE_OWNER_SAMPLE\",\"authority\":false}}");
 if(extra<0||(size_t)extra>=capacity-(size_t)n)return -ENOSPC;
 return n+extra;
}
int r2_gm7_diagnostic_format(char *out, size_t capacity, unsigned page,
                             const char *source, uint64_t physical_boot,
                             bool runtime_gm) {
  if(page==9){
    struct r2_gm7_follow_diagnostic d={0};
    struct gm7_scope control={0};uint32_t control_flags=0,control_role=0,control_reason=0;
    if(runtime_gm){
      /* Existing service->PT lock order. Copy/capture only; formatting runs
       * after both owners are released. No control or PT authority changes. */
      (void)k_mutex_lock(&lock,K_FOREVER);
      control=owner.scope;control_role=owner.role;control_reason=owner.reason;
      control_flags=(configured&&started?1u:0u)|(owner.failed?2u:0u)|(owner.stopped?4u:0u)|
        (input.stopped?8u:0u)|(input.fatal?16u:0u)|(resuming?32u:0u)|(owner.serving?64u:0u);
      r2_radio_service_gm7_follow_diagnostic(&d,kernel_now());
      (void)k_mutex_unlock(&lock);
    }else d.refusals=R2_FOLLOW_UNSUPPORTED;
    int n=r2_console_snprintf(out,capacity,gm_follow,
      "{\"schema\":7,\"protocol\":\"%s\",\"source\":\"%s\",\"boot\":\"%016llx\",\"page\":9,\"metric\":\"GM7_FOLLOWER_ESTIMATOR\",\"authority\":false,\"scope_current\":%s,\"root\":\"%016llx\",\"root_boot\":\"%016llx\",\"timing_epoch\":%u,\"train\":%u,\"capture_gen\":%u,\"counter_epoch\":%llu,\"sampled_us\":%llu,\"source_until_us\":%llu,\"last_correction_tick\":%llu,\"fit_count\":%u,\"fit_span_us\":%u,\"observations\":%u,\"resets\":%u,\"saturated\":%u,\"arithmetic_faults\":%u,\"unavailable\":%u,\"fit_rate\":%d,\"quality_bins\":%u,\"state_flags\":%u,\"scope_resets\":%u,\"scope_reset_bits\":%u,\"receiver_stops\":%u,\"receiver_stop_pc\":%u}",
      GM7_DIAG_PROTOCOL,source,(unsigned long long)physical_boot, r2_json_bool(d.current),
      (unsigned long long)d.scope.root_identity,(unsigned long long)d.scope.boot,
      d.scope.source_epoch,d.train,d.capture_gen,(unsigned long long)d.counter_epoch,
      (unsigned long long)d.sampled,(unsigned long long)d.until,(unsigned long long)d.last_correction,
      d.stats.count,d.stats.span_us,d.stats.observations,d.stats.resets,d.stats.saturated,
      d.stats.arithmetic_faults,d.stats.unavailable,d.stats.rate,d.stats.quality_count,d.stats.flags,
      d.scope_resets,d.scope_reset_bits,d.stops,d.stop_pc);
    return n>=0&&(size_t)n<capacity?follow_causal_append(out,capacity,n,&d,&control,control_flags,control_role,control_reason):-ENOSPC;
  }
  if(page>GM7_PEERS)return -EINVAL;
  (void)k_mutex_lock(&lock, K_FOREVER);
  bool startup_pending = runtime_gm && configured && !started && !status.error;
  int startup_error = runtime_gm && !started ? status.error : 0;
  runtime_gm = runtime_gm && started;
  if (page >= 1 && page <= GM7_PEERS) {
    unsigned i = page - 1;
    bool valid = runtime_gm && peer_display[i].valid &&
                 kernel_now() < peer_display[i].report.until;
    const struct gm7_reported_role *r = &peer_display[i].report;
    int n = r2_console_snprintf(
        out, capacity, gm_peer,
        "{\"schema\":7,\"protocol\":\"%s\",\"source\":\"%s\",\"boot\":"
        "\"%016llx\",\"page\":%u,\"available\":%"
        "s,\"peer\":\"%016llx\",\"peer_boot\":\"%016llx\",\"sender_sampled_"
        "mono_us\":%llu,\"expires_kernel_us\":%llu,\"mesh_current\":%s,"
        "\"role\":%u,\"known\":%u,\"hot_ms\":%u,\"active_ms\":%u,\"pps_ms\":%u,"
        "\"timer_basis\":\"SENDER_REPORTED_AT_SAMPLE\","
        "\"heard\":%s,\"control_fresh\":%s,\"independent_eligible_claim\":%s,"
        "\"timing_descriptor_matches\":%s,\"kind\":%u,\"admission_rc\":%d,"
        "\"authority\":false}",
        GM7_DIAG_PROTOCOL, source, (unsigned long long)physical_boot, page,
        r2_json_bool(valid),
        (unsigned long long)(valid ? peer_display[i].identity : 0),
        (unsigned long long)(valid ? peer_display[i].boot : 0),
        (unsigned long long)(valid ? r->sampled_mono_us : 0),
        (unsigned long long)(valid ? r->until : 0),
        r2_json_bool(valid && peer_display[i].current),
        valid ? r->role : 0, valid ? r->known : 0,
        (unsigned)(valid ? r->hot_ms : UINT32_MAX),
        (unsigned)(valid ? r->active_ms : UINT32_MAX),
        (unsigned)(valid ? r->pps_ms : UINT32_MAX),
 r2_json_bool(valid&&(peer_display[i].state&PEER_HEARD)),
 r2_json_bool(valid&&(peer_display[i].state&PEER_FRESH)),
 r2_json_bool(valid&&(peer_display[i].state&PEER_ELIGIBLE_CLAIM)),
 r2_json_bool(valid&&(peer_display[i].state&PEER_TIMING)),
        valid?peer_display[i].kind:0, valid?peer_display[i].admission_rc:0);
    (void)k_mutex_unlock(&lock);
    return n >= 0 && (size_t)n < capacity ? n : -ENOSPC;
  }
  bool pt_stopped=false,pt_managed=false,pt_binding=false;
  struct r2_snapshot_witness_view witness;
  r2_health_gm_witness_view(&witness);
  if(runtime_gm)r2_radio_service_gm7_state(&pt_stopped,&pt_managed,&pt_binding);
  uint64_t query_now=kernel_now();
  bool hot_available=runtime_gm&&status.active&&!status.closing&&!status.error&&
      !atomic_get(&stopping)&&!resuming&&!input.stopped&&!input.fatal&&
      diagnostic.role==GM7_W_ACTIVE&&query_now>=diagnostic.at&&
      query_now-diagnostic.at<500000&&pt_managed&&!pt_stopped&&pt_binding;
  static const char *const hot_causes[]={"NONE","SELECTED","STATUS_TIMEOUT",
      "UNREADY_TIMEOUT","INELIGIBLE","SCOPE_CHANGED","BETTER_POLICY",
      "DEPARTED","LEADER_CHANGED"};
  const char *hot_cause=diagnostic.hot_change_reason<sizeof hot_causes/sizeof hot_causes[0]?
      hot_causes[diagnostic.hot_change_reason]:"UNKNOWN";
  int n = r2_console_snprintf(
      out, capacity, gm_status,
      "{\"schema\":7,\"protocol\":\"%s\",\"source\":\"%s\",\"boot\":"
      "\"%016llx\",\"page\":0,\"available\":%s,"
      "\"startup_pending\":%s,\"startup_error\":%d,\"birth_utc_us\":%llu,"
      "\"founder\":\"%"
      "016llx\",\"term\":%llu,\"active\":\"%016llx\",\"active_boot\":\"%"
      "016llx\",\"role\":%u,\"known\":%u,\"hot_ms\":%u,\"active_ms\":%u,\"pps_"
      "ms\":%u,\"blockers_internal\":%u,\"reason\":%u,"
      "\"owner_failed\":%s,\"time_rejects\":%u,\"local_time_source\":\"%s\",\"reservation_pending\":%"
      "s,\"reservation_stage\":%u,\"reservation_rc\":%d,"
      "\"reservation_failures\":%u,\"peer_evictions\":%u,\"handover_deadline_misses\":%u,"
      "\"hot_armed\":%s,\"takeover_due\":%s,\"takeover_clock\":\"%s\","
      "\"leader_boot_overlap\":%s,"
      "\"preferred_hot\":\"%016llx\",\"preferred_hot_boot\":\"%016llx\","
      "\"hot_change_cause\":\"%s\",\"hot_changes\":%u,\"hot_change_reason\":%u,\"hot_changed_kernel_us\":%llu,"
      "\"previous_hot\":\"%016llx\",\"previous_hot_boot\":\"%016llx\",\"hot_hold_ms\":%u,"
      "\"hot_confirmation_available\":%s,\"ordinary_hot_confirmed\":%s,"
      "\"hot_confirmation_until_us\":%llu,\"management_rx\":%u,"
      "\"management_mac_valid\":%u,\"management_"
      "accepted\":%u,\"status_tx\":[%u,%u,%u,%u,%u],\"nominee_rx\":[%u,%u,%u,%u],"
      "\"event_queued\":%u,\"event_completed\":%u,\"event_"
      "failed\":%u,"
      "\"event_unsent\":%u,\"yield_request_pending\":%s,\"yield_request_result\":%d,"
      "\"pt_stopped\":%s,\"pt_managed\":%s,"
      "\"pt_binding_matches\":%s,\"snapshot_witness\":{\"version\":1,\"enabled\":%s,\"armed\":%s,\"prior_crash_blocked\":%s,\"current\":%s,\"boot\":\"%016llx\",\"sequence\":%u,\"stage\":%u,\"capture_epoch_low32\":%u,\"pending_crc32\":\"%08x\"},\"absolute_utc_error_us\":null,\"rf_timing_"
      "qualified\":false}",
      GM7_DIAG_PROTOCOL, source, (unsigned long long)physical_boot,
      r2_json_bool(configured && runtime_gm),
      r2_json_bool(startup_pending), startup_error,
      (unsigned long long)(runtime_gm ? diagnostic.birth : 0),
      (unsigned long long)(runtime_gm ? diagnostic.founder : 0),
      (unsigned long long)(runtime_gm ? diagnostic.term : 0),
      (unsigned long long)(runtime_gm ? diagnostic.active : 0),
      (unsigned long long)(runtime_gm ? diagnostic.active_boot : 0),
      runtime_gm ? diagnostic.role : GM7_W_RC,
      runtime_gm ? diagnostic.known : 0,
      (unsigned)(runtime_gm ? diagnostic.hot_ms : UINT32_MAX),
      (unsigned)(runtime_gm ? diagnostic.active_ms : UINT32_MAX),
      (unsigned)(runtime_gm ? diagnostic.pps_ms : UINT32_MAX),
      diagnostic.blockers, diagnostic.reason,
      r2_json_bool(runtime_gm && (diagnostic.flags & 2u)),
      runtime_gm ? diagnostic.time_rejects : 0,
      !runtime_gm ? "NONE" : (diagnostic.flags & 8u) ? "GNSS_PPS_MAP" :
          (diagnostic.flags & 4u) ? "FUNCTIONAL_UTC" : "NONE",
      r2_json_bool(runtime_gm && (diagnostic.flags & 1u)),
      runtime_gm ? diagnostic.reservation_stage : 0,
      runtime_gm ? (int)diagnostic.reservation_rc : 0,
      runtime_gm ? diagnostic.reservation_failures : 0,
      runtime_gm ? diagnostic.peer_evictions : 0,
      runtime_gm ? diagnostic.missed_bounds : 0,
      r2_json_bool(runtime_gm && (diagnostic.flags & 16u)),
      r2_json_bool(runtime_gm && (diagnostic.flags & 32u)),
      !runtime_gm || diagnostic.role!=GM7_W_ACTIVE ? "NONE" :
          (diagnostic.flags & 64u) ? "INHERITED_MAP" : "LOCAL_SOURCE",
      r2_json_bool(runtime_gm && (diagnostic.flags & 128u)),
      (unsigned long long)(runtime_gm?diagnostic.preferred_hot:0),
      (unsigned long long)(runtime_gm?diagnostic.preferred_hot_boot:0),
      hot_cause,diagnostic.hot_changes,diagnostic.hot_change_reason,
      (unsigned long long)diagnostic.hot_changed_at,
      (unsigned long long)diagnostic.previous_hot,
      (unsigned long long)diagnostic.previous_hot_boot,diagnostic.hot_hold_ms,
 r2_json_bool(hot_available),
 r2_json_bool(hot_available&&query_now<diagnostic.hot_confirmation_until),
      (unsigned long long)(runtime_gm?diagnostic.hot_confirmation_until:0),
      runtime_gm ? (uint32_t)atomic_get(&management_rx) : 0,
      runtime_gm ? (uint32_t)atomic_get(&management_mac) : 0,
      runtime_gm ? (uint32_t)atomic_get(&management_accepted) : 0,
      runtime_gm ? diagnostic.status.queued : 0, runtime_gm ? diagnostic.status.completed : 0,
      runtime_gm ? diagnostic.status.failed : 0, runtime_gm ? diagnostic.status.sequence : 0,
      runtime_gm ? diagnostic.status.flags : 0, runtime_gm ? diagnostic.nominee_sequence : 0,
      runtime_gm ? diagnostic.nominee_flags : 0, (unsigned)(runtime_gm ? diagnostic.nominee_age_ms : UINT32_MAX),
      runtime_gm ? diagnostic.status.rejected : 0,
      runtime_gm ? diagnostic.event_queued : 0,
      runtime_gm ? diagnostic.event_completed : 0,
      runtime_gm ? diagnostic.event_failed : 0,
      runtime_gm ? diagnostic.event_unsent : 0,
 r2_json_bool(runtime_gm&&yield_request.pending),
      runtime_gm?yield_request.result:-ENOTSUP,
 r2_json_bool(pt_stopped), r2_json_bool(pt_managed), r2_json_bool(pt_binding),
 r2_json_bool(witness.enabled), r2_json_bool(witness.armed),
 r2_json_bool(witness.prior_crash_blocked), r2_json_bool(witness.current),
      (unsigned long long)witness.boot,witness.sequence,witness.stage,
      witness.capture_epoch_low32,witness.pending_crc);
  (void)k_mutex_unlock(&lock);
  return n >= 0 && (size_t)n < capacity ? n : -ENOSPC;
}

/* Main-only nonblocking release witness; no status/source mutation. */
bool r2_normal_service_ui_lock_probe(void){
 if(k_mutex_lock(&lock,K_NO_WAIT))return false;
 (void)k_mutex_unlock(&lock);return true;
}
