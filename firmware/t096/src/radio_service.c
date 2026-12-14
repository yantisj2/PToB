#include "rf_clock.h"
/* SPDX-License-Identifier: Apache-2.0
 * Public periodic advertising/sync lifecycle, serialized with connected BLE.
 * Callbacks publish lifecycle facts only. Exact captured PDU bytes supply time.
 */
#include "radio_service.h"
#include "ble_causal_events.h"
#ifdef R2_GM7_NATIVE
#include "gm7_timing.h"
#include "gm7_controller.h"
#include "precision_schedule.h"
#include <zephyr/bluetooth/hci.h>
#include "rc_direct_calibration.h"
#include "../protocol/gm7_phase.h"
#include "../protocol/gm7_promote.h"
#endif
#include "role_announcement.h"
#include "gnss_diagnostics.h"
#include "health.h"
#include "group_precision.h"
#include "group_admission.h"
#include "ble_service.h"
#include "ble_transport.h"
#include "owner_budget.h"
#include "capture.h"
#include "radio_capture.h"
#include "radio_audit.h"
#include "rc_shadow.h"
#include "core.h"
#ifdef R2_LORA
#include "lora_source.h"
#include "lora_service.h"
#ifdef R2_LORA_FIXED500_EXPERIMENT
#include "lora_fallback.h"
#endif
#endif
#include <errno.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/sys/atomic.h>
#define R2_LOCK_UNIT 9u
#include "health_lock.h"
static struct r2_radio_precision precision;
#ifdef R2_GM7_NATIVE
static atomic_t follow_scope_resets,follow_scope_bits,follow_stops,follow_stop_pc;
#endif
static uint64_t shadow_delivery,shadow_epoch;
static struct r2_relay_origin generic_origin;
static uint64_t generic_frame;
static uint8_t generic_proof[32];
static struct r2_enrollment enrollment;
static unsigned own,service_self;
static struct bt_le_ext_adv *advertiser;
static struct r2_role_record role_status;
static const struct r2_group_config *role_group;
static uint64_t role_next_us;
static atomic_t role_sequence,role_update_errors;
static uint64_t gnss_next_us;
static atomic_t gnss_sequence;
uint32_t r2_radio_service_gnss_sequence(void){return (uint32_t)atomic_get(&gnss_sequence);}
static atomic_t gm_radio_state;
void r2_radio_service_role(const struct r2_role_record *r,const struct r2_group_config *g){
 /* Same serialized CONTROL owner as radio_service_tick; no ISR/callback work. */
 role_status=r?*r:(struct r2_role_record){0};
 if(g)role_group=g;
}
static struct bt_le_per_adv_sync *sync_object;
static struct k_spinlock cb_lock;
static bt_addr_le_t target;
static bool discovering, found, creating, established, cancelling,
    cancel_established, terminated_during_create;
static bool pa_started, ext_started, closing,pausing,public_client;
static void gm_radio_publish(void){atomic_set(&gm_radio_state,(advertiser?1u:0)|(pa_started?2u:0)|(ext_started?4u:0));}
static struct r2_group_client client_clock;
static struct r2_radio_scope client_scope;
static bool anchor_valid(const struct r2_group_client *c,uint64_t now){
 /* Coarse replay-age evidence has its own growing uncertainty budget. It is
  * not a five-second source permission or a precision fit deadline. Original
  * signed source expiry is checked separately on every timing operation. */
 return c->source&&now>=c->at&&now<r2_group_anchor_deadline(c->at,c->uncertainty_us);
}
static int64_t client_utc_offset,follower_utc_offset;
static uint64_t close_until, retry_at, updated_at, sync_until;
static bool opportunity_seen,opportunity_complete;
static uint64_t refresh_requested_until;
static uint32_t train, publication, last_overflow, last_published_capture;
static atomic_t error;
#ifdef R2_GM7_NATIVE
/* One selected direct sender's retained header floor, independent of fit.
 * Publication is compared only inside the same source/train/capture scope. */
static struct {
 uint64_t root,boot,tick,counter_epoch;
 uint32_t source,train,capture,publication;
#ifdef R2_BLE_CAUSAL_EVENTS
 uint64_t created_ns,expires_ns;int64_t utc_offset_ns;
#endif
} gm7_direct;
#ifdef R2_GM7_SURVEY
/* Protected by pt_lock, valid only for the nonzero authenticated header. */
static uint8_t direct_channels[5];
#endif
/* CONTROL changes retire in-flight PT authority, including stop/resume ABA.
 * Saturation fails closed until the existing drained owner reset. */
static uint32_t gm7_control_revision,gm7_precision_revision;
static void gm7_control_changed(void){
 if(gm7_control_revision!=UINT32_MAX)++gm7_control_revision;
 memset(&gm7_direct,0,sizeof gm7_direct);
}

#endif
static struct r2_radio_scope active_scope, native_scope;
struct pt_input {
 struct r2_radio_scope grant;
 struct r2_source_clock source;
 struct r2_enrollment roster;
 struct r2_group_client client;
 int64_t utc; uint64_t at;
 uint32_t source_epoch;bool source_ready, stopped,quality_listening;
#ifdef R2_GM7_NATIVE
 bool gm7_managed:1,gm7_busy:1; /* Existing1B padding, no generation/storage. */
#endif
};
struct pt_output {
#ifdef R2_GM7_NATIVE
 /* scope/view already belong to this same coherent mailbox snapshot. */
 struct {
  r2_servo_map_t map;
  uint64_t counter_epoch,last_correction,evaluated_tick;
  uint64_t data_until; /* Descriptive copy only; never a grant/read input. */
#ifdef R2_BLE_CAUSAL_EVENTS
  uint64_t origin_created_ns,origin_expires_ns; /* Descriptive, role/reset fenced. */
#endif
  union {
   struct {uint64_t first_tx_lo,first_tx_hi,first_tx_derived_end_hi,last_tx;
    int32_t tx_phase_us;bool first_tx_observed_complete;};
   struct r2_gm7_follow_stats follow;
  }; /* Disjoint GM/follower roles; cleared on every scope transition. */
  int64_t utc_offset_ns;
  uint32_t capture_gen,shadow_gen,phase_enclosure_us;
  bool retained;
 } gm7;
#endif
 struct r2_radio_scope scope;
 struct r2_radio_precision_view view;
 struct r2_link_quality_view quality;
 struct r2_group_client context,bootstrap;
 uint64_t utc, sampled, valid_until, source_frame, payload_until,capture_epoch,capture_tick,capture_until;
 uint32_t payload_sequence;
 uint8_t payload[R2_RELAY_AD_BYTES], address[6]; size_t length;
 bool utc_valid, acquisition;
};
#if defined(R2_GM7_NATIVE) && UINTPTR_MAX == UINT32_MAX
_Static_assert(sizeof(struct pt_input)==1128,"GM7 marker uses input padding only");
#ifdef R2_BLE_CAUSAL_EVENTS
_Static_assert(sizeof(struct pt_output)==752,"300 snapshot plus16B descriptive matched origin");
#else
_Static_assert(sizeof(struct pt_output)==736,"Original728B plus8B descriptive data deadline");
#endif
#endif
/* Thread-only mailbox. Never acquired by ISR or Bluetooth callbacks.
 * Service -> PT is the only nested mutex order; PT never acquires service. */
K_MUTEX_DEFINE(pt_lock);
#ifdef R2_GM7_NATIVE
#ifdef R2_GM7_SURVEY
bool r2_radio_service_leader_map(uint64_t root,uint64_t boot,uint32_t train,uint8_t map[5]) {
 if (k_mutex_lock(&pt_lock,K_NO_WAIT)) return false;
 bool same=root && gm7_direct.root==root && gm7_direct.boot==boot && gm7_direct.train==train;
 if (same) memcpy(map,direct_channels,5);
 (void)k_mutex_unlock(&pt_lock);
 return same;
}
#endif
void r2_radio_service_gm7_contact(uint64_t *root,uint64_t *boot,uint64_t *tick,uint64_t *epoch){
 (void)k_mutex_lock(&pt_lock,K_FOREVER);
 *root=gm7_direct.root;*boot=gm7_direct.boot;*tick=gm7_direct.tick;*epoch=gm7_direct.counter_epoch;
 (void)k_mutex_unlock(&pt_lock);
}
#endif
static struct pt_input pt_input;
static struct pt_output pt_output;
static struct r2_link_quality direct_quality;
static bool require_anchor, refresh_anchor,continuous_rc;
static uint32_t reset_requested,reset_ack,reset_flushes;
static uint32_t installed_payload,pt_cycles,pt_wall_max_us,pt_capture_age_max_us;
static uint64_t native_close_until;
static bool native_owned,native_gm_started;
static struct {
 r2_servo_clock_t servo;
 uint64_t root,boot,counter_epoch,last_available,last_accepted;
 uint32_t epoch,train,remote_capture;
#ifdef R2_GM7_NATIVE
 int64_t utc_offset_ns;
 uint32_t phase_enclosure_us;
 uint64_t phase_evaluated_tick;
#endif
 bool pending,valid;
} handoff;
void r2_radio_service_handoff_request(uint64_t root,uint64_t boot,uint32_t epoch){
 (void)k_mutex_lock(&pt_lock,K_FOREVER);
 if(handoff.root!=root||handoff.boot!=boot||handoff.epoch!=epoch){
  handoff.root=root;handoff.boot=boot;handoff.epoch=epoch;handoff.pending=true;handoff.valid=false;
 }
 (void)k_mutex_unlock(&pt_lock);
}
bool r2_radio_service_handoff_ready(uint64_t root,uint64_t boot,uint32_t epoch){
 (void)k_mutex_lock(&pt_lock,K_FOREVER);
 bool ready=!handoff.pending&&handoff.root==root&&handoff.boot==boot&&handoff.epoch==epoch;
 (void)k_mutex_unlock(&pt_lock);return ready;
}
bool r2_radio_service_handoff_take(struct r2_relay_precision *to,uint64_t root,uint64_t boot,uint32_t epoch,uint64_t counter_epoch){
 if(!to||!r2_radio_service_closed())return false;
 (void)k_mutex_lock(&pt_lock,K_FOREVER);
 bool valid=handoff.valid&&!atomic_get(&error)&&!native_owned&&pt_input.stopped&&handoff.root==root&&handoff.boot==boot&&handoff.epoch==epoch&&handoff.counter_epoch==counter_epoch&&to->self==to->relay;
 if(valid){
  /* Reindex only the same authenticated GM into the RC's local route. All
   * old radio originals/corrections remain absent. Output requires a NEW
   * authenticated origin and captured correction in the new owner. */
  to->upstream.servo=handoff.servo;to->upstream.servo.output.valid=false;to->upstream.servo.last_sequence=0;
  to->upstream.scope=(struct r2_radio_scope){.boot=boot,.source_epoch=epoch,.publication_epoch=handoff.train,.root=to->root,.follower=true};
  to->upstream.local_epoch=counter_epoch;to->upstream.train=handoff.train;to->upstream.remote_capture=handoff.remote_capture;
  to->upstream.last_available=handoff.last_available;to->upstream.last_accepted=handoff.last_accepted;
  to->root_boot=boot;to->source_epoch=epoch;
  to->remote=(struct r2_relay_route){.boot=boot,.train=handoff.train,.capture_epoch=handoff.remote_capture,.map_generation=handoff.train,.transmitter=to->root,.parent=to->root};
 }
 handoff.valid=false;(void)k_mutex_unlock(&pt_lock);return valid;
}
static struct r2_radio_scope native_grant;
K_THREAD_STACK_DEFINE(pt_stack,8192);
static struct k_thread pt_thread;
static void precision_owner(void *,void *,void *);
static uint64_t service_now(void){return k_ticks_to_us_floor64(k_uptime_ticks());}
static bool same(struct r2_radio_scope,struct r2_radio_scope);
#ifdef R2_BLE_CAUSAL_EVENTS
static bool causal_binding_locked(const struct pt_output *,uint64_t);
static bool causal_available_locked(const struct pt_output *,struct r2_radio_scope,struct r2_capture,uint64_t,bool,bool);
static void causal_locked(const struct pt_output *,struct r2_radio_scope,struct r2_capture,
 uint64_t,uint64_t,bool,bool,bool,uint32_t,uint32_t,uint32_t);
