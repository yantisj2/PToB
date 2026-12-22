/* Actual parent reset/rebind functions, with fake public controller boundaries. */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "rc_dynamic.h"
#include "rc_gm_adapter.h"
#include "rc_phase_policy.h"
#include "rc_stream_quality.h"
#include "rc_transport_hold.h"
#include "rc_admission_policy.h"
static struct rc_transport_hold downstream_hold;
static struct rc_pa_recovery pa_recovery;
static struct rc_phase_retry phase_retry;
static struct rc7_receiver receiver;
#define timing receiver.clock
static struct rc5_gm_context gm_context;
static struct r2_link_quality delivery;
static struct rc5_rate_fit fit;
static struct rc5_clock local_clock;
static struct rc7_path upstream_path,publication_path;
static struct rc5_origin current_origin;
static uint8_t current_proof[16];
static uint64_t lt_renew_at,lt_budget_until,lt_attempt_ready,lt_next,discipline_at,usable_tx_from,phase_rx,phase_step_at,phase_log_at,requested,restart_at,start_delay,upstream_retry_at;
static uint64_t rebind_parent_boot,rebind_root_boot,fit_parent_boot,fit_root_boot;
static uint32_t rebind_root_epoch,rebind_capture_epoch,fit_parent_epoch,fit_root_epoch,fit_rms;
static unsigned sent_count,lt_attempts,holdover_expiries,upstream_recoveries,train=1;
static bool lt_acquiring,lt_paused,phase_admitted,start_prepared,awaiting_first_tx,holdover_expired,fit_rms_valid;
static bool parent_known,parent_synced,creating,running,stop_fails,faulted;
static bool parent_ineligible;
static bool parent_relay,parent_locked,parent_failed,startup_admitted,slot_selected;
static uint64_t parent_selected_at,parent_stage_at,upstream_bad_since,parent_usable_at;
static bool relay_fallback,outage_due;
static struct rc_stream_sample stream_sample;
static struct {struct {uint64_t id;} node[1];} routes;
static unsigned node,parent_index,failure_records,deferrals;
static struct bt_le_per_adv_sync {unsigned reserved;} fake_sync,*sync;
static struct bt_le_per_adv_sync_param {
  unsigned addr,sid,skip,timeout;
} observed_sync_param;
static unsigned parent,create_calls;
static uint8_t sync_sid;
static bool scanning;
static int create_result;
static int bt_le_per_adv_sync_create(const struct bt_le_per_adv_sync_param *p,
                                   struct bt_le_per_adv_sync **out){
 ++create_calls;observed_sync_param=*p;
 if(!create_result)*out=&fake_sync;
 return create_result;
}
#define R2_TIMING_SYNC_CREATE 1
#define R2_TIMING_SYNC_CANCEL 2
static void r2_timing_event(unsigned event,int rc,uint64_t peer,unsigned sid,unsigned timeout,unsigned unused){
 if(event==R2_TIMING_SYNC_CANCEL)return;
 assert(event==R2_TIMING_SYNC_CREATE&&rc==create_result&&peer==routes.node[0].id&&
        sid==12&&timeout==250&&!unused);
}
static bool parent_loss_due(uint64_t now,uint64_t tick){(void)now;(void)tick;return outage_due;}
static void parent_failure_record(uint64_t now,unsigned reason){(void)now;assert(reason==5);++failure_records;}
static void candidate_defer(uint64_t id,uint64_t now){assert(id==11);(void)now;++deferrals;}
static bool stop(void){if(stop_fails)return false;running=false;return true;}
static uint64_t parent_count0_at;
static void *lt_conn;
static bool upstream_usable,admission_live=true,drain_ok=true;
static unsigned parent_admission=2,cancel_calls;
static uint64_t last_context_progress,fake_now,sync_started,sync_retry_at,cancel_until;
static uint64_t mono_us(void){return fake_now;}
static bool upstream_admitted(uint64_t tick){(void)tick;return admission_live;}
static void check(bool ok,const char *reason){(void)reason;if(!ok)faulted=true;}
static bool sync_close_fixture(uint64_t until){
 ++cancel_calls;cancel_until=until;
 if(!drain_ok)return false;
 creating=parent_synced=false;sync_started=0;sync=NULL;return true;
}
#define RC_FIELD_HOLD_TICKS UINT64_C(8000000)
static void lt_quiesce(bool pause){lt_paused=pause;}
static void r2_shadow_normal_withdraw(void){}
#define sync_close_until sync_close_fixture
#include "rc_durability_under_test.h"
#undef sync_close_until

