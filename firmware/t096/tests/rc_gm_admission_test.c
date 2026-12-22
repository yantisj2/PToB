/* Actual RC GM admission body and RC7 coarse replay envelope, cold context. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "rc_gm_adapter.h"
#include "../protocol/ble_transport.h"
#include "timing_events.h"
#include "rc_stream_quality.h"
#include "rc_admission_policy.h"
static struct rc_stream_history stream_history;
static struct rc_stream_sample stream_sample;
static struct rc5_gm_context gm_context;
static uint32_t gm_admission_diagnostic[7];
static int state_lock,locked;
#define K_FOREVER 0
static void k_mutex_lock(int *p,int forever){(void)p;(void)forever;assert(!locked);locked=1;}
static void k_mutex_unlock(int *p){(void)p;assert(locked);locked=0;}
static struct r2_join_exchange gm_exchange;
static struct r2_group_config group={.psk={1},.id=5,.epoch=1};
static uint64_t lt_deadline,lt_next,lt_budget_until,last_context_progress,lt_renew_at;
static unsigned lt_rejects,lt_bindings,lt_attempts,lt_phase,deferred,nonroot;
#define LT_GM_PROOF 1
static uint64_t lt_now(void){return UINT64_C(16000000);}
static unsigned admission_lamps;
static uint64_t mono_us(void){return lt_now()/16;}
void r2_ble_note_lamp(enum r2_ble_lamp kind,bool tx,uint64_t at){
 assert(kind==R2_LAMP_ADM&&!tx&&at==mono_us());++admission_lamps;
}
static void startup_complete(void){}
static void candidate_defer(uint64_t id,uint64_t now){(void)id;(void)now;++deferred;}
static void candidate_nonroot(uint64_t id,uint64_t now){(void)id;(void)now;++nonroot;}
#include "rc_gm_admission_under_test.h"
int main(void){
 struct r2_join_record r={.kind=R2_JOIN_ACCEPT,.sender=1,.receiver=2,.sender_boot=3,.receiver_boot=4,.client_nonce=5,.server_nonce=6,.sequence=7,.created_us=1000000,.root=1,.root_boot=3,.source_epoch=9,.publication=1,.utc_us=1792078397000000,.remaining_us=1500000,.source_flags=1,.source_bound_us=40000};
 strcpy(r.name,"source");
 assert(gm_accept(&r,980000,1000000,16000000));assert(gm_context.authenticated&&gm_context.rebind);
 assert(gm_admission_diagnostic[0]==1&&gm_admission_diagnostic[1]==5&&gm_admission_diagnostic[2]==20000&&gm_admission_diagnostic[6]==50104&&!locked);
 gm_context=(struct rc5_gm_context){0};
 /* The observed145246us round must fit RC7, while normal GM admission stays strict. */
 struct r2_join_time normal;
 assert(!r2_group_join_time(&normal,&r,854754,1000000,40000));
 assert(gm_accept(&r,854754,1000000,16000000));
 assert(gm_context.authenticated&&gm_admission_diagnostic[6]==112978);
 assert(gm_context.time.until==1000000+r.remaining_us-145246-40000-355);
 assert(gm_accept(&r,800000,1000000,16000000));
 assert(gm_admission_diagnostic[6]>100000);
 gm_context=(struct rc5_gm_context){0};
 assert(!gm_accept(&r,750000,1000000,16000000));assert(!gm_context.authenticated);
 assert(!gm_accept(&r,1000001,1000000,16000000));
 r.source_bound_us=50001;assert(!gm_accept(&r,980000,1000000,16000000));r.source_bound_us=40000;
 /* Fresh RC admission preserves every codec/permission fence, including the
  * worst permitted RTT/source bound. No fit/precision permission is minted. */
 r.source_bound_us=50000;assert(gm_accept(&r,750001,1000000,16000000));
 assert(gm_context.time.uncertainty_us==175564);
 gm_context=(struct rc5_gm_context){0};r.capabilities=8;
 assert(!gm_accept(&r,980000,1000000,16000000));r.capabilities=0;
 r.source_flags=0;assert(!gm_accept(&r,980000,1000000,16000000));r.source_flags=1;
 r.source_bound_us=40000;
 r.root=7;r.root_boot=8;assert(!gm_accept(&r,980000,1000000,16000000));assert(gm_admission_diagnostic[1]==3&&!gm_context.authenticated);
 r.root=1;r.root_boot=3;r.remaining_us=50000;assert(!gm_accept(&r,980000,1000000,16000000));assert(gm_admission_diagnostic[1]==4&&!gm_context.authenticated);
 r.root=r.root_boot=0;r.source_flags=0;
 assert(!gm_accept(&r,980000,1000000,16000000)&&gm_admission_diagnostic[1]==6);
 r.root=1;r.root_boot=4;r.source_flags=1;
 assert(!gm_accept(&r,980000,1000000,16000000)&&gm_admission_diagnostic[1]==7);
 gm_admission_record(NULL,2,1,1);assert(gm_admission_diagnostic[1]==1&&gm_admission_diagnostic[2]==UINT32_MAX&&gm_admission_diagnostic[6]==UINT32_MAX&&!locked);
 /* Real authenticated NO_SOURCE accepts exchange identity but preserves the
  * productive context; replay/MAC failures cannot cause nonroot cooldown. */
 r=(struct r2_join_record){.kind=R2_JOIN_ACCEPT,.sender=1,.receiver=2,.sender_boot=3,.receiver_boot=4,.client_nonce=5,.server_nonce=6,.sequence=7,.created_us=1000000,.echo_us=980000};strcpy(r.name,"source");
 gm_exchange=(struct r2_join_exchange){.self=2,.peer=1,.boot=4,.peer_boot=3,.nonce=5,.remote_nonce=6,.until=2000000,.proof_at=980000,.challenged=true};
 gm_context=(struct rc5_gm_context){.authenticated=true,.at_tick=123};
 uint8_t wire[R2_GROUP_JOIN_BYTES];assert(!r2_group_join_encode(wire,&r,&group));
 gm_apply(wire);assert(gm_admission_diagnostic[1]==6&&!deferred&&!nonroot&&gm_context.authenticated&&gm_context.at_tick==123);
 unsigned rejects=lt_rejects;gm_apply(wire);assert(lt_rejects==rejects+1&&gm_admission_diagnostic[1]==2&&!nonroot);
 assert(admission_lamps==1);
 wire[R2_GROUP_JOIN_BYTES-1]^=1;gm_apply(wire);assert(admission_lamps==1);assert(gm_admission_diagnostic[1]==1&&!nonroot&&gm_context.authenticated);
 /* Forced selection remains advisory: wrong-group and wrong-exchange peers
  * cannot turn a directGM locator into fresh authenticated time. */
 struct r2_group_config wrong_group=group;wrong_group.id^=1;
 assert(!r2_group_join_encode(wire,&r,&wrong_group));
 unsigned bindings_before=lt_bindings;uint64_t prior_tick=gm_context.at_tick;
 gm_apply(wire);assert(gm_admission_diagnostic[1]==1&&lt_bindings==bindings_before&&gm_context.at_tick==prior_tick);
 r.sender=9;r.sender_boot=10;assert(!r2_group_join_encode(wire,&r,&group));
 gm_apply(wire);assert(gm_admission_diagnostic[1]==2&&lt_bindings==bindings_before&&gm_context.at_tick==prior_tick);
 /* Production authenticated exchange accepts the observed slow but bounded
  * own-root proof with no retained context; replay cannot rebind it. */
 r=(struct r2_join_record){.kind=R2_JOIN_ACCEPT,.sender=1,.receiver=2,.sender_boot=3,.receiver_boot=4,
  .client_nonce=5,.server_nonce=6,.sequence=7,.created_us=1000000,.echo_us=854754,
  .root=1,.root_boot=3,.source_epoch=9,.publication=1,.utc_us=1792078397000000,
  .remaining_us=1500000,.source_flags=1,.source_bound_us=40000};strcpy(r.name,"source");
 gm_context=(struct rc5_gm_context){0};
 gm_exchange=(struct r2_join_exchange){.self=2,.peer=1,.boot=4,.peer_boot=3,.nonce=5,.remote_nonce=6,.until=2000000,.proof_at=854754,.challenged=true};
 assert(!r2_group_join_encode(wire,&r,&group));bindings_before=lt_bindings;
 gm_apply(wire);assert(lt_bindings==bindings_before+1&&gm_context.authenticated&&gm_context.time.uncertainty_us==112978);
 prior_tick=gm_context.at_tick;gm_apply(wire);assert(lt_bindings==bindings_before+1&&gm_context.at_tick==prior_tick);
 puts("PASS cold GM admission: RC7 cold interval, strict normal-GM100ms gate,250ms RTT, expiry subtraction, non-root refusal and bounded causal diagnostics; diagnostics grant no authority");return 0;
}