#endif
#ifdef R2_GM7_NATIVE
/* pt_lock held. Also used at the PT export/commit boundary, not only readers. */
static bool gm7_bound_locked(struct pt_output *out,uint64_t now){
 if(!pt_input.gm7_managed)return true;
 uint64_t until=pt_input.grant.until_us;
 bool identity_follow=out->scope.follower&&!out->scope.gm&&pt_input.grant.follower&&
  !pt_input.grant.gm&&out->scope.root_identity==pt_input.grant.root_identity&&out->scope.boot==pt_input.grant.boot;
 bool current=!pt_input.stopped&&!atomic_get(&error)&&(identity_follow||same(out->scope,pt_input.grant))&&
  (!out->scope.gm||(pt_input.source_ready&&pt_input.source_epoch==r2_radio_local_epoch(out->scope)));
 if(out->scope.until_us>until)out->scope.until_us=until;
 if(out->valid_until>until)out->valid_until=until;
 if(out->context.until>until)out->context.until=until;
 if(out->context.map_until>until)out->context.map_until=until;
 if(out->bootstrap.until>until)out->bootstrap.until=until;
 bool live=current&&now>=out->sampled&&now<out->scope.until_us;
 if(!live){out->scope.gm=out->scope.follower=false;out->view.authorized=false;
  out->context.passive=false;out->bootstrap.source=false;out->acquisition=false;}
 if(!live||now>=out->valid_until){
  out->view.map_valid=out->view.locked=false;out->utc_valid=out->context.source=false;
 }
 return live;
}
#endif
static void output_read(struct pt_output *out,uint64_t now){
 (void)k_mutex_lock(&pt_lock,K_FOREVER);*out=pt_output;bool stopped=pt_input.stopped;bool source_ready=pt_input.source_ready;uint32_t epoch=pt_input.source_epoch;
#ifdef R2_GM7_NATIVE
 bool managed=pt_input.gm7_managed;
 (void)gm7_bound_locked(out,service_now());
#endif
 (void)k_mutex_unlock(&pt_lock);
 /* The snapshot can advance while a caller waits/preempts. Validate it at
  * a fresh post-copy time, never the caller's earlier observation time. */
 now=service_now();
#ifdef R2_GM7_NATIVE
 if(managed&&(now<out->sampled||now>=out->scope.until_us)){
  out->scope.gm=out->scope.follower=false;out->acquisition=false;
  out->view.authorized=out->view.map_valid=out->view.locked=false;
  out->utc_valid=out->context.source=out->context.passive=out->bootstrap.source=false;
 }
#endif
 /* PT goes idle when its coarse anchor expires. Bound the copied acquisition
  * request too, so that stale output cannot keep PA discovery ahead of the
  * fresh authenticated JOIN needed to recover. This grants no time authority. */
 out->acquisition=out->acquisition&&!stopped&&now>=out->bootstrap.at&&
   (
#ifdef R2_GM7_NATIVE
    managed&&out->bootstrap.uncertainty_us==UINT32_MAX ?
      now<out->bootstrap.until&&now<out->scope.until_us :
#endif
    now<r2_group_anchor_deadline(out->bootstrap.at,out->bootstrap.uncertainty_us));
 if(out->scope.gm&&(!source_ready||epoch!=r2_radio_local_epoch(out->scope))){out->scope.gm=false;out->view.authorized=false;}
 if(stopped||now<out->sampled||now>=out->scope.until_us){out->scope.gm=false;if(stopped||!out->acquisition)out->scope.follower=false;out->view.authorized=false;}
 struct r2_capture capture;
 bool capture_valid=r2_capture_now(&capture)&&capture.epoch==out->capture_epoch&&capture.tick>=out->capture_tick&&capture.tick<out->capture_until;
 if(!capture_valid||stopped||now<out->sampled||now>=out->valid_until){out->view.map_valid=out->view.locked=false;out->utc_valid=out->context.source=false;}
}
void r2_radio_service_source(const struct r2_source_clock *source,bool ready,uint32_t epoch){
 (void)k_mutex_lock(&pt_lock,K_FOREVER);
#ifdef R2_LORA
 /* Use the current selected grant. The last published result can still be
  * GM during a handoff to FOLLOW; its local GNSS is no longer TX authority. */
 bool withdraw_own=!ready&&pt_input.grant.gm&&!pt_input.grant.follower;
#endif
 pt_input.source=*source;pt_input.source_ready=ready;pt_input.source_epoch=epoch;(void)k_mutex_unlock(&pt_lock);
#ifdef R2_LORA
 /* A follower's local PPS is a witness only, never its export permission. */
 if(withdraw_own)r2_lora_source_withdraw();
#endif
}
void r2_radio_service_activate(void){(void)k_mutex_lock(&pt_lock,K_FOREVER);pt_input.stopped=false;handoff.root=0;handoff.pending=handoff.valid=false;(void)k_mutex_unlock(&pt_lock);}
static void withdraw_at(uint32_t reason,uint32_t generation,uint32_t caller_pc,bool known){
 (void)reason;(void)generation;(void)caller_pc;(void)known;
#ifdef R2_GM7_NATIVE
 atomic_inc(&follow_stops);
 atomic_set(&follow_stop_pc,caller_pc);
#endif
#ifdef R2_GM7_NATIVE
 (void)k_mutex_lock(&pt_lock,K_FOREVER);
 if(pt_input.gm7_managed){
#ifdef R2_BLE_CAUSAL_EVENTS
  struct r2_capture at={0};uint64_t sampled=service_now();bool paired=r2_capture_now_at(&at,&sampled);
  uint64_t detected=service_now();
  bool bound=causal_binding_locked(&pt_output,detected);
  /* A deadline already expired before this call remains the episode onset;
   * the actual retirement is then only a subsequent material cause. */
  causal_locked(&pt_output,pt_output.scope,at,sampled,detected,paired,bound,false,UINT32_MAX,0,0);
#endif
  if(!pt_input.stopped)gm7_control_changed();
  pt_input.stopped=true;
#ifdef R2_BLE_CAUSAL_EVENTS
  causal_locked(&pt_output,pt_output.scope,at,sampled,service_now(),paired,false,true,
    known?reason:UINT32_MAX,generation,caller_pc);
#endif
#ifdef R2_LORA
  r2_lora_source_withdraw();
#endif
  r2_shadow_normal_withdraw();(void)k_mutex_unlock(&pt_lock);return;
 }
 (void)k_mutex_unlock(&pt_lock);
#endif
#ifdef R2_LORA
 r2_lora_source_withdraw();
#endif
 (void)k_mutex_lock(&pt_lock,K_FOREVER);pt_input.stopped=true;(void)k_mutex_unlock(&pt_lock);
}
void r2_radio_service_withdraw(void){withdraw_at(UINT32_MAX,0,(uint32_t)(uintptr_t)__builtin_return_address(0),false);}
#ifdef R2_BLE_CAUSAL_EVENTS
void r2_radio_service_gm7_withdraw_cause(uint32_t reason,uint32_t generation){
 withdraw_at(reason,generation,(uint32_t)(uintptr_t)__builtin_return_address(0),true);
}
#endif
static void fault(int rc) {
  if(rc)atomic_cas(&error,0,rc);
}
static bool same(struct r2_radio_scope a, struct r2_radio_scope b) {
  return ((a.root_identity&&b.root_identity)?a.root_identity==b.root_identity:a.root==b.root) && a.boot == b.boot &&
         a.source_epoch == b.source_epoch && a.local_source_epoch == b.local_source_epoch && a.publication_epoch == b.publication_epoch && a.gm == b.gm &&
         a.follower == b.follower && a.broadcast == b.broadcast;
}
static void scan_received(const struct bt_le_scan_recv_info *info,
                          struct net_buf_simple *data) {
  k_spinlock_key_t k = k_spin_lock(&cb_lock);
  if (discovering && info->sid == 12 && info->interval == R2_PRECISION_INTERVAL_UNITS &&
      bt_addr_le_eq(info->addr, &target))
    found = true;
  k_spin_unlock(&cb_lock, k);
}
static bool object_matches(struct bt_le_per_adv_sync *object,
                           const bt_addr_le_t *addr, uint8_t sid) {
  if (sid != 12 || !bt_addr_le_eq(addr, &target) ||
      (sync_object != object && !(creating && !sync_object)))
    return false;
  if (!sync_object)
    sync_object = object;
  return true;
}
static void synced(struct bt_le_per_adv_sync *object,
                   struct bt_le_per_adv_sync_synced_info *info) {
  k_spinlock_key_t k = k_spin_lock(&cb_lock);
  if (object_matches(object, info->addr, info->sid))
    established = true;
  k_spin_unlock(&cb_lock, k);
}
static void terminated(struct bt_le_per_adv_sync *object,
                       const struct bt_le_per_adv_sync_term_info *info) {
  k_spinlock_key_t k = k_spin_lock(&cb_lock);
  if (object_matches(object, info->addr, info->sid)) {
    if (creating)
      terminated_during_create = true;
    sync_object = NULL;
    established = creating = cancelling = false;
    found = false;sync_until=0;
  }
  k_spin_unlock(&cb_lock, k);
}
static struct bt_le_scan_cb scan_cb = {.recv = scan_received};
static struct bt_le_per_adv_sync_cb sync_cb = {.synced = synced,
                                               .term = terminated};
int r2_radio_service_init(unsigned self, const struct r2_enrollment *r) {
  if (!r || self >= r->count)
    return -EINVAL;
  own = service_self = self;
  enrollment = *r;
  pt_input.roster=*r;pt_input.stopped=true;
  bt_le_scan_cb_register(&scan_cb);
  int rc=bt_le_per_adv_sync_cb_register(&sync_cb);
  if(!rc){k_thread_create(&pt_thread,pt_stack,K_THREAD_STACK_SIZEOF(pt_stack),precision_owner,NULL,NULL,NULL,8,0,K_NO_WAIT);k_thread_name_set(&pt_thread,"r2_precision");}
  return rc;
}
void r2_radio_service_roster(const struct r2_enrollment *r){(void)k_mutex_lock(&pt_lock,K_FOREVER);pt_input.roster=*r;(void)k_mutex_unlock(&pt_lock);}
static void begin_close(uint64_t now) {
  r2_ble_precision_draining(true);
  if (!closing) {
    closing = true;
    (void)k_mutex_lock(&pt_lock,K_FOREVER);native_gm_started=false;
    close_until = now + 2000000;
    /* PT may have withdrawn first. Consume that original intent even after
     * its scope recovers; CONTROL cannot renew its resource-drain deadline. */
    if(native_close_until&&native_close_until<close_until)close_until=native_close_until;
    native_close_until=close_until;(void)k_mutex_unlock(&pt_lock);
  }
  k_spinlock_key_t k = k_spin_lock(&cb_lock);
  discovering = false;
  k_spin_unlock(&cb_lock, k);
  r2_ble_precision_discovery(false);

}
static void close_poll(uint64_t now) {
  if (advertiser) {
    int rc = 0;
    if (ext_started) {
      rc = bt_le_ext_adv_stop(advertiser);
      if (!rc)
        ext_started = false;
    }
    if (!rc && pa_started) {
      rc = bt_le_per_adv_stop(advertiser);
      if (!rc)
        pa_started = false;
    }
    if (!rc) {
      rc = bt_le_ext_adv_delete(advertiser);
      if (!rc)
        advertiser = NULL;
    }
    fault(rc);
  }
  k_spinlock_key_t k = k_spin_lock(&cb_lock);
  struct bt_le_per_adv_sync *object = sync_object;
  bool issue = object && (!cancelling || (established && !cancel_established));
  if (issue) {
    cancelling = true;
    cancel_established = established;
  }
  k_spin_unlock(&cb_lock, k);
  if (issue) {
    int rc = bt_le_per_adv_sync_delete(object);
    /* A natural termination may win between the callback snapshot and delete.
     * The public lookup proves release; never treat a still-owned object as
     * closed merely because delete returned an error. */
    if (rc && bt_le_per_adv_sync_lookup_addr(&target, 12) == object)
      fault(rc);
  }
  if (object && !bt_le_per_adv_sync_lookup_addr(&target, 12)) {
    k = k_spin_lock(&cb_lock);
    if (sync_object == object) {
      sync_object = NULL;
      creating = established = cancelling = false;
    }
    k_spin_unlock(&cb_lock, k);
  }
  struct r2_radio_capture_stats capture;
  r2_radio_capture_stats(&capture);
  k = k_spin_lock(&cb_lock);
  bool pending = sync_object || creating;
  k_spin_unlock(&cb_lock, k);
  r2_ble_sync_acquiring(pending);
  /* HCI closure may sleep across the original deadline. Require a fresh
   * observation of release; synchronous cleanup cannot erase late ownership. */
  uint64_t observed=service_now();if(observed<now)observed=now;
  if(observed>=close_until)fault(-ETIMEDOUT);
  if (!advertiser && !pending && !capture.armed) {
    r2_ble_precision_draining(false);
    closing = false;
    (void)k_mutex_lock(&pt_lock,K_FOREVER);native_close_until=0;native_owned=false;(void)k_mutex_unlock(&pt_lock);
    if(!pausing){native_scope = (struct r2_radio_scope){0};retry_at = now + 250000;}
    pausing=false;sync_until=0;
  }
  gm_radio_publish(); /* Includes direct stop/close paths without another tick. */
}
void r2_radio_service_stop(uint64_t now) {
  r2_radio_service_withdraw();begin_close(now);
  close_poll(now);
}
bool r2_radio_service_closed(void) {
  k_spinlock_key_t k = k_spin_lock(&cb_lock);
  bool pending = sync_object || creating;
  k_spin_unlock(&cb_lock, k);
  struct r2_radio_capture_stats capture;
  r2_radio_capture_stats(&capture);
  /* Resource closure is independent of the retained fault. Including error
   * here keeps a drained ENOBUFS owner permanently stuck in shutdown. */
  return !closing && !advertiser && !pending && !capture.armed;
}
int r2_radio_service_error(void) { return atomic_get(&error); }
static uint64_t decoded_frame;
static int generic_decode(struct r2_precision_packet *out,const uint8_t *ad,size_t length){
 struct r2_relay_packet p;int rc=r2_group_relay_decode3(&p,ad,length,&enrollment.group,enrollment.identity);
 if(rc)return rc;
 if(p.route.depth)return -EACCES;
 decoded_frame=p.origin.frame_ns;
 *out=(struct r2_precision_packet){.boot=p.origin.boot,.created_ns=p.origin.created_ns,
  .expires_ns=p.origin.expires_ns,.utc_offset_ns=p.origin.utc_offset_ns,.source_epoch=p.origin.source_epoch,
  .train=p.route.train,.publication=p.route.publication,.capture_epoch=p.route.capture_epoch,
  .root=p.origin.root,.flags=1,.count=p.count};
 for(unsigned i=0;i<p.count;i++)out->correction[i]=(struct r2_precise_correction){
  p.correction[i].publication,p.correction[i].event,p.correction[i].channel,
  p.correction[i].ticks,p.correction[i].generation,p.origin.expires_ns};
 return 0;
}
/* A prospective grant has no serving authority. Only a validated physical
 * TX in the overlap can carry its first correction. Keep the old original's
 * signed deadline in sent[] and track independent source coverage here. */
static uint64_t overlap_start, overlap_until;
static uint32_t overlap_publication;
static uint64_t overlap_followed;
static bool overlap_retried;
/* A prepared grant can race the controller's last use of the old PDU.
 * Only a captured original with independently sufficient source coverage may
 * supply a correction in the new grant. Never rewrite its signed expiry. */