static bool host_has_sync;
static uint64_t ready_at,release_at;
static unsigned deletes,sync_cancels;
static int first_delete_result,sync_close_error;
static int bt_le_per_adv_sync_delete(struct bt_le_per_adv_sync *object){
 assert(object==&fake_sync&&host_has_sync);
 if(!deletes++&&first_delete_result)return first_delete_result;
 host_has_sync=false;
 return 0;
}
static struct bt_le_per_adv_sync *bt_le_per_adv_sync_lookup_addr(const unsigned *address,uint8_t sid){
 assert(address==&parent&&sid==12);
 return host_has_sync?&fake_sync:NULL;
}
static void sync_events(void){
 if(ready_at&&fake_now>=ready_at){ready_at=0;creating=false;parent_synced=true;}
 if(release_at&&fake_now>=release_at){release_at=0;host_has_sync=false;sync=NULL;parent_synced=false;}
}
#define K_MSEC(ms) ((ms)*1000)
static void k_sleep(unsigned us){fake_now+=us;}
#include "rc_sync_close_under_test.h"

static void arm_close(bool established,int result,uint64_t ready_delay,uint64_t release_delay){
 fake_now=10000;sync_started=9000;sync_sid=12;sync=&fake_sync;
 creating=!established;parent_synced=established;host_has_sync=true;
 ready_at=ready_delay?fake_now+ready_delay:0;
 release_at=release_delay?fake_now+release_delay:0;
 deletes=0;first_delete_result=result;faulted=false;sync_close_error=0;
}
static void sync_close_races(void){
 arm_close(false,-EACCES,2000,0);
 assert(sync_close_until(15000)&&deletes==2&&fake_now==12000);
 assert(!faulted&&!host_has_sync&&!sync&&!creating&&!parent_synced);

 arm_close(false,-EINVAL,2000,0);
 assert(sync_close_until(15000)&&deletes==2&&!faulted&&!sync);

 arm_close(true,-EIO,0,2000);
 assert(sync_close_until(15000)&&deletes==1&&fake_now==12000);
 assert(!faulted&&!host_has_sync&&!sync&&!parent_synced);

 arm_close(true,-EACCES,0,0);
 assert(!sync_close_until(15000)&&deletes==1&&fake_now==15000);
 assert(faulted&&sync_close_error==-ETIMEDOUT&&host_has_sync&&sync==&fake_sync);

 arm_close(true,-EIO,0,5000);
 assert(!sync_close_until(15000)&&deletes==1&&fake_now==15000);
 assert(faulted&&sync_close_error==-ETIMEDOUT&&!host_has_sync);

 arm_close(true,-ENOMEM,0,0);
 assert(!sync_close_until(15000)&&deletes==1&&fake_now==10000);
 assert(faulted&&sync_close_error==-ENOMEM&&host_has_sync&&sync==&fake_sync);
}
int main(void){
 parent_ineligible=lt_acquiring=lt_paused=phase_admitted=start_prepared=awaiting_first_tx=holdover_expired=fit_rms_valid=true;
 discipline_at=phase_rx=requested=restart_at=start_delay=upstream_retry_at=parent_usable_at=123;
 rc_phase_retry_failed(&phase_retry,123);
 receiver.clock.bound=true;local_clock.count=2;sent_count=2;lt_attempts=3;current_origin.expires=100;
 memset(current_proof,1,sizeof current_proof);
 downstream_hold=(struct rc_transport_hold){.deadline=100,.original=50,.last=60,.armed=true};
 parent_handoff_reset();
 assert(!phase_retry.until&&!phase_retry.shift);
 assert(!downstream_hold.armed&&!downstream_hold.deadline&&!downstream_hold.original&&!downstream_hold.last);
 assert(!parent_ineligible&&!parent_usable_at);
 assert(!lt_acquiring&&!lt_paused&&!phase_admitted&&!start_prepared&&!awaiting_first_tx&&!holdover_expired&&!fit_rms_valid);
 assert(!discipline_at&&!phase_rx&&!requested&&!restart_at&&!start_delay&&!upstream_retry_at&&!receiver.clock.bound&&!local_clock.count&&!sent_count&&!lt_attempts&&!current_origin.expires);
 for(unsigned i=0;i<sizeof current_proof;i++)assert(!current_proof[i]);
 parent_known=parent_synced=running=true;lt_acquiring=lt_paused=true;
 parent_rebind_request(32000000);
 assert(parent_synced&&running&&!lt_acquiring&&!lt_paused&&train==1&&upstream_recoveries==1&&upstream_retry_at==192000000);
 parent_rebind_request(32000001);assert(upstream_recoveries==1);
 creating=true;parent_rebind_request(192000000);assert(upstream_recoveries==1);
 creating=false;lt_conn=&train;parent_rebind_request(192000000);assert(upstream_recoveries==1);
 lt_conn=NULL;stop_fails=true;lt_acquiring=true;
 local_clock.count=2;fit.valid=true;discipline_at=123;sent_count=2;
 parent_rebind_request(192000000);
 assert(upstream_recoveries==2&&!lt_acquiring&&parent_synced&&running&&train==1);
 assert(local_clock.count==2&&fit.valid&&discipline_at==123&&sent_count==2);
 // PA establishment can fail repeatedly while the selected binding stays live.
 // Neither cancellation nor the old two-second correction watchdog may force
 // a GATT renewal into the next PA acquisition opportunity.
 parent_synced=false;upstream_retry_at=0;lt_acquiring=false;
 lt_renew_at=UINT64_C(4800000000);last_context_progress=16000000;
 uint64_t renew=lt_renew_at;unsigned recoveries=upstream_recoveries;
 for(unsigned attempt=0;attempt<4;attempt++) {
  creating=true;sync_started=1000000+attempt*2000000;fake_now=sync_started+1499999;
  assert(sync_acquisition_poll()&&creating&&cancel_calls==attempt);
  fake_now++;uint64_t until=sync_started+2000000;
  assert(sync_acquisition_poll()&&!creating&&cancel_until==until&&cancel_calls==attempt+1);
  assert(lt_renew_at==renew);
  parent_recovery_poll(fake_now*16);
  assert(lt_renew_at==renew&&upstream_recoveries==recoveries+attempt+1);
 }
 // Lost established PA also retries within the binding; actual permission
 // expiry must still request a fresh authenticated challenge.
 parent_recovery_poll(UINT64_C(1600000000));assert(lt_renew_at==renew);
 admission_live=false;parent_recovery_poll(UINT64_C(1600000000));
 assert(!lt_renew_at&&upstream_recoveries==recoveries+5);
 // Established PA with no corrected-time progress still uses bounded rebind.
 admission_live=parent_synced=true;lt_renew_at=renew;upstream_retry_at=0;
 parent_recovery_poll(last_context_progress+31999999);assert(lt_renew_at==renew);
 parent_recovery_poll(last_context_progress+32000000);assert(!lt_renew_at);
 // Useful time, an active ACL and an in-progress PA attempt preserve ownership.
 lt_renew_at=renew;upstream_retry_at=0;upstream_usable=true;
 parent_recovery_poll(UINT64_C(1600000000));assert(lt_renew_at==renew);
 upstream_usable=false;lt_conn=&train;parent_recovery_poll(UINT64_C(1600000000));assert(lt_renew_at==renew);
 lt_conn=NULL;creating=true;parent_recovery_poll(UINT64_C(1600000000));assert(lt_renew_at==renew);
 // A failed cancellation fails closed at the original deadline, with no renew.
 sync_started=10000000;fake_now=11500000;drain_ok=false;
 assert(!sync_acquisition_poll()&&faulted&&creating&&lt_renew_at==renew&&cancel_until==12000000);
 // Total outage waits for actual ACL release, with no selection/state discard
 // while the previous owner still exists. No alternative locator is needed.
 outage_due=true;faulted=false;stop_fails=false;drain_ok=true;
 routes.node[0].id=11;parent_known=parent_locked=parent_relay=running=slot_selected=true;
 parent_synced=creating=false;sync=NULL;lt_conn=&train;
 parent_selected_at=parent_stage_at=upstream_bad_since=1;
 timing.bound=true;fit.valid=true;current_origin.expires=99;sent_count=2;
 assert(parent_loss_poll(fake_now,fake_now*16)&&lt_paused&&parent_known&&timing.bound);
 assert(!failure_records&&!deferrals);
 lt_conn=NULL;sync=&fake_sync;creating=true;sync_started=fake_now-1750000;
 assert(parent_loss_poll(fake_now,fake_now*16));
 assert(cancel_until==fake_now+250000); // Original PA attempt wins over 500ms.
 assert(!parent_known&&!parent_synced&&!creating&&!slot_selected);
 assert(!timing.bound&&!fit.valid&&!current_origin.expires&&!sent_count&&!running);
 assert(!parent_locked&&!parent_failed&&!parent_relay&&!parent_admission);
 assert(!parent_selected_at&&!parent_stage_at&&!upstream_bad_since);
 assert(failure_records==1&&deferrals==1&&!lt_paused);
 // Failed controller drain retains the selection and authentication state;
 // the existing fault/watchdog path owns that failure, never unsafe reuse.
 parent_known=true;sync=&fake_sync;creating=true;drain_ok=false;timing.bound=true;
 assert(parent_loss_poll(fake_now,fake_now*16)&&parent_known&&timing.bound&&failure_records==1);
 sync=NULL;creating=false;drain_ok=true;stop_fails=true;running=true;
 assert(parent_loss_poll(fake_now,fake_now*16)&&parent_known&&timing.bound&&failure_records==1);
 stop_fails=false;outage_due=false;
 assert(!parent_loss_poll(fake_now,fake_now*16)&&parent_known&&failure_records==1);
 /* A current admission can start PA before any timing-only scan report.
  * A rejected command with no object neither faults nor owns a sync. */
 faulted=false;node=1;scanning=true;parent=42;create_result=-EACCES;
 sync_try_start(false);assert(!create_calls);
 lt_conn=&train;sync_try_start(true);assert(!create_calls);lt_conn=NULL;
 sync_try_start(true);assert(create_calls==1&&!faulted&&!creating&&!sync);
 uint64_t retry=sync_retry_at;assert(retry==fake_now+20000);
 fake_now=retry-1;sync_try_start(true);assert(create_calls==1);
 fake_now=retry;sync_try_start(false);assert(create_calls==1);
 create_result=0;sync_try_start(true);assert(create_calls==2&&creating&&sync==&fake_sync);
 assert(sync_started==retry&&sync_sid==12&&observed_sync_param.addr==parent);
 sync_try_start(true);assert(create_calls==2);
 sync=NULL;creating=false;create_result=-EINVAL;
 sync_try_start(true);assert(create_calls==3&&faulted&&!creating&&!sync);
 sync_close_races();
 puts("PASS actual RC handoff/rebind and PA retry: live binding keeps renewal deadline, expired binding and stalled established stream rebind, original cancellation deadline fails closed");
 return 0;
}