static struct {
 uint64_t old_created, old_expires;
 struct { uint64_t ticks, until; } capture[2];
} rollover;
static void overlap_capture(const struct r2_precision_packet *original,uint64_t expiry,
                            uint64_t ticks){
 if(!overlap_start){
  if(!rollover.old_expires)return;
  rollover.capture[1]=rollover.capture[0];
  rollover.capture[0].ticks=ticks;
  rollover.capture[0].until=original->created_ns==rollover.old_created &&
     original->expires_ns==rollover.old_expires &&
     original->utc_offset_ns==generic_origin.utc_offset_ns &&
     original->boot==generic_origin.boot && original->source_epoch==generic_origin.source_epoch
     ? expiry : 0;
  return;
 }
 if(original->created_ns==generic_origin.created_ns &&
    original->expires_ns==generic_origin.expires_ns && original->utc_offset_ns==generic_origin.utc_offset_ns){
  overlap_publication=original->publication;
  overlap_followed=original->count?original->correction[0].ticks:0;
  if(expiry<overlap_until)overlap_until=expiry;
 }else overlap_start=0;
}
static int generic_encode(uint8_t ad[190],const struct r2_precision_packet *p){
 /* RC2 needed up to 623ms from grant issue to a matched correction during
  * ordinary reception. Reserve another two 62.5ms advertising events when a
  * fresh physical source can roll the grant. The signed grace neither keeps
  * the GM source live nor changes the receiver's physical age limits. */
 const uint64_t renew_below_ns=750000000,serving_margin_ns=250000000;
 const uint64_t max_lifetime_ns=1650000000;
 if(p->expires_ns<=p->created_ns)return -ESTALE;
 if(p->expires_ns>INT64_MAX-serving_margin_ns||p->created_ns>INT64_MAX-max_lifetime_ns)
  return -EOVERFLOW;
 uint64_t permit=p->expires_ns+serving_margin_ns;
 bool same_origin=generic_origin.boot==p->boot&&generic_origin.source_epoch==p->source_epoch&&
  generic_origin.frame_ns==generic_frame&&generic_origin.utc_offset_ns==p->utc_offset_ns&&
  p->created_ns>=generic_origin.created_ns&&p->created_ns<generic_origin.expires_ns;
 bool restriction=same_origin&&permit<generic_origin.expires_ns;
 bool renew=same_origin&&generic_origin.expires_ns-p->created_ns<=renew_below_ns&&
            p->expires_ns>generic_origin.expires_ns;
 uint64_t issued=p->created_ns;
 bool bridge=false;
 if(renew&&generic_frame&&p->count&&generic_origin.expires_ns-issued>serving_margin_ns){
  /* Begin an overlap under the current proof. A missing physical
   * capture never delays the next preparation. */
  if(!overlap_start){
   overlap_publication=0;
   overlap_retried=false;
   overlap_start=issued;
   overlap_until=p->expires_ns;
   renew=false;
  }else{
   uint64_t ticks=p->correction[0].ticks;
   uint64_t tx=ticks<=UINT64_MAX/125?ticks*125/2:0;
   if(overlap_publication&&overlap_publication==p->correction[0].publication&&
      tx>=overlap_start&&tx<issued&&overlap_until>generic_origin.expires_ns){
    /* A delayed PDU did not carry the preceding event's follow-up.
     * Give that original one final carrier under its existing grant, only
     * with a complete interval of margin. A retry cannot rearm the wait. */
    if(!overlap_retried && p->count==2 &&
       p->correction[1].ticks!=overlap_followed &&
       generic_origin.expires_ns-issued>serving_margin_ns+R2_PRECISION_INTERVAL_NS){
     overlap_retried=true;
     renew=false;
    }else{
     issued=overlap_start;
     bridge=true;
     if(permit>overlap_until+serving_margin_ns)permit=overlap_until+serving_margin_ns;
    }
   }
  }
 }
 if(!same_origin||renew||p->expires_ns<=generic_origin.expires_ns)overlap_start=0;
 if(restriction||!same_origin||renew){
  memset(&rollover,0,sizeof rollover);
  if(bridge){
   rollover.old_created=generic_origin.created_ns;
   rollover.old_expires=generic_origin.expires_ns;
   rollover.capture[0].ticks=p->correction[0].ticks;
   rollover.capture[0].until=overlap_until;
  }
 }
 if(restriction){
  generic_origin.expires_ns=permit;
 }else if(!same_origin||renew){
  const uint64_t ceiling=issued+max_lifetime_ns;
  if(permit>ceiling)permit=ceiling;
  generic_origin=(struct r2_relay_origin){p->root,(p->root+1)%4,p->boot,p->source_epoch,
   issued,permit,generic_frame,p->utc_offset_ns,0,0};
 }
 if(restriction||!same_origin||renew){
  int rc=r2_group_origin_sign3(generic_proof,&generic_origin,&enrollment.group,enrollment.identity);if(rc)return rc;
 }
 struct r2_relay_packet q={.origin=generic_origin,.route={.transmitter=p->root,.parent=p->root,
  .boot=p->boot,.train=p->train,.publication=p->publication,.capture_epoch=p->capture_epoch,
  .map_generation=p->train,.bound_ns=R2_RELAY_BOUND_UNKNOWN}};
 for(unsigned i=0;i<p->count;i++){
  const struct r2_precise_correction *c=&p->correction[i];
  uint64_t coverage=c->expires_ns;
  if(rollover.old_expires && c->ticks==rollover.capture[i].ticks &&
     rollover.capture[i].until>coverage)coverage=rollover.capture[i].until;
  if(!generic_frame||c->ticks>UINT64_MAX/125||c->ticks*125/2<generic_origin.created_ns||
     c->ticks*125/2>=generic_origin.expires_ns||coverage>INT64_MAX-serving_margin_ns||
     coverage+serving_margin_ns<generic_origin.expires_ns)continue;
  /* Source-clock revisions qualify each captured sample upstream. GR route
   * generation fences this transport train, including count-zero envelopes. */
  q.correction[q.count++]=(struct r2_relay_correction){c->publication,c->event,c->channel,c->ticks,p->train};
 }
 return r2_group_relay_encode3(ad,&q,generic_proof,&enrollment.group,enrollment.identity);
}
static bool pt_public_client;
static void follower_poll(uint64_t now) {
  /* Public clients already budget the first200ms for urgent guest initiation.
   * Do not grab sync acquisition first and block that same transient owner.
   * This is admission ordering inside the existing window, not extra RX duty. */
  if(pt_public_client&&!sync_object&&!creating&&
     r2_ble_admission_reserves_scan(now)){
    discovering=false;r2_ble_sync_acquiring(false);r2_ble_precision_discovery(false);return;
  }
  k_spinlock_key_t snapshot = k_spin_lock(&cb_lock);
  bool timed_out = sync_until && !established && now >= sync_until;
  k_spin_unlock(&cb_lock, snapshot);
  if (timed_out) {
    begin_close(now);
    close_poll(now);
    return;
  }
  k_spinlock_key_t k = k_spin_lock(&cb_lock);
  bool need = !sync_object && !creating;
  discovering = need;
  bool create = need && now>=retry_at && (found||pt_public_client||native_scope.broadcast) && !r2_ble_initiating();
  if (create) {
    creating = true;
    if(!sync_until)sync_until = now + 2000000;
    terminated_during_create = false;
    cancel_established = false;
  }
  bool acquiring = creating || (sync_object && !established);
  k_spin_unlock(&cb_lock, k);
  r2_ble_sync_acquiring(acquiring);
  r2_ble_precision_discovery(need||(pt_public_client&&sync_object&&!established));
  if (!create)
    return;
  struct bt_le_per_adv_sync_param param = {
      .sid = 12, .skip = 0, .timeout = 100};
  bt_addr_le_copy(&param.addr, &target);
  struct bt_le_per_adv_sync *object = NULL;
  int rc = bt_le_per_adv_sync_create(&param, &object);
  k = k_spin_lock(&cb_lock);
  if (!rc && !terminated_during_create) {
    if (sync_object && sync_object != object)
      fault(-EFAULT);
    else
      sync_object = object;
  }
  creating = false;
  k_spin_unlock(&cb_lock, k);
  /* The pinned host maps HCI Command Disallowed to EACCES and cleans up
   * failed create objects. Retry that controller contention only when no
   * object escaped, under the SAME original two-second acquisition bound.
   * This is not an authentication error or permission extension. */
  if(!object&&(rc==-EACCES||rc==-EBUSY||rc==-EAGAIN)){retry_at=now+20000;return;}
  fault(rc);
}

/* PT is the sole owner of capture associations, origin MACs, servo and maps.
 * No Bluetooth calls, admission crypto, GATT completion wait, or formatting. */
static uint64_t follower_frame;
static int prepare_data(const struct r2_source_clock *source,struct r2_capture current,uint64_t now,struct pt_output *out){
 uint64_t ns,generation,expiry;int64_t translated;
 if(!r2_source_utc_read(source,current,r2_radio_local_epoch(active_scope),&translated)||!r2_source_clock_read(source,current,&ns,&generation)||!r2_source_clock_expiry(source,current,&expiry)||ns>INT64_MAX||active_scope.until_us<=now)return -ESTALE;
 uint64_t permit=active_scope.until_us-now;
 if(permit<=1500000&&permit*1000<=UINT64_MAX-ns&&ns+permit*1000<expiry)expiry=ns+permit*1000;
 if(publication==UINT32_MAX)return -EOVERFLOW;
 struct r2_precision_packet p={.boot=active_scope.boot,.source_epoch=active_scope.source_epoch,.root=own,.train=train,.publication=++publication,.capture_epoch=current.epoch,.flags=1,.created_ns=ns,.expires_ns=expiry,.utc_offset_ns=source->utc_offset_ns,.count=precision.sent_count};
 memcpy(p.correction,precision.sent,sizeof p.correction);
 out->length=enrollment.group.id?R2_RELAY_AD_BYTES:R2_PRECISION_AD_BYTES;
 int rc=enrollment.group.id?generic_encode(out->payload,&p):r2_precision_encode(out->payload,&p,enrollment.key[own]);
 if(!rc){out->payload_until=now+(expiry-ns)/1000;out->payload_sequence=publication;updated_at=now;last_published_capture=precision.accepted;}
 return rc;
}
/* Control admission is independent of delivered-clock ownership. Local source
 * qualification may open control discovery, but an empty grant cannot evict a
 * still bounded authenticated BLE anchor. Only the PT owner reads client_clock. */
static bool direct_grant_live(const struct pt_input *in,uint64_t now){
 const struct r2_radio_scope *g=&in->grant;
#ifdef R2_GM7_NATIVE
 if(in->gm7_managed&&g->follower&&!g->gm)
  return !in->stopped&&g->root<in->roster.count&&g->boot&&
      g->root_identity==in->roster.identity[g->root];
#endif
 return !in->stopped&&g->root<in->roster.count&&g->boot&&g->source_epoch&&
  g->publication_epoch&&now<g->until_us&&
  (g->follower||(g->gm&&in->source_ready&&in->source_epoch==r2_radio_local_epoch(*g)));
}
/* Ordinary RC causal JOIN anchor; broadcast GMs never enter this path. */
static bool grant_anchor_valid(const struct pt_input *in,const struct r2_group_client *c,uint64_t now){
 (void)in;return anchor_valid(c,now);
}
static bool selected_anchor(const struct pt_input *in,const struct r2_group_client *c,uint64_t now){
 const struct r2_radio_scope *g=&in->grant;
 /* The current producer anchor may arrive after control promotion but before
  * PT ever observed passive mode. Only the actual selected remote root/boot
  * may bootstrap acquisition; own ACTIVE and unrelated coarse JOINs cannot.
  * Known SERVICE epoch/train must match. All original anchor/source bounds
  * remain separate from the control role and the eventual captured PA map. */
 return !in->stopped&&g->boot&&c->source_epoch&&c->publication&&g->root<in->roster.count&&g->root!=service_self&&
  in->roster.identity[g->root]&&c->root==in->roster.identity[g->root]&&c->boot==g->boot&&
  (!g->source_epoch||c->source_epoch==g->source_epoch)&&
  (!g->publication_epoch||c->publication==g->publication_epoch)&&grant_anchor_valid(in,c,now);
}
static bool retain_public_timing(const struct pt_input *in,uint64_t now){
 bool selected=in->grant.boot&&in->grant.root<in->roster.count&&in->roster.identity[in->grant.root];
 return !in->client.passive&&!in->stopped&&!direct_grant_live(in,now)&&
  ((public_client&&grant_anchor_valid(in,&client_clock,now)&&(!selected||selected_anchor(in,&client_clock,now)))||selected_anchor(in,&in->client,now));
}
#ifdef R2_LORA_FIXED500_EXPERIMENT
static bool __attribute__((noinline)) lora_follower_quality(const struct r2_radio_precision_view *view,uint64_t tick){
 return view->authorized&&view->map_valid&&view->fit_valid&&!precision.servo.fault&&
  view->rms_valid&&view->rms_ns<R2_SERVO_ATTEMPT_GATE_NS&&r2_servo_attempt_quality(&precision.servo)&&
  r2_servo_pll_phase_remaining(&precision.servo,tick)<=R2_SERVO_ATTEMPT_GATE_NS;
}
#endif
#ifdef R2_LORA
static uint64_t __attribute__((noinline)) lora_broadcast_limit(const r2_servo_map_t *delivered,uint64_t limit){
    /* Freeze the BLE-only LoRa cap in capture coordinates. Re-pairing the
     * same map with kernel microseconds otherwise loses fractional ticks and
     * repeatedly fences startup. These conservative caps can only shorten
     * the existing 1.5s guarded permission and authenticated data expiry. */
    const uint64_t life=UINT64_C(1496998)*16;
    if(precision.last_available<delivered->delivery||delivered->delivery>UINT64_MAX-life||precision.data_until<16)limit=0;
    else{
     uint64_t stable=delivered->delivery+life;
     /* Start with the same conservative conversion envelope used by signed
      * permission restrictions. Otherwise a sub-microsecond expiry clip
      * converts an unguarded accepted-pair deadline into a ~3ms shortening
      * of an unchanged LoRa formula, repeatedly restarting its hardware.
      * Freeze this cap to the original formula/UTC expiry; current data
      * restrictions below it still fence, and duplicates cannot renew it. */
     uint64_t room=delivered->anchor>=0&&precision.origin_expires_ns>(uint64_t)delivered->anchor?
      (precision.origin_expires_ns-(uint64_t)delivered->anchor)/1000:0;
     const uint64_t guard=1650000/500+101;
     if(room<=guard||room-guard>(UINT64_MAX-delivered->delivery)/16)stable=0;
     else{uint64_t origin=delivered->delivery+(room-guard)*16;if(stable>origin)stable=origin;}
     if(stable>precision.data_until-16)stable=precision.data_until-16;
     if(limit>stable)limit=stable;
    }
 return limit;
}
#endif
static void precision_step(uint64_t now){
 bool request_refresh=false,request_anchor=false;struct pt_input in;struct pt_output out;
 /* PT is the sole output writer: reading its previous value needs no lock.
  * Keep the entire multi-producer input snapshot coherent under its own lock. */
 (void)k_mutex_lock(&pt_lock,K_FOREVER);
#ifdef R2_GM7_NATIVE
 pt_input.gm7_busy=true;
 uint32_t control_revision=gm7_control_revision;
#endif
 out=pt_output;in=pt_input;
#ifdef R2_GM7_NATIVE
 bool broadcast=in.gm7_managed&&in.grant.follower&&!in.grant.gm;
 if(broadcast){
  in.client=(struct r2_group_client){0};
  in.grant.until_us=INT64_MAX;in.grant.broadcast=true;
  if(gm7_direct.root==in.grant.root_identity&&gm7_direct.boot==in.grant.boot){
   in.grant.source_epoch=gm7_direct.source;in.grant.publication_epoch=gm7_direct.train;
   in.grant.remote_capture_epoch=gm7_direct.capture;
  }
 }
#endif
 (void)k_mutex_unlock(&pt_lock);
#ifdef R2_GM7_NATIVE
 if(in.gm7_managed&&gm7_precision_revision!=control_revision){
  r2_radio_precision_scope(&precision,(struct r2_radio_scope){0},0);
  gm7_precision_revision=control_revision;
 }
#endif
 if(retain_public_timing(&in,now)){
  /* Retain the original anchor if admission has no replacement. Never create
   * a new timestamp or extend its source/replay deadlines here. */
  if(!selected_anchor(&in,&in.client,now)&&public_client&&grant_anchor_valid(&in,&client_clock,now))in.client=client_clock;
  in.client.passive=true;
 }
 if(in.grant.root<in.roster.count)in.grant.root_identity=in.roster.identity[in.grant.root];
 if(!public_client)enrollment=in.roster;
 /* A refreshed causal JOIN anchor changes context, never the signed PA map. */
 if(in.client.at!=client_clock.at||in.client.passive!=public_client){
  bool was_public=public_client;public_client=in.client.passive;client_clock=in.client;
  if(!public_client){
   /* Same-source promotion changes roster representation, not the clock. */
   if(was_public&&same(active_scope,in.grant))follower_utc_offset=client_utc_offset;
   enrollment=in.roster;own=service_self;
  }
  if(public_client&&client_clock.source){own=0;enrollment.count=2;memset(enrollment.identity,0,sizeof enrollment.identity);enrollment.identity[0]=in.roster.identity[0];enrollment.identity[1]=client_clock.root;
   uint8_t address[16];r2_group_pair_key(address,&enrollment.group,client_clock.root,client_clock.root);memcpy(enrollment.address[1],address,6);enrollment.address[1][5]|=0xc0;
   client_scope=(struct r2_radio_scope){.boot=client_clock.boot,.until_us=client_clock.until,.source_epoch=client_clock.source_epoch,.publication_epoch=client_clock.publication,.root_identity=client_clock.root,.root=1,.follower=true};
#ifdef R2_GM7_NATIVE
   if(in.gm7_managed)client_scope.remote_capture_epoch=in.grant.remote_capture_epoch;
#endif
   if(!was_public&&same(active_scope,client_scope))client_utc_offset=follower_utc_offset;
  }else if(public_client)client_scope=(struct r2_radio_scope){0};
 }
 struct r2_radio_scope scope=public_client?client_scope:in.grant;
 int64_t utc=in.utc;
 if(public_client){
  if(client_clock.source&&client_scope.until_us&&now>=client_scope.until_us&&now-client_scope.until_us>=1500000&&refresh_requested_until!=client_scope.until_us){refresh_requested_until=client_scope.until_us;request_refresh=true;}
  if(!grant_anchor_valid(&in,&client_clock,now))scope=(struct r2_radio_scope){0};
  utc=client_clock.source?(int64_t)(client_clock.utc_us+now-client_clock.at)*1000:-1;
 }else if(utc>=0&&now>=in.at&&(now-in.at)<(uint64_t)(INT64_MAX-utc)/1000)utc+=(int64_t)(now-in.at)*1000;
 const struct r2_source_clock *source=&in.source;
 struct r2_capture current={0};bool captured=r2_capture_now(&current);
 bool acquisition=public_client&&grant_anchor_valid(&in,&client_clock,now)&&scope.follower;out.acquisition=acquisition&&!in.stopped;
 if(in.stopped||!captured||(!acquisition&&scope.until_us<=now)||scope.root>=enrollment.count||(scope.gm&&(!in.source_ready||in.source_epoch!=r2_radio_local_epoch(scope))))scope=(struct r2_radio_scope){0};
 if(!same(scope,active_scope)){
  active_scope=scope;out.length=0;out.payload_until=0;out.payload_sequence=0;
  if(scope.gm){train=scope.publication_epoch;publication=0;generic_frame=0;memset(&generic_origin,0,sizeof generic_origin);last_published_capture=UINT32_MAX;updated_at=0;}
  follower_frame=0;
#ifdef R2_GM7_NATIVE
  memset(&out.gm7,0,sizeof out.gm7);
#endif
 }
 active_scope=scope;
 bool shadow_changed=precision.scope.boot!=scope.boot||precision.scope.source_epoch!=scope.source_epoch||precision.scope.root_identity!=scope.root_identity||precision.local_epoch!=(captured?current.epoch:0)||precision.scope.follower!=scope.follower||precision.scope.gm!=scope.gm;
 if(shadow_changed){r2_shadow_normal_withdraw();shadow_delivery=shadow_epoch=0;}
#ifdef R2_GM7_NATIVE
 uint32_t reset_bits=(precision.scope.root_identity!=scope.root_identity?1u:0u)|
  (precision.scope.boot!=scope.boot?2u:0u)|(precision.scope.source_epoch!=scope.source_epoch?4u:0u)|
  (precision.scope.publication_epoch!=scope.publication_epoch?8u:0u)|
  (precision.scope.gm!=scope.gm||precision.scope.follower!=scope.follower||precision.scope.broadcast!=scope.broadcast?16u:0u)|
  (precision.local_epoch!=(captured?current.epoch:0)?32u:0u);
 if(reset_bits){atomic_inc(&follow_scope_resets);atomic_set(&follow_scope_bits,reset_bits|(in.stopped?64u:0u)|(!captured?128u:0u));}
#endif
 r2_radio_precision_scope(&precision,scope,captured?current.epoch:0);
 struct r2_radio_capture_stats stats;r2_radio_capture_stats(&stats);
 if(stats.overflow!=last_overflow){
  last_overflow=stats.overflow;
#ifdef R2_GM7_NATIVE
  if(in.gm7_managed){
   /* A lost record is not a lost capture clock domain. Retire only pending
    * tuples/fit, then use the same receiver and normal causal reacquisition.
    * Actual epoch/HF/driver faults remain separate failures. */
   r2_radio_precision_scope(&precision,(struct r2_radio_scope){0},current.epoch);
   r2_radio_precision_scope(&precision,scope,current.epoch);
   last_published_capture=UINT32_MAX;
   r2_shadow_normal_withdraw();shadow_delivery=shadow_epoch=0;
  }else
#endif
  {
   (void)k_mutex_lock(&pt_lock,K_FOREVER);pt_input.stopped=true;(void)k_mutex_unlock(&pt_lock);
   fault(-ENOBUFS);r2_shadow_normal_withdraw();shadow_delivery=shadow_epoch=0;
   scope=(struct r2_radio_scope){0};r2_radio_precision_scope(&precision,scope,current.epoch);
  }
 }
 r2_link_quality_bind(&direct_quality,scope.root_identity,scope.boot,captured?current.epoch:0);
 r2_link_quality_tick(&direct_quality,scope.follower&&!in.stopped&&in.quality_listening,now);
 if(scope.gm||scope.follower){
  struct r2_radio_record record;
  for (unsigned i = 0; i < R2_OWNER_CAPTURE_RX && r2_radio_capture_pop(&record); i++) {
    struct r2_capture physical;
    struct r2_precision_packet p;
    if (!r2_capture_radio(record.raw, record.epoch, &physical))
      continue;
    /* Own TX uses the own recipient tag only to validate the exact queued PDU;
     * receiver validates its distinct root-to-self tag before association. */
    if (record.length != (enrollment.group.id?R2_RELAY_AD_BYTES:R2_PRECISION_AD_BYTES) ||
        (enrollment.group.id?generic_decode(&p,record.ad,record.length):r2_precision_decode(&p, record.ad, record.length, own,
                            enrollment.key[scope.root][own])))
      continue;
    struct r2_capture processed;
    if(r2_capture_now(&processed)&&processed.epoch==physical.epoch&&processed.tick>=physical.tick){
     uint64_t age=(processed.tick-physical.tick)/(R2_CAPTURE_HZ/1000000);if(age>pt_capture_age_max_us)pt_capture_age_max_us=age>UINT32_MAX?UINT32_MAX:(uint32_t)age;
    }
    if (record.tx && scope.gm) {
      uint64_t ns, generation, expiry;
      if (r2_source_clock_read(source, physical, &ns, &generation) &&
          r2_source_clock_expiry(source, physical, &expiry)){
        if(enrollment.group.id&&!generic_frame)generic_frame=ns;
        bool saved=r2_radio_precision_tx(&precision, &p, physical, record.event,
                                    record.channel, ns, generation, expiry,
                                    now);
        if(saved&&enrollment.group.id)overlap_capture(&p,expiry,precision.sent[0].ticks);
#ifdef R2_GM7_NATIVE
        if(saved&&!out.gm7.first_tx_lo&&physical.tick>657){
         /* G1 retains ADDRESS semantics; enclose standard LE1M preamble+AA,
          * TX chain ceiling and capture quantization, rather than relabel it. */
         out.gm7.first_tx_lo=physical.tick-657;
         out.gm7.first_tx_hi=physical.tick-623;
         out.gm7.first_tx_derived_end_hi=out.gm7.first_tx_hi+((uint64_t)(10+record.pdu_length)*8+1)*16;
         out.gm7.first_tx_observed_complete=true;
        }
        if(saved){
         int64_t tx_utc;
         if(r2_source_utc_read(source,physical,r2_radio_local_epoch(scope),&tx_utc)&&tx_utc>=0){
          int32_t phase=(int32_t)(((uint64_t)tx_utc/1000-40)%62500);
          if(phase>31250)phase-=62500;
          out.gm7.tx_phase_us=phase;out.gm7.last_tx=physical.tick;
         }
        }
#endif
        if(saved)r2_ble_timing_lamps(true,p.count!=0,now);
        if(saved&&r2_radio_audit_selected(record.event)){
          struct r2_radio_audit_record q={.kind=R2_AUDIT_TX,.peer_boot=p.boot,.root_boot=p.boot,
            .epoch=record.epoch,.peer_epoch=p.capture_epoch,.root_epoch=p.source_epoch,.train=p.train,
            .publication=p.publication,.event=record.event,.channel=record.channel,
            .address_raw=record.address_raw,.raw=record.raw,.tick=physical.tick,.ns=ns,
            .wire_ticks=precision.sent[0].ticks,.generation=generation,
            .crc=r2_crc32(record.ad,record.length)};
          struct r2_capture audit_now;if(r2_capture_now(&audit_now)&&audit_now.epoch==physical.epoch)q.available=audit_now.tick;
          r2_radio_audit_put(&q);
        }
      }
    } else if (!record.tx && scope.follower) {
#ifdef R2_GM7_NATIVE
      if(broadcast){
        /* generic_decode authenticated the DIRECT root-to-self packet. Notice
         * progression before capture-generation and fitter qualification. */
        bool same_sender=gm7_direct.root==scope.root_identity&&gm7_direct.boot==p.boot;
        bool same_stream=same_sender&&gm7_direct.source==p.source_epoch&&
            gm7_direct.train==p.train&&gm7_direct.capture==p.capture_epoch;
        bool progression=!same_sender||
            (p.source_epoch>=gm7_direct.source&&p.train>=gm7_direct.train&&
             (p.source_epoch!=gm7_direct.source||p.train!=gm7_direct.train||
              p.publication>gm7_direct.publication));
        if(p.root!=scope.root||p.boot!=scope.boot||!p.source_epoch||!p.train||!p.capture_epoch||
            !p.publication||!progression||physical.epoch!=current.epoch||
            current.tick<physical.tick||current.tick-physical.tick>R2_RADIO_MAX_AGE_TICKS||
            p.created_ns>INT64_MAX||p.expires_ns>INT64_MAX||p.expires_ns<=p.created_ns||
            p.expires_ns-p.created_ns>1650000000||p.utc_offset_ns<0||
            p.utc_offset_ns>INT64_MAX-(int64_t)p.expires_ns)continue;
        (void)k_mutex_lock(&pt_lock,K_FOREVER);
        if(control_revision==gm7_control_revision&&control_revision!=UINT32_MAX&&
            !pt_input.stopped&&pt_input.grant.follower&&
            pt_input.grant.root_identity==scope.root_identity&&pt_input.grant.boot==p.boot){
          gm7_direct.root=scope.root_identity;gm7_direct.boot=p.boot;
#ifdef R2_GM7_SURVEY
          memcpy(direct_channels,record.chm,5);
#endif
          gm7_direct.tick=physical.tick;gm7_direct.counter_epoch=physical.epoch;
          gm7_direct.source=p.source_epoch;gm7_direct.train=p.train;
          gm7_direct.capture=p.capture_epoch;gm7_direct.publication=p.publication;
#ifdef R2_BLE_CAUSAL_EVENTS
          gm7_direct.created_ns=p.created_ns;gm7_direct.expires_ns=p.expires_ns;gm7_direct.utc_offset_ns=p.utc_offset_ns;
#endif
        }
        (void)k_mutex_unlock(&pt_lock);
        if(same_sender&&p.source_epoch==scope.source_epoch&&
            p.train==scope.publication_epoch&&p.capture_epoch!=scope.remote_capture_epoch)continue;
        if(!same_stream){
          scope.source_epoch=p.source_epoch;scope.publication_epoch=p.train;
          scope.remote_capture_epoch=p.capture_epoch;active_scope=scope;
          r2_radio_precision_scope(&precision,scope,current.epoch);
        }
        /* Receipt-origin bootstrap has UNKNOWN absolute uncertainty. The
         * authenticated original/correction expiry and normal RC capture,
         * matcher and causal fitter still govern every time publication. */
        utc=(int64_t)p.created_ns+p.utc_offset_ns;
      }
#endif
#if defined(R2_AUTO_ROUTE_FIXTURE)
      /* Model timing loss independently of still-audible G1/JOIN. This hook
       * is absent from every field image and grants no timing authority. */
      extern bool r2_auto_route_fixture_rx(uint16_t event,uint64_t now,bool direct);
      if(!r2_auto_route_fixture_rx(record.event,now,true))continue;
#endif
      if(public_client
#ifdef R2_GM7_NATIVE
         &&!in.gm7_managed
#endif
         &&p.root==scope.root&&p.created_ns<=INT64_MAX&&p.expires_ns<=INT64_MAX&&p.utc_offset_ns>=0&&p.utc_offset_ns<=INT64_MAX-(int64_t)p.expires_ns){
        int64_t created=(int64_t)p.created_ns+p.utc_offset_ns,expires=(int64_t)p.expires_ns+p.utc_offset_ns;
        uint64_t guard=client_clock.uncertainty_us+(now-client_clock.at)/500+100;
        if(utc>=created&&expires>utc+(int64_t)guard*1000){
          if(p.boot!=scope.boot||p.source_epoch!=scope.source_epoch||p.train!=scope.publication_epoch){
            /* MAC+currently fresh envelope may request a new causal binding;
             * it cannot silently install a new source scope. */
            request_anchor=true;client_clock.source=false;
            client_scope=(struct r2_radio_scope){0};scope=client_scope;r2_shadow_normal_withdraw();shadow_delivery=shadow_epoch=0;
            r2_radio_precision_scope(&precision,scope,current.epoch);continue;
          }
          uint64_t remaining=(uint64_t)(expires-utc)/1000-guard;
          if(remaining<=(enrollment.group.id?1650000:1500000)){client_utc_offset=p.utc_offset_ns;client_scope.until_us=scope.until_us=now+remaining;active_scope.until_us=scope.until_us;r2_radio_precision_scope(&precision,scope,current.epoch);}
        }
      }
      /* Count authenticated current-parent packets before fitting. Failed
       * association/source/map evidence cannot become clock authority here. */
      if(p.root==scope.root&&p.boot==scope.boot&&p.source_epoch==scope.source_epoch&&
         p.train==scope.publication_epoch&&physical.epoch==current.epoch&&
         current.tick>=physical.tick&&current.tick-physical.tick<=2000000)
      {
        r2_link_quality_rx(&direct_quality,p.train,record.event,now);
        r2_ble_timing_lamps(false,p.count!=0,now);
      }
      if (r2_capture_now(&current)) {
        if(enrollment.group.id?r2_radio_precision_rx_serving_origin(&precision,&p,physical,record.event,record.channel,current,now,utc):r2_radio_precision_rx(&precision, &p, physical, record.event,
                                    record.channel, current, now, utc)){follower_utc_offset=p.utc_offset_ns;
#ifdef R2_GM7_NATIVE
          if(in.gm7_managed&&public_client)client_utc_offset=p.utc_offset_ns;
#endif
          if(enrollment.group.id)follower_frame=decoded_frame;}
        (void)r2_radio_precision_step(&precision,current,now);
      }
    }
  }

  if(scope.gm&&(precision.accepted!=last_published_capture||now-updated_at>=100000)){
   int rc=prepare_data(&in.source,current,now,&out);if(rc){out.length=0;if(rc!=-ESTALE)fault(rc);}
  }
 }
 uint64_t sampled=now;int64_t relative=0;
 bool paired=r2_capture_now_at(&current,&sampled);
 r2_radio_precision_view(&precision,current,sampled,&out.view);
 out.view.captured=stats.completed;out.view.invalid=stats.invalid;out.view.train=precision.train;out.view.publications=publication;
 out.quality=direct_quality.view;
 out.scope=active_scope;out.sampled=sampled;out.source_frame=follower_frame;out.capture_epoch=current.epoch;out.capture_tick=current.tick;out.capture_until=0;
 out.valid_until=active_scope.until_us;
 uint64_t physical_reference=scope.broadcast?precision.last_accepted:precision.last_available;
 if(physical_reference&&paired&&current.tick>=physical_reference){
  uint64_t age=current.tick-physical_reference;
  uint64_t remaining=age<R2_CAPTURE_HZ*3/2?(R2_CAPTURE_HZ*3/2-age)/(R2_CAPTURE_HZ/1000000):0;
  out.capture_until=physical_reference+R2_CAPTURE_HZ*3/2;
  remaining=remaining>remaining/500+1?remaining-remaining/500-1:0;
  if(sampled+remaining<out.valid_until)out.valid_until=sampled+remaining;
 }else out.valid_until=sampled;
 if(scope.broadcast){
  uint64_t remaining=paired&&precision.data_until>current.tick ?
      (precision.data_until-current.tick)/(R2_CAPTURE_HZ/1000000):0;
  if(sampled+remaining<out.valid_until)out.valid_until=sampled+remaining;
 }
 int64_t offset=public_client?client_utc_offset:follower_utc_offset;
 out.utc_valid=paired&&scope.follower&&r2_radio_precision_read(&precision,current,sampled,&relative)&&relative>=0&&offset>=0&&relative<=INT64_MAX-offset&&sampled<out.valid_until;
 out.utc=out.utc_valid?(uint64_t)(relative+offset)/1000:0;
 out.bootstrap=client_clock;out.bootstrap.passive=public_client;out.bootstrap.until=scope.until_us;
 out.bootstrap.source=public_client&&grant_anchor_valid(&in,&client_clock,sampled)&&sampled<scope.until_us;
 out.context=(struct r2_group_client){.passive=public_client,.source=out.utc_valid,.root=scope.root<enrollment.count?enrollment.identity[scope.root]:0,.boot=scope.boot,.source_epoch=scope.source_epoch,.publication=scope.publication_epoch,.utc_us=out.utc,.at=sampled,.until=scope.until_us,.map_until=out.valid_until,.uncertainty_us=scope.broadcast?UINT32_MAX:0};
#ifdef R2_GM7_NATIVE
 out.gm7.counter_epoch=current.epoch;
 out.gm7.evaluated_tick=current.tick;
 out.gm7.data_until=scope.follower&&scope.broadcast?precision.data_until:0;
#ifdef R2_BLE_CAUSAL_EVENTS
 out.gm7.origin_created_ns=out.gm7.origin_expires_ns=0;
#ifdef R2_LORA
 if(scope.broadcast&&scope.follower&&precision.last_accepted&&same(precision.scope,scope)&&precision.local_epoch==current.epoch){
  out.gm7.origin_created_ns=precision.origin_created_ns;out.gm7.origin_expires_ns=precision.origin_expires_ns;
 }
#endif
#endif
 if(scope.follower&&!scope.gm){
  const r2_servo_clock_t *c=&precision.servo;
  out.gm7.follow=(struct r2_gm7_follow_stats){.count=c->count,
   .span_us=(uint32_t)(c->span/16),.observations=c->observations,.resets=c->resets,
   .saturated=c->saturated,.arithmetic_faults=c->arithmetic_faults,
   .unavailable=c->unavailable,.rate=c->rate,.quality_count=c->quality_count,
   .flags=(c->fit_valid?1u:0)|(c->output.valid?2u:0)|(c->fault?4u:0)|
      ((uint32_t)c->pll.state<<8)|((uint32_t)c->pll.reason<<16)};
 }
 out.gm7.last_correction=precision.last_accepted;
 out.gm7.utc_offset_ns=offset;out.gm7.capture_gen=precision.remote_capture;
 out.gm7.shadow_gen=precision.accepted;
 out.gm7.retained=scope.follower&&!precision.servo.fault&&precision.servo.fit_valid&&
  r2_radio_precision_map(&precision,&out.gm7.map)&&current.tick>=precision.last_accepted&&
  current.tick-precision.last_accepted<5*R2_CAPTURE_HZ;
 out.gm7.phase_enclosure_us=UINT32_MAX;
 if(out.gm7.retained){
  /* Descriptive empirical phase enclosure for the reserved management
   * owner: sqrt(sum(actual causal delivered error^2)) encloses every recorded
   * error, plus remaining commanded phase slew, paired quantization and the
   * assumed oscillator envelope since the last actual physical correction.
   * No RMS-to-absolute-accuracy conversion or calibrated UTC claim. */
  uint64_t squares=r2_servo_output_quality_sum(&precision.servo);
  uint64_t phase=r2_servo_pll_phase_remaining(&precision.servo,current.tick);
  bool bounded=precision.servo.output_quality.count&&squares!=UINT64_MAX&&phase!=UINT64_MAX;
  uint64_t maximum=bounded?(uint64_t)r2_servo_rms_floor(squares,1)+1:UINT64_MAX;
  uint64_t envelope=bounded?(maximum+phase+999)/1000+GM7_PHASE_BASE_US+(current.tick-precision.last_accepted+79999)/80000:UINT64_MAX;
  if(envelope<=UINT32_MAX)out.gm7.phase_enclosure_us=(uint32_t)envelope;
 }
#endif
 if(scope.root<enrollment.count)memcpy(out.address,enrollment.address[scope.root],6);
 if(pt_cycles<UINT32_MAX)++pt_cycles;
 out.view.pt_cycles=pt_cycles;out.view.pt_wall_max_us=pt_wall_max_us;out.view.pt_capture_age_max_us=pt_capture_age_max_us;
 /* Validate the CURRENT control binding before any authority-bearing export.
  * The remaining work is bounded map arithmetic/copies and spinlock mailboxes,
  * without HCI, crypto, callbacks or the GM service lock. Stop/grant changes use
  * this same lock, so no old in-flight PT job can republish after withdrawal. */
 bool export_locked=false;
#ifdef R2_BLE_CAUSAL_EVENTS
 struct r2_radio_scope causal_scope=out.scope;bool causal_bound=true;
#endif
#ifdef R2_GM7_NATIVE
 (void)k_mutex_lock(&pt_lock,K_FOREVER);
 if(in.gm7_managed||pt_input.gm7_managed){
  export_locked=true;
  if(in.gm7_managed!=pt_input.gm7_managed||control_revision!=gm7_control_revision||
     control_revision==UINT32_MAX||!gm7_bound_locked(&out,service_now())){
#ifdef R2_BLE_CAUSAL_EVENTS
   causal_bound=false;
#endif
   out.scope.gm=out.scope.follower=false;out.acquisition=false;
   out.context.passive=false;out.bootstrap.source=false;out.view.authorized=false;
   out.view.map_valid=out.view.locked=false;out.utc_valid=out.context.source=false;
  }
  scope=out.scope;
 }else (void)k_mutex_unlock(&pt_lock);
#endif
 struct rc_shadow_map shadow;r2_servo_map_t delivered;
 bool publish_shadow=r2_shadow_enabled()&&out.utc_valid&&scope.root_identity&&out.valid_until>sampled&&
  r2_radio_precision_map(&precision,&delivered)&&(delivered.delivery!=shadow_delivery||current.epoch!=shadow_epoch);
#ifdef R2_LORA_FIXED500_EXPERIMENT
 publish_shadow=publish_shadow&&r2_lora_ble_shadow_allowed();
#endif
 if(publish_shadow){
  uint64_t remaining=out.valid_until-sampled;
  if(remaining>(UINT64_MAX-current.tick)/16)publish_shadow=false;
  else{
   uint64_t until=current.tick+remaining*16;
   if(precision.last_available<=UINT64_MAX-R2_CAPTURE_HZ*3/2&&until>precision.last_available+R2_CAPTURE_HZ*3/2)until=precision.last_available+R2_CAPTURE_HZ*3/2;
   shadow=(struct rc_shadow_map){.normal=true,.normal_map=delivered,.normal_until=until,
    .map={.effective=precision.last_available,.generation=precision.accepted},
    .lo=current.tick,.epoch=current.epoch,.parent=scope.root_identity,.parent_boot=scope.boot,
    .root=scope.root_identity,.root_boot=scope.boot,.root_epoch=scope.source_epoch,
    .parent_epoch=precision.remote_capture,.train=precision.train,.accepted=precision.accepted,.utc_offset=offset};
  }
 }
#ifdef R2_LORA
 /* Immutable exports originate here, where the real source and delivered
  * follower map are owned. Local GNSS is never consulted for a follower. */
#ifdef R2_LORA_FIXED500_EXPERIMENT
 /* A receiver observes its current BLE clock, not a hypothetical LoRa TX
  * export. GM7 broadcast following is direct PA: its decoder rejects relay
  * depth. Other owners must supply their actual parent; lineage is not one. */
 if(r2_lora_ble_needed()){
  bool qualified=paired&&!in.stopped&&scope.broadcast&&scope.follower&&!scope.gm&&out.utc_valid&&
   lora_follower_quality(&out.view,current.tick)&&
   sampled<out.valid_until;
  struct lp_ble_scope observed={.parent=scope.root_identity,.parent_boot=scope.boot,
   .root=scope.root_identity,.root_boot=scope.boot,.source_epoch=scope.source_epoch,
   .train=precision.train,.parent_capture_epoch=precision.remote_capture,.capture_epoch=current.epoch};
  r2_lora_ble_observe(qualified?&observed:NULL,qualified?out.valid_until:0,precision.rejected,sampled);
  r2_lora_source_status(qualified?R2_LORA_SOURCE_READY:
   !paired||in.stopped?R2_LORA_SOURCE_CAPTURE:
   !scope.broadcast||!scope.follower||scope.gm?R2_LORA_SOURCE_SCOPE:
   !out.utc_valid||!out.view.map_valid||!out.view.fit_valid?R2_LORA_SOURCE_BLE_MAP:R2_LORA_SOURCE_BLE_QUALITY);
 }
#endif
 if(r2_lora_source_needed()){
 struct rc8_export lora={0};
 struct rc8_scope lscope={.emitter=in.roster.identity[service_self],.emitter_boot=1,.stream=1,
  .root=scope.root_identity,.root_boot=scope.boot,.parent=scope.follower?scope.root_identity:0,.parent_boot=scope.follower?scope.boot:0,.source_epoch=scope.source_epoch,.scale=RC8_UTC,
  .kind=scope.gm?RC8_OWN_GM:RC8_SELECTED_BLE};
 bool lvalid=false;
 bool lhold=false;
 bool follower_export=out.view.locked;
#ifdef R2_LORA_FIXED500_EXPERIMENT
 /* The strict200 PLL badge is a precision claim, not a source lease. A
  * fresh authenticated delivered clock remains usable for sparse LoRa while
  * that badge reacquires. Keep the existing1us acquisition quality and phase
  * limits; never export an expired, faulted or unconverged delivered map. */
 follower_export=lora_follower_quality(&out.view,current.tick);
#endif
 uint64_t export_until=scope.broadcast?out.valid_until:scope.until_us;
 if(paired&&!in.stopped&&sampled<export_until&&export_until-sampled<=(UINT64_MAX-current.tick)/16){
  if(scope.gm&&in.source_ready&&in.source_epoch==r2_radio_local_epoch(scope)){
   /* Validate the physical source first, then label the authenticated export
    * with its mesh lineage. Neither value can qualify the other. */
   struct rc8_scope own_scope=lscope;own_scope.source_epoch=in.source_epoch;
#if defined(R2_LORA_PASSIVE_SLOW) || defined(R2_LORA_PASSIVE_FAST)
   lvalid=r2_lora_source_passive_own(&lora,source,own_scope,current);
#else
   uint64_t until=current.tick+(export_until-sampled)*16;
   lvalid=r2_lora_source_own(&lora,source,own_scope,current,until);
#endif
   if(lvalid)lora.scope.source_epoch=lscope.source_epoch;
  }
  else if(scope.follower&&out.utc_valid&&follower_export&&out.valid_until>sampled&&r2_radio_precision_map(&precision,&delivered)){
   uint64_t limit=current.tick+(out.valid_until-sampled)*16;
   if(scope.broadcast)limit=lora_broadcast_limit(&delivered,limit);
   lvalid=r2_lora_source_follower(&lora,&delivered,lscope,current,limit,
    precision.origin_created_ns,precision.origin_expires_ns,offset,precision.accepted);
  }
 }
#ifdef R2_LORA_FIXED500_EXPERIMENT
 /* Natural data/map expiry does not revoke the separately bounded LoRa copy.
  * Keep only the prior admitted formula on the exact managed root, train
  * and capture domains. Stop/control changes fence it under this same lock. */
 bool ble_expired=scope.broadcast&&scope.follower&&service_now()>=out.valid_until;
 if(ble_expired)lvalid=false;
 /* Fresh publication keeps its original gates. Only a failed publication
  * enters this separate restriction-only path for a prior admitted copy. */
 if(!lvalid&&export_locked&&paired&&!in.stopped&&scope.broadcast&&scope.follower&&!scope.gm&&
    (ble_expired||(out.utc_valid&&follower_export))&&out.view.authorized&&precision.servo.fit_valid&&precision.servo.output.valid&&!precision.servo.fault&&
    precision.last_accepted&&precision.data_until&&
    same(scope,pt_output.scope)&&scope.remote_capture_epoch==pt_output.scope.remote_capture_epoch&&
    scope.remote_capture_epoch==precision.remote_capture&&current.epoch==pt_output.capture_epoch){
  if(!lora.until_tick&&r2_radio_precision_map(&precision,&delivered))
   (void)r2_lora_source_follower(&lora,&delivered,lscope,current,lora_broadcast_limit(&delivered,UINT64_MAX),
    precision.origin_created_ns,precision.origin_expires_ns,offset,precision.accepted);
  lora.valid=lora.authenticated=false;
  if(lora.until_tick&&(ble_expired||current.tick>=lora.until_tick))lhold=r2_lora_source_hold(&lscope,current,&lora);
 }
 r2_lora_source_status(lvalid?R2_LORA_SOURCE_READY:lhold?R2_LORA_SOURCE_BLE_HOLDOVER:
  !paired||in.stopped?R2_LORA_SOURCE_CAPTURE:
  !scope.gm&&!scope.follower?R2_LORA_SOURCE_SCOPE:
  scope.gm?R2_LORA_SOURCE_GNSS:
  !out.utc_valid||!out.view.map_valid||!out.view.fit_valid?R2_LORA_SOURCE_BLE_MAP:
  !follower_export?R2_LORA_SOURCE_BLE_QUALITY:R2_LORA_SOURCE_UNAVAILABLE);
#endif
 if(lvalid)r2_lora_source_publish(&lora);else if(!lhold)r2_lora_source_withdraw();
 struct rc8_quality lquality={.known=RC8_Q_ROLE|RC8_Q_HOP|(scope.follower?RC8_Q_LOCK:0),
  .values=(scope.follower&&out.view.locked?RC8_Q_LOCK:0),.role=scope.gm?1:scope.follower?2:0,.hop=scope.follower?1:0};
 if(out.view.correction_age_valid){lquality.known|=RC8_Q_CORRECTION_AGE;lquality.correction_age_ms=out.view.correction_age_ms;}
 if(out.view.drift_valid){lquality.known|=RC8_Q_RATE;lquality.rate_ppb=out.view.drift_ppb;}
 if(out.view.rms_valid){lquality.known|=RC8_Q_RESIDUAL;lquality.residual_ns=out.view.rms_ns;}
 if(lvalid){lquality.known|=RC8_Q_MAP_LIFE;lquality.map_life_ms=(uint32_t)((lora.until_tick-current.tick)/16000);}
 /* A missing lock is reported as measured loss. No parent PPS/GNSS fact is
  * inferred from this device's local receiver or the selected alias. */
 r2_lora_quality_publish(&lscope,&lquality);
 }else r2_lora_source_withdraw();
#endif
 if(!export_locked)(void)k_mutex_lock(&pt_lock,K_FOREVER);
#ifdef R2_BLE_CAUSAL_EVENTS
 uint64_t causal_detected=service_now();
 /* Observe the still-published clock before replacing it, including the last
  * PT step that clears scope on natural expiry and then goes idle. */
 bool new_bound=causal_bound&&causal_binding_locked(&out,causal_detected);
 bool old_bound=causal_binding_locked(&pt_output,causal_detected);
 /* Readers hold this same lock: a readable atomic replacement is one
  * publication, not an observable old-expiry LOSS followed by RECOVERY. */
 if(!causal_available_locked(&out,causal_scope,current,causal_detected,paired,new_bound))
  causal_locked(&pt_output,pt_output.scope,current,sampled,causal_detected,paired,
   old_bound,false,UINT32_MAX,0,0);
 else if(!causal_available_locked(&pt_output,pt_output.scope,current,causal_detected,paired,old_bound))
  r2_ble_causal_atomic_refresh();
 causal_locked(&out,causal_scope,current,sampled,causal_detected,paired,
   new_bound,false,UINT32_MAX,0,0);
#endif
 pt_output=out;
 if(native_owned&&!native_close_until&&(!same(native_grant,out.scope)||(!out.scope.gm&&!out.scope.follower)))native_close_until=now+2000000;
 refresh_anchor|=request_refresh;require_anchor|=request_anchor;
 if(!export_locked)(void)k_mutex_unlock(&pt_lock);
 /* Actual mailbox publication lies between paired lo and witness-map hi. */
 if(publish_shadow
#ifdef R2_LORA_FIXED500_EXPERIMENT
    &&r2_lora_ble_shadow_allowed()
#endif
   ){r2_shadow_normal_map(&shadow);shadow_delivery=delivered.delivery;shadow_epoch=current.epoch;}
#ifdef R2_GM7_NATIVE
 if(!export_locked)(void)k_mutex_lock(&pt_lock,K_FOREVER);
 pt_input.gm7_busy=false;
 (void)k_mutex_unlock(&pt_lock);
#else
 if(export_locked)(void)k_mutex_unlock(&pt_lock);
#endif
 /* Include the witness publication in the next owner-cost snapshot. */
 uint64_t wall=service_now()-now;if(wall>pt_wall_max_us)pt_wall_max_us=wall>UINT32_MAX?UINT32_MAX:(uint32_t)wall;
}
/* No precision fitting/capture processing or bulk snapshots until a live
 * authorized source/follower context exists. Scalar checks remain cheap and
 * one final step withdraws old state when eligibility disappears. */
static bool precision_needed(uint64_t now){
 (void)k_mutex_lock(&pt_lock,K_FOREVER);
 bool needed=!pt_input.stopped&&(retain_public_timing(&pt_input,now)||
  (pt_input.client.passive?(pt_input.client.source&&now>=pt_input.client.at&&
   grant_anchor_valid(&pt_input,&pt_input.client,now)):
   direct_grant_live(&pt_input,now)));
 (void)k_mutex_unlock(&pt_lock);return needed;
}
static uint32_t idle_capture_discards;
uint32_t r2_radio_service_idle_discards(void){return __atomic_load_n(&idle_capture_discards,__ATOMIC_RELAXED);}
static void idle_capture_drain(void){
 /* An expired anchor stops discipline, not the asynchronous controller
  * producer. Drain only OUR still-owned receiver while it closes. Never
  * consume records after ownership has passed to the relay service. */
 (void)k_mutex_lock(&pt_lock,K_FOREVER);
 if(native_owned){
  /* Keep ownership through the bounded pop. CONTROL cannot release it and
   * start a different producer between the ownership check and queue read. */
  struct r2_radio_record record;
  for(unsigned i=0;i<R2_OWNER_CAPTURE_RX&&r2_radio_capture_pop(&record);i++)
   if(idle_capture_discards<UINT32_MAX)__atomic_store_n(&idle_capture_discards,idle_capture_discards+1,__ATOMIC_RELAXED);
 }
 (void)k_mutex_unlock(&pt_lock);
}
static void precision_poll(uint64_t now,bool *was_running){
 uint64_t handoff_root=0,handoff_boot=0;uint32_t handoff_epoch=0;
 (void)k_mutex_lock(&pt_lock,K_FOREVER);
 bool capture_handoff=pt_input.stopped;
#ifdef R2_GM7_NATIVE
 capture_handoff=capture_handoff||pt_input.gm7_managed;
#endif
 if(handoff.pending&&capture_handoff){
  /* PT is the sole history writer. Snapshot before the final withdrawal
   * clears its old scope; copying is thread-only and under the mailbox lock. */
  handoff_root=handoff.root;handoff_boot=handoff.boot;handoff_epoch=handoff.epoch;
  bool snapshot_valid=precision.scope.follower&&!precision.scope.gm&&precision.scope.root_identity==handoff.root&&precision.scope.boot==handoff.boot&&precision.scope.source_epoch==handoff.epoch&&precision.train&&precision.remote_capture&&!precision.servo.fault&&precision.servo.fit_valid&&precision.servo.session==precision.train;
  /* GM7 retains the most recent genuine fit before ANN permission expires.
   * Listening continues; final ACK still requires stopped/drained. A repeat
   * poll cannot renew the saved original capture or its prediction bounds. */
#ifdef R2_GM7_NATIVE
  bool refresh=snapshot_valid&&(!handoff.valid||precision.train!=handoff.train||
      precision.remote_capture!=handoff.remote_capture||precision.local_epoch!=handoff.counter_epoch||
      precision.last_accepted>handoff.last_accepted);
#else
  bool refresh=snapshot_valid;handoff.valid=snapshot_valid;
#endif
  if(refresh){handoff.valid=true;
#ifdef R2_GM7_NATIVE
  if(handoff.valid){handoff.utc_offset_ns=public_client?client_utc_offset:follower_utc_offset;handoff.phase_enclosure_us=pt_output.gm7.phase_enclosure_us;handoff.phase_evaluated_tick=pt_output.gm7.evaluated_tick;}
#endif
  if(handoff.valid){handoff.servo=precision.servo;handoff.counter_epoch=precision.local_epoch;handoff.train=precision.train;handoff.remote_capture=precision.remote_capture;handoff.last_available=precision.last_available;handoff.last_accepted=precision.last_accepted;}
  }
 }
 if(reset_requested!=reset_ack&&pt_input.stopped&&!native_owned){
  /* Only the original PT owner clears estimator state, between jobs. */
  int flushed=r2_radio_capture_flush();
  if(flushed<0){atomic_cas(&error,0,flushed);(void)k_mutex_unlock(&pt_lock);return;}
  reset_flushes=(uint32_t)flushed>UINT32_MAX-reset_flushes?UINT32_MAX:reset_flushes+(uint32_t)flushed;
  memset(&precision,0,sizeof precision);memset(&pt_output,0,sizeof pt_output);memset(&direct_quality,0,sizeof direct_quality);
  client_clock=(struct r2_group_client){0};client_scope=active_scope=(struct r2_radio_scope){0};
  public_client=false;client_utc_offset=follower_utc_offset=0;shadow_delivery=shadow_epoch=0;
#ifdef R2_GM7_NATIVE
  pt_input.gm7_managed=pt_input.gm7_busy=false; /* Drained PT reset only. */
  gm7_control_revision=gm7_precision_revision=0;
#endif
  generic_frame=0;memset(&generic_origin,0,sizeof generic_origin);last_published_capture=UINT32_MAX;updated_at=0;
  require_anchor=refresh_anchor=false;reset_ack=reset_requested;*was_running=false;
  handoff.root=0;handoff.pending=handoff.valid=false;
 }
 (void)k_mutex_unlock(&pt_lock);
 bool needed=precision_needed(now);
 if(needed||*was_running)precision_step(now);
 if(!needed)idle_capture_drain();
 *was_running=needed;
 if(handoff_root){
  /* Publish ACK only after the final old-owner job/queue drain, not before
   * it. This also fences leaf handovers which deliberately import no fit. */
  (void)k_mutex_lock(&pt_lock,K_FOREVER);
  if(pt_input.stopped&&handoff.root==handoff_root&&handoff.boot==handoff_boot&&handoff.epoch==handoff_epoch)handoff.pending=false;
  (void)k_mutex_unlock(&pt_lock);
 }
}
static void precision_owner(void *a,void *b,void *c){
 bool was_running=false;
 for(;;){precision_poll(service_now(),&was_running);k_sleep(K_MSEC(2));}
}
static bool native_live(const struct pt_output *out,uint64_t now){
 struct pt_output current;output_read(&current,now);
 return same(out->scope,current.scope)&&current.scope.gm&&out->payload_until>now&&current.scope.until_us>now;
}
static int install_data(const struct pt_output *out){
 /* This CONTROL-owned stack copy remains immutable through synchronous HCI.
  * PT may replace its mailbox while the controller call retains these bytes. */
 struct bt_data data={.type=BT_DATA_MANUFACTURER_DATA,.data_len=out->length-2,.data=out->payload+2};
 r2_health_operation(R2_HEALTH_PA,R2_HEALTH_ADV_DATA,-EINPROGRESS);
 int rc=bt_le_per_adv_set_data(advertiser,&data,1);
 r2_health_operation(R2_HEALTH_PA,R2_HEALTH_ADV_DATA,rc);
 if(!rc&&!native_live(out,service_now()))return -ESTALE;
 if(!rc)installed_payload=out->payload_sequence;
 return rc;
}
static void install_role_status(const struct pt_output *out,uint64_t now,const struct r2_gnss_record *reference){
 if(now<role_next_us||!advertiser||!native_live(out,now))return;
 role_next_us=now+1000000; // One bounded owner update/s, no extra advertising set.
 struct r2_role_record r=role_status;
 if(!r.sender||r.root!=out->scope.root_identity||r.root_boot!=out->scope.boot||r.source_epoch!=out->scope.source_epoch||
    now<r.created_us||now-r.created_us>=r.valid_us||(uint32_t)atomic_get(&role_sequence)==UINT32_MAX)return;
 /* Alternate GD/GS nonprecision windows. Combined206B would exceed
  * the unchanged191B controller ceiling. No new advertiser or HCI update. */
 uint8_t wire[R2_ROLE_AD_BYTES];size_t length=R2_ROLE_AD_BYTES;
 struct r2_gnss_record d=reference?*reference:(struct r2_gnss_record){0};
 bool diagnostic=now>=gnss_next_us&&(uint32_t)atomic_get(&gnss_sequence)!=UINT32_MAX&&
  d.root==r.root&&d.root_boot==r.root_boot&&d.mesh_epoch==r.source_epoch&&
  now>=d.sampled_us&&now-d.sampled_us<d.valid_us;
 if(diagnostic){
  d.valid_us-=(uint32_t)(now-d.sampled_us);d.sequence=(uint32_t)atomic_get(&gnss_sequence)+1;
  if(r2_gnss_encode(wire,&d,role_group))diagnostic=false;
  else length=R2_GNSS_AD_BYTES;
 }
 if(!diagnostic){
  r.valid_us-=(uint32_t)(now-r.created_us);r.created_us=now;
  atomic_inc(&role_sequence);r.sequence=(uint32_t)atomic_get(&role_sequence);
  if(r2_role_encode(wire,&r,role_group))return;
 }
 const struct bt_data ad={.type=BT_DATA_MANUFACTURER_DATA,.data_len=length-2,.data=wire+2};
 r2_health_operation(R2_HEALTH_PA,R2_HEALTH_ADV_DATA,-EINPROGRESS);
 int rc=bt_le_ext_adv_set_data(advertiser,&ad,1,NULL,0);
 r2_health_operation(R2_HEALTH_PA,R2_HEALTH_ADV_DATA,rc);
 if(!rc&&diagnostic){atomic_set(&gnss_sequence,d.sequence);gnss_next_us=now+2000000;}
 // Optional diagnostic metadata failure does not withdraw healthy timing.
 // Its old signed sequence is rejected on subsequent SS3 polls; keep a count.
 if(rc&&(uint32_t)atomic_get(&role_update_errors)!=UINT32_MAX)atomic_inc(&role_update_errors);
}
void r2_radio_service_gm_diagnostics(uint32_t out[6]){
 out[0]=(uint32_t)atomic_get(&role_sequence);out[1]=(uint32_t)atomic_get(&role_update_errors);
 uint32_t state=(uint32_t)atomic_get(&gm_radio_state);
 out[2]=!!(state&1);out[3]=!!(state&2);out[4]=!!(state&4);out[5]=(uint32_t)atomic_get(&error);
}
static int start_gm(const struct pt_output *out,const struct r2_gnss_record *reference){
 if(!out->length||!native_live(out,service_now()))return -ESTALE;
 const struct bt_le_adv_param param={.id=0,.sid=12,.options=BT_LE_ADV_OPT_NO_2M|BT_LE_ADV_OPT_EXT_ADV|BT_LE_ADV_OPT_USE_IDENTITY,.interval_min=50,.interval_max=50};
 r2_health_operation(R2_HEALTH_PA,R2_HEALTH_ADV_CREATE,-EINPROGRESS);
 int rc=bt_le_ext_adv_create(&param,NULL,&advertiser);
 r2_health_operation(R2_HEALTH_PA,R2_HEALTH_ADV_CREATE,rc);
 const struct bt_le_per_adv_param periodic={.interval_min=R2_PRECISION_INTERVAL_UNITS,.interval_max=R2_PRECISION_INTERVAL_UNITS};
 if(!rc){r2_health_operation(R2_HEALTH_PA,R2_HEALTH_ADV_PARAM,-EINPROGRESS);
#ifdef R2_GM7_SURVEY
  r2_gm7_train_begin(true);
#endif
  rc=bt_le_per_adv_set_param(advertiser,&periodic);
#ifdef R2_GM7_SURVEY
  r2_gm7_train_begin(false);
#endif
  r2_health_operation(R2_HEALTH_PA,R2_HEALTH_ADV_PARAM,rc);}
 if(!rc)rc=install_data(out);
 if(!rc)install_role_status(out,service_now(),reference);
 if(!rc&&!native_live(out,service_now()))rc=-ESTALE;
#ifdef R2_GM7_NATIVE
 if(!rc){uint8_t handle;rc=bt_hci_get_adv_handle(advertiser,&handle);
  if(!rc)r2_gm7_controller_precision_bind(handle,out->scope.publication_epoch);
 }
#endif
 if(!rc){r2_health_operation(R2_HEALTH_PA,R2_HEALTH_PA_START,-EINPROGRESS);rc=bt_le_per_adv_start(advertiser);r2_health_operation(R2_HEALTH_PA,R2_HEALTH_PA_START,rc);if(!rc)pa_started=true;}
 if(!rc&&!native_live(out,service_now()))rc=-ESTALE;
 if(!rc){r2_health_operation(R2_HEALTH_PA,R2_HEALTH_EXT_START,-EINPROGRESS);rc=bt_le_ext_adv_start(advertiser,BT_LE_EXT_ADV_START_DEFAULT);r2_health_operation(R2_HEALTH_PA,R2_HEALTH_EXT_START,rc);if(!rc)ext_started=true;}
 if(!rc&&!native_live(out,service_now()))rc=-ESTALE;
 if(!rc){(void)k_mutex_lock(&pt_lock,K_FOREVER);native_gm_started=true;(void)k_mutex_unlock(&pt_lock);}
 return rc;
}
/* Align direct public clients just as the relay owner does, but only from
 * a live authenticated delivered clock and after old PA resources drain. */
static void direct_window_align(const struct pt_output *out,uint64_t now){
 const struct r2_group_client *c=&out->context;
 if(!c->passive||!c->source||now<c->at||now>=c->map_until||
    c->utc_us>UINT64_MAX-(now-c->at)||!r2_radio_service_closed())return;
 (void)r2_ble_client_align(now,c->utc_us+now-c->at);
}
static void tick_mailbox(uint64_t now,const struct r2_gnss_record *reference){
 (void)k_mutex_lock(&pt_lock,K_FOREVER);
 pt_input.quality_listening=false;
 bool refresh=refresh_anchor,require=require_anchor;refresh_anchor=require_anchor=false;(void)k_mutex_unlock(&pt_lock);
 if(require)r2_group_admission_require_anchor();else if(refresh)r2_group_admission_refresh_anchor();
 struct pt_output out;output_read(&out,now);struct r2_radio_scope scope=out.scope;pt_public_client=out.context.passive;
 direct_window_align(&out,service_now());
 if(error)scope=(struct r2_radio_scope){0};
 (void)k_mutex_lock(&pt_lock,K_FOREVER);bool retire=native_close_until!=0;(void)k_mutex_unlock(&pt_lock);
 if(retire&&!closing)begin_close(now);
 if(closing){close_poll(now);return;}
 if(pt_public_client&&!continuous_rc&&!r2_ble_client_window_open(now,400000)){
  if(opportunity_seen){opportunity_complete=true;opportunity_seen=false;}
  k_spinlock_key_t k=k_spin_lock(&cb_lock);bool pending=sync_object||creating;discovering=false;k_spin_unlock(&cb_lock,k);r2_ble_precision_discovery(false);
  if(pending){pausing=true;begin_close(now);uint64_t quiet_until=r2_ble_client_window_start(now)+500000;if(quiet_until<close_until)close_until=quiet_until;(void)k_mutex_lock(&pt_lock,K_FOREVER);native_close_until=close_until;(void)k_mutex_unlock(&pt_lock);close_poll(now);}return;
 }
 k_spinlock_key_t k=k_spin_lock(&cb_lock);bool pending=sync_object||creating;k_spin_unlock(&cb_lock,k);
 if(!same(scope,native_scope)){
  if(native_scope.gm||native_scope.follower||advertiser||pending){begin_close(now);close_poll(now);return;}
  if(now<retry_at)return;
  native_scope=scope;installed_payload=0;
  (void)k_mutex_lock(&pt_lock,K_FOREVER);native_grant=scope;native_owned=scope.gm||scope.follower;(void)k_mutex_unlock(&pt_lock);
  if(scope.follower){k=k_spin_lock(&cb_lock);target.type=BT_ADDR_LE_RANDOM;memcpy(target.a.val,out.address,6);found=false;k_spin_unlock(&cb_lock,k);}
 }
 native_scope=scope;
 (void)k_mutex_lock(&pt_lock,K_FOREVER);native_grant=scope;native_owned=scope.gm||scope.follower;(void)k_mutex_unlock(&pt_lock);
 if(scope.gm){int rc=!advertiser?start_gm(&out,reference):out.payload_sequence!=installed_payload?install_data(&out):0;
  if(!rc)install_role_status(&out,service_now(),reference);
  if(rc){if(rc!=-ESTALE)fault(rc);begin_close(service_now());}
 }else if(scope.follower){follower_poll(now);if(pt_public_client&&(sync_object||creating||discovering))opportunity_seen=true;
  (void)k_mutex_lock(&pt_lock,K_FOREVER);pt_input.quality_listening=native_owned&&!closing&&!r2_ble_initiating();(void)k_mutex_unlock(&pt_lock);
 }
}
static void tick_owned(struct r2_radio_scope scope,const struct r2_source_clock *source,int64_t utc,uint64_t now,const struct r2_gnss_record *reference){
 (void)source; /* Main supplies source revisions independently of this owner. */
 (void)k_mutex_lock(&pt_lock,K_FOREVER);pt_input.grant=scope;pt_input.utc=utc;pt_input.at=now;
 (void)k_mutex_unlock(&pt_lock);
 tick_mailbox(now,reference);
}
#ifdef R2_GM7_NATIVE
void r2_radio_service_gm7_publish(struct r2_radio_scope scope,const struct r2_group_client *client,
 const struct r2_enrollment *roster,int64_t utc,uint64_t sampled,uint64_t resume_until){
 if(!client||!roster||!roster->group.id)return;
 (void)k_mutex_lock(&pt_lock,K_FOREVER);
 /* First opt-in cannot overtake an unmanaged job's already validated exports.
  * A refused poll changes nothing and cannot renew its original permission. */
 if(!pt_input.gm7_managed&&pt_input.gm7_busy){(void)k_mutex_unlock(&pt_lock);return;}
 uint64_t now=service_now();
 bool bounded=scope.root<roster->count&&scope.root_identity&&scope.root_identity==roster->identity[scope.root]&&
  scope.boot&&scope.source_epoch&&scope.publication_epoch&&sampled<=now&&now<scope.until_us&&now<resume_until;
 bool own=scope.gm&&!scope.follower&&scope.root==service_self&&pt_input.source_ready&&pt_input.source_epoch==r2_radio_local_epoch(scope);
 bool follow=scope.follower&&!scope.gm&&scope.root!=service_self&&
  scope.root<roster->count&&scope.root_identity&&scope.root_identity==roster->identity[scope.root]&&scope.boot;
 struct r2_radio_scope normalized=scope;
 if(follow){normalized.until_us=INT64_MAX;normalized.broadcast=true;}
 if(!pt_input.gm7_managed||pt_input.stopped||!same(pt_input.grant,normalized)||
    pt_input.grant.remote_capture_epoch!=normalized.remote_capture_epoch||
    pt_input.roster.group.id!=roster->group.id||pt_input.roster.group.epoch!=roster->group.epoch)
  gm7_control_changed();
 bool changed=!same(pt_input.grant,scope)||scope.until_us<pt_input.grant.until_us;
 if(changed){
#ifdef R2_LORA
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
  /* This own-GNSS-only wire exports the physical source map, never a BLE
   * upstream grant. Re-projecting the same GM deadline through the bounded
   * HF/kernel bridge can shorten it by kernel quantization on every refresh.
   * Keep the new earlier PT deadline, but do not turn that bridge adjustment
   * into a source withdrawal. Real context/source/stop/expiry changes fence. */
  bool same_own=same(pt_input.grant,scope)&&bounded&&own&&
    !pt_input.stopped&&!atomic_get(&error);
  if(!same_own)r2_lora_source_withdraw();
#else
  r2_lora_source_withdraw();
#endif
#endif
  r2_shadow_normal_withdraw();
 }
 pt_input.client=*client;pt_input.roster=*roster;pt_input.grant=scope;
 pt_input.utc=utc;pt_input.at=sampled;pt_input.gm7_managed=true;
 if(follow){pt_input.grant.until_us=INT64_MAX;pt_input.grant.broadcast=true;pt_input.client=(struct r2_group_client){0};}
 if(((bounded&&own)||follow)&&!atomic_get(&error))pt_input.stopped=false;
 /* Handoff history survives. The owner may still need its original imported
  * source; only normal activation/reset owns clearing that state. */
 (void)k_mutex_unlock(&pt_lock);
}
void r2_radio_service_gm7_tick(uint64_t now,const struct r2_gnss_record *reference){
 tick_mailbox(now,reference);gm_radio_publish();
}
void r2_radio_service_gm7_state(bool *stopped,bool *managed,bool *binding){
 (void)k_mutex_lock(&pt_lock,K_FOREVER);
 *stopped=pt_input.stopped;*managed=pt_input.gm7_managed;
 *binding=(pt_output.scope.gm||pt_output.scope.follower)&&same(pt_output.scope,pt_input.grant);
 (void)k_mutex_unlock(&pt_lock);
}
#endif
void r2_radio_service_tick(struct r2_radio_scope scope,const struct r2_source_clock *source,int64_t utc,uint64_t now){
 tick_owned(scope,source,utc,now,NULL);
 gm_radio_publish();
}
void r2_radio_service_tick_reference(struct r2_radio_scope scope,const struct r2_source_clock *source,int64_t utc,uint64_t now,const struct r2_gnss_record *reference){
 /* Stack-owned optional snapshot lives through this synchronous CONTROL call.
  * Nothing is retained by PT, callbacks or controller APIs after return. */
 tick_owned(scope,source,utc,now,reference);
 gm_radio_publish();
}
/* UI-only scalar extraction: do not put another full PT publication on the
 * main stack. Current binding and every original map/permission bound are
 * checked under the existing PT mutex; projection never changes the owner. */
static bool ui_radio_rf_copy(struct r2_rf_clock_sample *out,struct r2_capture at,uint64_t now,bool try_only){
 if(!out)return true;
 *out=(struct r2_rf_clock_sample){0};
#ifdef R2_GM7_NATIVE
 if(!at.epoch||at.kind!=R2_CAPTURE_NOW)return true;
 r2_servo_map_t map={0};int64_t offset=0,value=0;bool follower=false;
 if(try_only){if(k_mutex_lock(&pt_lock,K_NO_WAIT))return false;}
 else (void)k_mutex_lock(&pt_lock,K_FOREVER);
 const struct r2_radio_scope *g=&pt_input.grant,*s=&pt_output.scope;
 bool live=!pt_input.stopped&&!atomic_get(&error)&&now>=pt_input.at&&now<g->until_us;
 if(live&&g->gm&&!g->follower&&g->root==service_self&&g->root_identity&&g->boot&&
    pt_input.source_ready&&pt_input.source_epoch==r2_radio_local_epoch(*g)&&
    pt_input.source.utc_bound&&pt_input.source.utc_source_epoch==pt_input.source_epoch&&
    r2_source_utc_read(&pt_input.source,at,pt_input.source_epoch,&value)){
  const struct r2_source_clock *source=&pt_input.source;
  for(unsigned i=0;i<source->count;i++){
   const struct r2_source_map *m=&source->maps[(source->head+R2_SOURCE_MAP_HISTORY-1-i)%R2_SOURCE_MAP_HISTORY];
   if(at.tick<m->from)continue;
   if(at.tick<m->until&&m->rate_q16>=UINT64_C(15990000)*65536&&m->rate_q16<=UINT64_C(16010000)*65536){
    /* One division avoids compounding integer-ppb rounding. The original
     * source map bounds rate and phase so this signed numerator fits64 bits. */
    int64_t nominal=INT64_C(16000000)*65536;
    int64_t correction=((nominal-(int64_t)m->rate_q16)*INT64_C(1000000000)-nominal*m->phase_ppb)/(int64_t)m->rate_q16;
    uint64_t room=(m->until-at.tick)/16;room=room>room/500+1?room-room/500-1:0;
    uint64_t until=room>UINT64_MAX-now?UINT64_MAX:now+room;
    *out=(struct r2_rf_clock_sample){.time_ns=(uint64_t)value,.root=g->root_identity,.boot=g->boot,
     .source_epoch=g->source_epoch,.train=g->publication_epoch,.rate_ppb=(int32_t)correction,
     .fresh_until_us=until<g->until_us?until:g->until_us,.available=true,.fresh=true,.utc=true,.rate_valid=true};
   }
   break;
  }
 }else if(live&&s->broadcast&&s->follower&&!s->gm&&g->follower&&!g->gm&&
    s->root_identity&&s->root_identity==g->root_identity&&s->boot&&s->boot==g->boot&&
    now>=pt_output.sampled&&now<s->until_us&&now<pt_output.valid_until&&
    pt_output.utc_valid&&pt_output.gm7.retained&&pt_output.capture_epoch==at.epoch&&
    pt_output.gm7.counter_epoch==at.epoch&&at.tick>=pt_output.capture_tick&&at.tick<pt_output.capture_until&&
    pt_output.gm7.data_until&&at.tick<pt_output.gm7.data_until){
  map=pt_output.gm7.map;offset=pt_output.gm7.utc_offset_ns;follower=true;
  uint64_t until=pt_output.valid_until;if(s->until_us<until)until=s->until_us;if(g->until_us<until)until=g->until_us;
  *out=(struct r2_rf_clock_sample){.root=s->root_identity,.boot=s->boot,.source_epoch=s->source_epoch,
   .train=s->publication_epoch,.fresh_until_us=until};
 }
 (void)k_mutex_unlock(&pt_lock);
 if(follower&&offset>=0&&r2_radio_map_time(&map,at.tick,&value)&&value>=0&&value<=INT64_MAX-offset){
  int64_t elapsed=0;if(!r2_math_elapsed(at.tick-map.delivery,&elapsed))return true;
  uint64_t consumed=(uint64_t)elapsed/1000000;
  uint64_t magnitude=map.phase<0?(uint64_t)(-(map.phase+1))+1:(uint64_t)map.phase;
  int32_t slew=consumed<magnitude?(map.phase<0?-1000:1000):0;
  out->time_ns=(uint64_t)(value+offset);out->rate_ppb=map.rate+slew;
  out->available=out->fresh=out->utc=out->rate_valid=now<out->fresh_until_us;
 }
 if(out->fresh_until_us<=now)out->fresh=false;
#else
 (void)at;(void)now;
#endif

 return true;
}
void r2_radio_service_rf_clock(struct r2_rf_clock_sample *out,struct r2_capture at,uint64_t now){(void)ui_radio_rf_copy(out,at,now,false);}
bool r2_radio_service_rf_clock_try(struct r2_rf_clock_sample *out,struct r2_capture at,uint64_t now){return ui_radio_rf_copy(out,at,now,true);}

void r2_radio_service_view(struct r2_radio_precision_view *out,uint64_t now){struct pt_output s;output_read(&s,now);*out=s.view;}
void r2_radio_service_client(const struct r2_group_client *c,const struct r2_enrollment *r,uint64_t now){
 (void)now;if(!c||!r||!r->group.id)return;(void)k_mutex_lock(&pt_lock,K_FOREVER);pt_input.client=*c;pt_input.roster=*r;(void)k_mutex_unlock(&pt_lock);
}
void r2_radio_service_client_state(struct r2_group_client *out,uint64_t now){struct pt_output s;output_read(&s,now);*out=s.bootstrap;out->source=out->source&&s.scope.follower&&now<s.scope.until_us;}
bool r2_radio_service_client_clock(uint64_t *utc,uint64_t now){struct pt_output s;output_read(&s,now);if(!utc||!s.utc_valid)return false;*utc=s.utc+now-s.sampled;return true;}
void r2_radio_service_context(struct r2_group_client *out,uint64_t now){struct pt_output s;output_read(&s,now);*out=s.context;}
void r2_radio_service_time(struct r2_group_client *out,uint64_t *frame,uint64_t now){struct pt_output s;output_read(&s,now);*out=s.context;*frame=s.source_frame;}
void r2_radio_service_link_quality(struct r2_link_quality_view *out){
 (void)k_mutex_lock(&pt_lock,K_FOREVER);*out=pt_output.quality;(void)k_mutex_unlock(&pt_lock);
}
bool r2_radio_service_direct_opportunity(uint32_t *accepted){if(!accepted||!opportunity_complete)return false;struct pt_output s;output_read(&s,service_now());opportunity_complete=false;*accepted=s.view.accepted;return true;}

int r2_radio_service_supervise(uint64_t now){
 (void)k_mutex_lock(&pt_lock,K_FOREVER);uint64_t until=native_close_until;(void)k_mutex_unlock(&pt_lock);
 if(until&&now>=until)fault(-ETIMEDOUT);
 return atomic_get(&error);
}

bool r2_radio_service_serving(uint64_t now){struct pt_output out;output_read(&out,now);(void)k_mutex_lock(&pt_lock,K_FOREVER);bool started=native_gm_started;(void)k_mutex_unlock(&pt_lock);return started&&out.scope.gm;}

uint32_t r2_radio_service_stack_unused(void){
#ifdef CONFIG_INIT_STACKS
 size_t unused;if(!k_thread_stack_space_get(&pt_thread,&unused)&&unused<=UINT32_MAX)return (uint32_t)unused;
#endif
 return UINT32_MAX;
}

void r2_radio_service_snapshot(struct r2_radio_precision_view *view,struct r2_group_client *time,
 struct r2_group_client *coarse,uint64_t *frame,uint64_t now){
 struct pt_output s;output_read(&s,now);*view=s.view;*time=s.context;*frame=s.source_frame;
 *coarse=s.bootstrap;coarse->source=coarse->source&&s.scope.follower&&now<s.scope.until_us;
}

void r2_radio_service_continuous(bool rc){continuous_rc=rc;}
int r2_radio_service_reset(uint32_t generation){
 if(!generation||!r2_radio_service_closed())return -EBUSY;
 (void)k_mutex_lock(&pt_lock,K_FOREVER);pt_input.stopped=true;pt_input.grant=(struct r2_radio_scope){0};pt_input.client=(struct r2_group_client){0};
 reset_requested=generation;bool done=reset_ack==generation;(void)k_mutex_unlock(&pt_lock);return done?0:-EAGAIN;
}
uint32_t r2_radio_service_profile_flushes(void){(void)k_mutex_lock(&pt_lock,K_FOREVER);uint32_t count=reset_flushes;(void)k_mutex_unlock(&pt_lock);return count;}

#ifdef R2_GM7_NATIVE

#ifdef R2_BLE_CAUSAL_EVENTS
/* Pure equivalent of the native read binding, without clipping a publication. */
static bool causal_binding_locked(const struct pt_output *o,uint64_t now){
 if(!pt_input.gm7_managed)return true;
 bool identity=o->scope.follower&&!o->scope.gm&&pt_input.grant.follower&&!pt_input.grant.gm&&
  o->scope.root_identity==pt_input.grant.root_identity&&o->scope.boot==pt_input.grant.boot;
 bool current=!pt_input.stopped&&!atomic_get(&error)&&(identity||same(o->scope,pt_input.grant))&&
  (!o->scope.gm||(pt_input.source_ready&&pt_input.source_epoch==r2_radio_local_epoch(o->scope)));
 return current&&now>=o->sampled&&now<o->scope.until_us&&now<pt_input.grant.until_us;
}
/* Same predicate for final publication selection and its descriptive record. */
static bool causal_available_locked(const struct pt_output *o,struct r2_radio_scope evaluated,
 struct r2_capture at,uint64_t detected,bool paired,bool bound){
 bool counter=paired&&at.kind==R2_CAPTURE_NOW&&at.epoch==o->capture_epoch;
 return evaluated.follower&&!evaluated.gm&&evaluated.broadcast&&bound&&pt_input.gm7_managed&&
  !pt_input.stopped&&!atomic_get(&error)&&o->utc_valid&&counter&&detected>=o->sampled&&
  detected<o->scope.until_us&&detected<o->valid_until&&detected<pt_input.grant.until_us&&
  at.tick>=o->capture_tick&&at.tick<o->capture_until;
}
/* pt_lock held. Only coherent publication/current-grant metadata is read;
 * CONTROL callers never inspect the PT-owned mutable precision estimator. */
static void causal_locked(const struct pt_output *o,struct r2_radio_scope evaluated,struct r2_capture at,
 uint64_t sampled,uint64_t detected,bool paired,bool bound,bool retired,uint32_t reason,uint32_t generation,uint32_t pc){
 bool direct=evaluated.follower&&!evaluated.gm&&evaluated.broadcast;
 bool counter=paired&&at.kind==R2_CAPTURE_NOW&&at.epoch==o->capture_epoch;
 bool header=gm7_direct.root&&gm7_direct.boot&&gm7_direct.counter_epoch;
 uint32_t raw=o->gm7.follow.flags;
 int64_t model_source_ns=0;
 bool model_known=counter&&o->gm7.retained&&r2_radio_map_time(&o->gm7.map,at.tick,&model_source_ns)&&model_source_ns>=0;
 struct r2_ble_causal_record r={.sample_us=sampled,.commit_us=detected,.tick=at.tick,.epoch=at.epoch,
  .root=evaluated.root_identity,.boot=evaluated.boot,.source=evaluated.source_epoch,
  .train=evaluated.publication_epoch,.capture=evaluated.remote_capture_epoch,
  .physical_until=o->capture_until,.data_until=o->gm7.data_until,.last_accepted=o->gm7.last_correction,
  .scope_until=o->scope.until_us,.effective_until=o->valid_until<pt_input.grant.until_us?o->valid_until:pt_input.grant.until_us,
  .grant_root=pt_input.grant.root_identity,.grant_boot=pt_input.grant.boot,.grant_source=pt_input.grant.source_epoch,
  .grant_train=pt_input.grant.publication_epoch,.grant_capture=pt_input.grant.remote_capture_epoch,.grant_until=pt_input.grant.until_us,
  .header_root=gm7_direct.root,.header_boot=gm7_direct.boot,.header_tick=gm7_direct.tick,.header_epoch=gm7_direct.counter_epoch,
  .header_source=gm7_direct.source,.header_train=gm7_direct.train,.header_capture=gm7_direct.capture,.header_publication=gm7_direct.publication,
  .header_created=gm7_direct.created_ns,.header_expires=gm7_direct.expires_ns,.header_offset=gm7_direct.utc_offset_ns,
  .matched_created=o->gm7.origin_created_ns,.matched_expires=o->gm7.origin_expires_ns,
  .publication_epoch=o->capture_epoch,.model_source_ns=model_source_ns,
  .rms_ns=o->view.rms_ns,.quality_bins=o->view.samples,.reason=reason,.generation=generation,.caller_pc=pc};
 bool equal=same(evaluated,pt_input.grant);
 bool available=causal_available_locked(o,evaluated,at,detected,paired,bound);
 r.flags=(available?R2_BLE_AVAILABLE:0)|(direct?R2_BLE_FOLLOWING:0)|(counter?R2_BLE_CAPTURED:0)|
  (pt_input.gm7_managed?R2_BLE_MANAGED:0)|(pt_input.stopped?R2_BLE_STOPPED:0)|(bound?R2_BLE_BOUND:0)|
  (equal?R2_BLE_SCOPE_EQUAL:0)|(header?R2_BLE_HEADER_KNOWN:0)|
  (o->gm7.origin_expires_ns>o->gm7.origin_created_ns&&o->gm7.last_correction?R2_BLE_MATCHED_KNOWN:0)|
  (model_known?R2_BLE_MODEL_KNOWN:0)|(reason!=UINT32_MAX?R2_BLE_REASON_KNOWN:0)|(retired?R2_BLE_RETIRED:0)|
  (paired&&at.kind==R2_CAPTURE_NOW?R2_BLE_SAMPLE_KNOWN:0)|(raw&2?R2_BLE_OUTPUT_VALID:0)|(raw&4?R2_BLE_SERVO_FAULT:0);
 if(header&&gm7_direct.root==r.root&&gm7_direct.boot==r.boot&&gm7_direct.source==r.source&&gm7_direct.train==r.train&&gm7_direct.capture==r.capture)r.flags|=R2_BLE_HEADER_MATCHES;
 if(!direct)r.why|=R2_FOLLOW_UNSUPPORTED;
 if(pt_input.stopped)r.why|=R2_FOLLOW_STOPPED;
 if(!pt_input.gm7_managed)r.why|=R2_FOLLOW_UNMANAGED;
 if(atomic_get(&error))r.why|=R2_FOLLOW_OWNER_ERROR;
 if(!bound)r.why|=R2_FOLLOW_BINDING;
 if(!paired||at.kind!=R2_CAPTURE_NOW)r.why|=R2_FOLLOW_CAPTURE;
 if(paired&&at.kind==R2_CAPTURE_NOW&&!counter)r.why|=R2_FOLLOW_COUNTER;
 if(detected<o->sampled||(counter&&at.tick<o->capture_tick))r.why|=R2_FOLLOW_BACKWARD;
 if(o->scope.until_us&&detected>=o->scope.until_us)r.why|=R2_FOLLOW_SCOPE_EXPIRED;
 if(pt_input.grant.until_us&&detected>=pt_input.grant.until_us)r.why|=R2_FOLLOW_GRANT_EXPIRED;
 if(direct&&counter){
  if(!o->capture_until)r.why|=R2_FOLLOW_PHYSICAL_MISSING;else if(at.tick>=o->capture_until)r.why|=R2_FOLLOW_PHYSICAL_EXPIRED;
  if(!o->gm7.data_until)r.why|=R2_FOLLOW_DATA_MISSING;else if(at.tick>=o->gm7.data_until)r.why|=R2_FOLLOW_DATA_EXPIRED;
 }
 if(direct){if(!(raw&1))r.why|=R2_FOLLOW_FIT;if(!(raw&2))r.why|=R2_FOLLOW_OUTPUT;if(raw&4)r.why|=R2_FOLLOW_SERVO_FAULT;if(!o->utc_valid)r.why|=R2_FOLLOW_PT_UTC;}
 if(o->valid_until&&detected>=o->valid_until)r.why|=R2_FOLLOW_EFFECTIVE_EXPIRED;
 if(retired)r.why|=R2_BLE_WHY_RETIRED;
 if(!equal)r.why|=R2_BLE_WHY_SCOPE_DIFFERENT;
 r2_ble_causal_observe(&r);
}
#endif

void r2_radio_service_gm7_follow_diagnostic(struct r2_gm7_follow_diagnostic *out,uint64_t now){
 if(!out)return;
 (void)k_mutex_lock(&pt_lock,K_FOREVER);
 *out=(struct r2_gm7_follow_diagnostic){.scope=pt_output.scope,
  .sampled=pt_output.sampled,.until=pt_output.valid_until,
  .counter_epoch=pt_output.gm7.counter_epoch,.last_correction=pt_output.gm7.last_correction,
  .train=pt_output.view.train,.capture_gen=pt_output.gm7.capture_gen,
  .current=pt_input.gm7_managed&&!pt_input.stopped&&!atomic_get(&error)&&
    pt_output.scope.follower&&!pt_output.scope.gm&&same(pt_output.scope,pt_input.grant)&&
    now>=pt_output.sampled&&now<pt_output.scope.until_us};
 if(pt_output.scope.follower&&!pt_output.scope.gm)out->stats=pt_output.gm7.follow;
 out->scope_resets=atomic_get(&follow_scope_resets);out->scope_reset_bits=atomic_get(&follow_scope_bits);
 out->stops=atomic_get(&follow_stops);out->stop_pc=atomic_get(&follow_stop_pc);
 out->grant=pt_input.grant;out->managed=pt_input.gm7_managed;
 out->stopped=pt_input.stopped;out->owner_error=atomic_get(&error);
 out->physical_until_tick=pt_output.capture_until;out->data_until_tick=pt_output.gm7.data_until;
 out->rms_ns=pt_output.view.rms_ns;out->quality_bins=pt_output.view.samples;
 out->utc_at_sample=pt_output.utc_valid;out->map_at_sample=pt_output.view.map_valid;
 out->header_root=gm7_direct.root;out->header_boot=gm7_direct.boot;
 out->header_tick=gm7_direct.tick;out->header_epoch=gm7_direct.counter_epoch;
 out->header_source=gm7_direct.source;out->header_train=gm7_direct.train;
 out->header_capture=gm7_direct.capture;out->header_publication=gm7_direct.publication;
 struct r2_capture query={0};uint64_t query_us=service_now();
 out->paired=r2_capture_now_at(&query,&query_us);
 out->query_us=query_us;out->query_tick=query.tick;out->query_epoch=query.epoch;
 struct pt_output checked=pt_output;
 out->binding_current=out->managed&&gm7_bound_locked(&checked,query_us);
 out->effective_until_us=checked.valid_until;out->scope_equal=same(pt_output.scope,pt_input.grant);
 out->current=out->managed&&!out->stopped&&!out->owner_error&&
  pt_output.scope.follower&&!pt_output.scope.gm&&out->scope_equal&&
  query_us>=pt_output.sampled&&query_us<pt_output.scope.until_us;
 bool direct=pt_output.scope.follower&&!pt_output.scope.gm&&pt_output.scope.broadcast;
 uint32_t why=0;
 if(!direct)why|=R2_FOLLOW_UNSUPPORTED;
 if(out->stopped)why|=R2_FOLLOW_STOPPED;
 if(!out->managed)why|=R2_FOLLOW_UNMANAGED;
 if(out->owner_error)why|=R2_FOLLOW_OWNER_ERROR;
 if(!out->binding_current)why|=R2_FOLLOW_BINDING;
 if(!out->paired)why|=R2_FOLLOW_CAPTURE;
 bool counter=out->paired&&query.epoch==pt_output.capture_epoch;
 if(out->paired&&!counter)why|=R2_FOLLOW_COUNTER;
 if(query_us<pt_output.sampled||(counter&&query.tick<pt_output.capture_tick))why|=R2_FOLLOW_BACKWARD;
 if(pt_output.scope.until_us&&query_us>=pt_output.scope.until_us)why|=R2_FOLLOW_SCOPE_EXPIRED;
 if(pt_input.grant.until_us&&query_us>=pt_input.grant.until_us)why|=R2_FOLLOW_GRANT_EXPIRED;
 if(direct&&counter){
  if(!pt_output.capture_until)why|=R2_FOLLOW_PHYSICAL_MISSING;
  else if(query.tick>=pt_output.capture_until)why|=R2_FOLLOW_PHYSICAL_EXPIRED;
  if(!pt_output.gm7.data_until)why|=R2_FOLLOW_DATA_MISSING;
  else if(query.tick>=pt_output.gm7.data_until)why|=R2_FOLLOW_DATA_EXPIRED;
 }
 if(direct){
  if(!(out->stats.flags&1))why|=R2_FOLLOW_FIT;
  if(!(out->stats.flags&2))why|=R2_FOLLOW_OUTPUT;
  if(out->stats.flags&4)why|=R2_FOLLOW_SERVO_FAULT;
  if(!pt_output.utc_valid)why|=R2_FOLLOW_PT_UTC;
 }
 if(checked.valid_until&&query_us>=checked.valid_until)why|=R2_FOLLOW_EFFECTIVE_EXPIRED;
 out->refusals=why;
 out->utc_readable_now=direct&&checked.utc_valid&&counter&&query_us>=pt_output.sampled&&
  query_us<checked.valid_until&&query.tick>=pt_output.capture_tick&&query.tick<pt_output.capture_until;
 (void)k_mutex_unlock(&pt_lock);
}
void r2_radio_service_gm7_timing(struct r2_gm7_timing *out,uint64_t now){
 if(!out)return;
 struct pt_output s;output_read(&s,now);
 *out=(struct r2_gm7_timing){.scope=s.scope,.view=s.view,.map=s.gm7.map,
  .counter_epoch=s.gm7.counter_epoch,.last_correction=s.gm7.last_correction,
  .evaluated_tick=s.gm7.evaluated_tick,.until_us=s.valid_until,
  .first_tx_lo=s.scope.gm?s.gm7.first_tx_lo:0,.first_tx_hi=s.scope.gm?s.gm7.first_tx_hi:0,
  .first_tx_derived_end_hi=s.scope.gm?s.gm7.first_tx_derived_end_hi:0,.last_tx=s.scope.gm?s.gm7.last_tx:0,
  .utc_offset_ns=s.gm7.utc_offset_ns,.tx_phase_us=s.scope.gm?s.gm7.tx_phase_us:0,
  .capture_gen=s.gm7.capture_gen,.shadow_gen=s.gm7.shadow_gen,
  .phase_enclosure_us=s.gm7.phase_enclosure_us,.retained=s.gm7.retained,
  .first_tx_observed_complete=s.scope.gm&&s.gm7.first_tx_observed_complete};
 (void)k_mutex_lock(&pt_lock,K_FOREVER);
 if(!out->retained&&handoff.valid){
  *out=(struct r2_gm7_timing){.scope={.root=1,.root_identity=handoff.root,.boot=handoff.boot,.source_epoch=handoff.epoch,.publication_epoch=handoff.train,.follower=true},
   .map=handoff.servo.output,.counter_epoch=handoff.counter_epoch,.last_correction=handoff.last_accepted,.evaluated_tick=handoff.phase_evaluated_tick,
   .utc_offset_ns=handoff.utc_offset_ns,.capture_gen=handoff.remote_capture,.phase_enclosure_us=handoff.phase_enclosure_us,.retained=true};
  if(!r2_empirical_phase_ns(out->map.anchor,&out->map.anchor))out->retained=false;
 }
 (void)k_mutex_unlock(&pt_lock);
 struct r2_capture current;
 if(!r2_capture_now(&current)||current.epoch!=out->counter_epoch||
    current.tick<out->last_correction||current.tick-out->last_correction>=5*R2_CAPTURE_HZ||
    !gm7_phase_grow(out->phase_enclosure_us,out->evaluated_tick,current.tick,&out->phase_enclosure_us))
  out->retained=false;
}
int r2_radio_service_gm7_promote(struct r2_source_clock *to,uint64_t root,uint64_t boot,
 uint32_t epoch,uint32_t train_epoch,uint32_t local_epoch,unsigned association,struct r2_capture current){
 if(!to||!local_epoch||!r2_radio_service_closed())return -EBUSY;
 (void)k_mutex_lock(&pt_lock,K_FOREVER);
 bool valid=handoff.valid&&!handoff.pending&&handoff.root==root&&handoff.boot==boot&&
  handoff.epoch==epoch&&handoff.train==train_epoch&&handoff.counter_epoch==current.epoch&&
  current.kind==R2_CAPTURE_NOW&&current.tick>=handoff.last_accepted&&
  current.tick-handoff.last_accepted<5*R2_CAPTURE_HZ;
 uint32_t enclosure;valid=valid&&gm7_phase_grow(handoff.phase_enclosure_us,handoff.phase_evaluated_tick,current.tick,&enclosure)&&enclosure<=8000;
 r2_servo_map_t delivered=handoff.servo.output;
 int64_t offset=handoff.utc_offset_ns;
 int64_t ns;valid=valid&&r2_empirical_phase_ns(delivered.anchor,&delivered.anchor)&&r2_radio_map_time(&delivered,current.tick,&ns)&&ns>=0;
 handoff.valid=false;(void)k_mutex_unlock(&pt_lock);
 if(!valid)return -ESTALE;
 return gm7_promote_clock(to,&delivered,offset,current,local_epoch,association);
}
#endif

#ifdef R2_GM7_NATIVE
int r2_radio_service_gm7_phase_step(int step){
 if(!advertiser||!native_scope.gm||closing)return -EAGAIN;
 uint8_t handle;int rc=bt_hci_get_adv_handle(advertiser,&handle);
 return rc?rc:r2_precision_phase_step(handle,step);
}
#endif
