/* Execute the actual RC-only selector functions extracted by the runner. */
#include <assert.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct {uint8_t bytes[7];} bt_addr_le_t;
static int bt_addr_le_cmp(const bt_addr_le_t *a,const bt_addr_le_t *b){return memcmp(a,b,sizeof *a);}
static uint64_t self_identity=99,forced_parent;
static bool exclude_direct,parent_known;
static uint64_t fake_now;
static uint64_t mono_us(void){return fake_now;}
#include "rc_stream_quality.h"
#include "rc_search.h"
#include "rc_gm_failover.h"
#include "precision_servo.h"
#include "watchdog_policy.h"
#include "timing_events.h"
static unsigned failure_events;
static void selection_event(unsigned k,int result,uint64_t peer,uint32_t why,uint32_t stage,uint32_t age) {
 (void)k;(void)result;(void)peer;(void)stage;(void)age;
 if(why==4)++failure_events;
}
#define r2_timing_event selection_event
#include "rc_admission_policy.h"
static bool prefer_rc1;
#undef R2_RC1_PREFERRED
#define R2_RC1_PREFERRED prefer_rc1
static struct r2_link_quality delivery;
static struct {bool valid;} fit;
static struct {uint64_t expires,root,boot;} current_origin;
static unsigned local_clock;
static struct {bool bound,continuity;uint64_t context_until;} timing;
static uint64_t parent_count0_at;
#if defined(R2_HT1) && defined(R2_RC_PROFILE)
#define RC_HT1_RC3_LOCK_US 625000u
/* Selector fixtures simulate a direct parent, never an admitted RC3 path. */
static uint32_t rc5_lock_limit(const void *state){(void)state;return 250000u;}
#endif
static uint64_t discipline_at;
static struct rc_stream_sample stream_sample;
enum {RC5_LOCKED=1};
struct rc5_stamp {uint64_t ns;bool pll_tracking;unsigned state;};
static bool captured,tracking;
static bool parent_synced;
static bool rc5_clock_capture(void *c,void *t,uint64_t tick,struct rc5_stamp *stamp){(void)c;(void)t;*stamp=(struct rc5_stamp){.ns=tick,.pll_tracking=tracking,.state=RC5_LOCKED};return captured;}
static struct {struct {uint64_t id;} node[4];} routes;
#include "selection_under_test.h"
_Static_assert(sizeof(node)==1&&sizeof(parent_index)==1&&sizeof(parent_admission)==1,
               "Actual bounded owner storage");
static unsigned checks;
#define CHECK(x) do{assert(x);++checks;}while(0)

static void clear(void) {
 memset(candidates,0,sizeof candidates);candidate_since=upstream_bad_since=0;
 parent_search=(struct rc_search){0};
 gm_failover=(struct rc_gm_failover){0};
 parent_selected_at=parent_stage_at=parent_usable_at=0;fake_now=0;
 upstream_usable=relay_fallback=startup_admitted=startup_attempted=prefer_rc1=false;
 exclude_direct=parent_known=parent_synced=parent_failed=parent_locked=parent_relay=parent_ineligible=false;
 forced_parent=parent_admission=parent_min_hop=0;delivery=(struct r2_link_quality){0};
 stream_history=(struct rc_stream_history){0};stream_sample=(struct rc_stream_sample){0};
 captured=tracking=fit.valid=false;current_origin.expires=UINT64_MAX;
 current_origin.root=current_origin.boot=0;
 timing.bound=timing.continuity=false;parent_count0_at=timing.context_until=discipline_at=0;
}
static void seen(uint64_t id,bool relay,bool publishing,int8_t rssi,uint64_t now){bt_addr_le_t address={{0}};candidate_seen(&address,id,relay,publishing,relay,rssi,now);}
static uint64_t choose(uint64_t now){
 struct candidate *c=parent_failover_candidate(now);
 if(!c)c=candidate_choose(now);
 return c?c->id:0;
}
static bool loss_due(uint64_t now){return parent_loss_due(now,now*16);}
static void select_parent(uint64_t id,bool relay) {
 parent_selected_at=parent_stage_at=upstream_bad_since=fake_now;
 parent_usable_at=0;
 parent_known=parent_synced=startup_attempted=startup_admitted=true;
 parent_failed=parent_locked=parent_ineligible=tracking=false;
 upstream_usable=relay_fallback=false;stream_sample=(struct rc_stream_sample){0};
 delivery=(struct r2_link_quality){0};
 parent_admission=2;parent_relay=relay;routes.node[0].id=id;
 captured=fit.valid=true;r2_link_quality_bind(&delivery,id,1,1);
 delivery_tick(fake_now,fake_now);
}
static void bind(bool relay) {
 clear();fake_now=1000000;candidate_since=1;select_parent(11,relay);
}
static void sample_delivery(unsigned seconds, bool flicker, unsigned delivered) {
 static uint16_t event;
 for(unsigned i=0;i<seconds*16;i++) {
  fake_now+=62500;tracking=!flicker||((fake_now/1000000)%2==0);
  ++event;
  if (i%16 < delivered)
   r2_link_quality_rx(&delivery,1,event,fake_now);
  delivery_tick(fake_now,fake_now);
 }
}
static void sample(unsigned seconds,bool flicker) {
 sample_delivery(seconds, flicker, 16);
}
/* Complete actual host-owner exposure, with no controller airtime claim. */
static void collect_silent(uint64_t start) {
 for(uint64_t elapsed=0;elapsed<=RC_SEARCH_COLLECT_US;elapsed+=62500)
  rc_search_observe(&parent_search,true,start+elapsed);
}
/* Live advertisers repeat throughout collection. */
static void collect(uint64_t start) {
 collect_silent(start);
 for(unsigned i=0;i<8;i++){
  struct candidate c=candidates[i];
  if(c.relay&&c.fresh&&c.seen==start)
   candidate_seen(&c.address,c.id,true,c.publishing,c.depth,c.rssi,start+RC_SEARCH_COLLECT_US);
 }
}
static void continuity_fences(void) {
 for (int via=0;via<2;via++) {
  bind(via);
  timing.bound=true;timing.context_until=UINT64_MAX;
  sample(7,false);CHECK(!timing.continuity);
  sample(2,false);CHECK(timing.continuity);
  parent_count0_at=1;sample(1,false);CHECK(!timing.continuity);
  parent_count0_at=0;sample(1,false);CHECK(timing.continuity);
  tracking=false;delivery_tick(fake_now+1,fake_now+1);CHECK(!timing.continuity);
  sample(1,false);CHECK(timing.continuity);
  timing.context_until=fake_now;sample(1,false);CHECK(!timing.continuity);
  timing.context_until=UINT64_MAX;sample(1,false);CHECK(timing.continuity);
  parent_synced=false;sample(1,false);CHECK(!timing.continuity);
 }
 clear();
}
int main(void) {
 continuity_fences();
 const uint64_t collected=1000000+RC_SEARCH_COLLECT_US;
 (void)node;
 clear();fake_now=1;parent_wait(1);CHECK(parent_admission==1);
 fake_now=2;parent_wait(2);CHECK(parent_admission==2&&parent_stage_at==2);
 fake_now=3;parent_wait(3);CHECK(parent_admission==3&&parent_stage_at==3);
 fake_now=4;parent_wait(1);CHECK(parent_admission==3&&parent_stage_at==3);
 clear();seen(22,true,false,-40,1000000);
 CHECK(!choose(collected-1));collect(1000000);CHECK(choose(collected)==22);
 // A disappeared relay cannot recruit its former peer from the cache.
 clear();seen(22,true,true,-30,1000000);collect_silent(1000000);
 CHECK(!choose(collected));
 seen(22,true,false,-30,collected);collect(collected);CHECK(choose(collected+RC_SEARCH_COLLECT_US)==22);
 // A selected parent ends collection; paused scans cannot manufacture exposure.
 candidate_defer(22,collected);CHECK(!candidate_since&&!parent_search.owned);
 struct rc_search scan={0};rc_search_observe(&scan,true,1000000);
 rc_search_observe(&scan,false,2000000);rc_search_observe(&scan,true,3000000);
 CHECK(!scan.owned);CHECK(!rc_search_ready(&scan,1000000,1000000+RC_SEARCH_LIMIT_US-1));
 CHECK(rc_search_ready(&scan,1000000,1000000+RC_SEARCH_LIMIT_US));
 // Confidence-weighted usable time outranks one dB of extra RSSI.
 clear();startup_attempted=relay_fallback=true;
 seen(22,true,true,-40,1000000);seen(33,true,true,-41,1000000);
 struct rc_stream_row *bad=rc_stream_obtain(&stream_history,22,true,1000000);
 bad->usable=100;bad->delivery=500;bad->usable_samples=bad->delivery_samples=32;
 struct rc_stream_row *good=rc_stream_obtain(&stream_history,33,true,1000000);
 good->usable=good->delivery=1000;good->usable_samples=good->delivery_samples=32;
 collect(1000000);CHECK(choose(collected)==33);
 // Every recovery recollects and requires a recent relay sighting.
 candidate_defer(33,collected);seen(44,true,false,-30,12000000);
 CHECK(!choose(12000000+RC_SEARCH_COLLECT_US-1));collect(12000000);
 CHECK(choose(12000000+RC_SEARCH_COLLECT_US)==44);
 clear();seen(11,false,false,-60,1000000);seen(22,true,false,-30,1000000);
 collect(1000000);CHECK(choose(collected)==11); // Cold GM preference preserved.
 clear();prefer_rc1=true;
 bt_addr_le_t relay_address={{0}};
 seen(11,false,false,-20,1000000);
 candidate_seen(&relay_address,33,true,true,2,-15,1000000); // RC2
 seen(22,true,false,-60,1000000); // Nearby RC1, still idle.
 collect(1000000);CHECK(choose(collected)==11); // A GM outranks every relay.
 clear();prefer_rc1=true;
 candidate_seen(&relay_address,33,true,true,2,-15,1000000);
 seen(22,true,true,-15,1000000);
 collect(1000000);CHECK(choose(collected)==22); // RC1 breaks a quality tie.
 bind(true);prefer_rc1=true;sample(10,false);CHECK(parent_locked);
 sample_delivery(4,true,9);
 seen(22,false,false,-40,fake_now);
 candidates[0].serving=true; // Signed ingress checked in rc_gm_failover_test.
 CHECK(rc_gm_hint_observe(&gm_failover,22,100,1,1,fake_now/1000,fake_now/1000,2000000,false,false));
 CHECK(!choose(fake_now)); // A short loss burst does not spend the GM attempt.
 sample_delivery(18,false,9);
 seen(22,false,false,-40,fake_now);
 CHECK(rc_gm_hint_observe(&gm_failover,22,100,1,2,fake_now/1000,fake_now/1000,2000000,false,false));
 CHECK(rc_gm_hint_fresh(&gm_failover,fake_now/1000));
 CHECK(!choose(fake_now)); // Low delivery alone still supplies usable time.
 sample_delivery(8,true,9);
 seen(22,false,false,-40,fake_now);
 CHECK(!choose(fake_now)); // The signed locator has expired.
 CHECK(rc_gm_hint_observe(&gm_failover,22,100,1,3,fake_now/1000,fake_now/1000,2000000,false,false));
 CHECK(!parent_failover_candidate(fake_now)&&!choose(fake_now));
 parent_synced=false;
 CHECK(!parent_failover_candidate(fake_now)&&!choose(fake_now));
 CHECK(loss_due(parent_usable_at+RC_STREAM_RELAY_OUTAGE_US));
 forced_parent=11;
 CHECK(!parent_failover_candidate(fake_now)&&!choose(fake_now));
 forced_parent=0;
 parent_synced=true;sample(8,false);seen(22,false,false,-40,fake_now);
 CHECK(rc_gm_hint_observe(&gm_failover,22,100,1,4,fake_now/1000,fake_now/1000,2000000,false,false));
 CHECK(rc_gm_hint_fresh(&gm_failover,fake_now/1000));
 CHECK(!choose(fake_now));
 clear();prefer_rc1=true;seen(11,false,false,-20,1000000);
 collect(1000000);CHECK(choose(collected)==11); // No RC1, use direct GM.
 // A positively authenticated non-root cannot trap direct-root search.
 bind(false);fake_now=4000000;candidate_nonroot(11,fake_now);
 CHECK(parent_ineligible);delivery_tick(fake_now,fake_now);CHECK(relay_fallback);
 // Reject a newly cyclic route even if the previous map still looked usable.
 bind(true);sample(10,false);CHECK(upstream_usable);
 bt_addr_le_t invalid={{0}};
 candidate_seen(&invalid,11,true,false,0,-30,fake_now);
 CHECK(parent_ineligible&&loss_due(fake_now));
 bind(true);parent_admission=0;parent_synced=false;timing.bound=false;
 candidate_since=fake_now;collect_silent(fake_now);
 CHECK(loss_due(fake_now+RC_SEARCH_COLLECT_US));
 seen(11,true,false,-40,fake_now+RC_SEARCH_COLLECT_US);
 CHECK(!loss_due(fake_now+RC_SEARCH_COLLECT_US));
 parent_wait(1);CHECK(!loss_due(fake_now+RC_SEARCH_COLLECT_US+RC_RELAY_HINT_US));
 // Full admission, then first PA establishes its single five-minute stage.
 bind(true);parent_admission=0;parent_synced=false;
 uint64_t selected=parent_selected_at;
 fake_now=selected+179000000;CHECK(parent_acquiring(fake_now));
 parent_wait(1);uint64_t pending=parent_stage_at;
 fake_now++;parent_wait(1);CHECK(parent_stage_at==pending);
 startup_complete();CHECK(parent_admission==2);
 fake_now=selected+250000000;parent_wait(3);
 uint64_t first_pa=parent_stage_at;
 fake_now=first_pa+299999999;parent_wait(3);
 CHECK(parent_stage_at==first_pa&&parent_acquiring(fake_now));
 fake_now++;CHECK(!parent_acquiring(fake_now));
 fake_now=selected+599999999;CHECK(!parent_acquiring(fake_now));
 parent_stage_at=fake_now;CHECK(parent_acquiring(fake_now));
 fake_now++;CHECK(!parent_acquiring(fake_now)); // Absolute ceiling wins.
 // Sustained lock holds through a long degraded episode and stronger peers.
 bind(true);sample(10,false);CHECK(parent_locked&&!relay_fallback);
 seen(22,false,false,-20,fake_now);collect(fake_now);
 CHECK(!choose(fake_now+RC_SEARCH_COLLECT_US));
 tracking=false;delivery_tick(fake_now,fake_now);
 sample(299,true); // Flickering lock cannot erase an unstable episode.
 CHECK(!relay_fallback);
 tracking=false;sample(20,true);CHECK(relay_fallback);
 seen(33,true,false,-50,fake_now);collect(fake_now);
 CHECK(choose(fake_now+RC_SEARCH_COLLECT_US)==33);unsigned events=failure_events;
 CHECK(!events&&!parent_failed);
 parent_failure_record(fake_now+10000000,4); // Owner committed the handoff.
 CHECK(failure_events==events+1&&parent_failed);
 CHECK(rc_stream_blocked(&stream_history,11,true,fake_now+10000001));
 // RC1 and RC2 are the same relay candidate class. The path-role suite checks
 // authenticated RC2 depth and leaf layout. Long intermittent RC1 trouble
 // must reach automatic search before the watchdog can restart the scope.
 bind(true);parent_wait(3);struct r2_wd_policy wd={0};
 for(unsigned i=0;i<320u*16u;i++){
  fake_now+=62500;tracking=(fake_now/1000000)%2==0;
  r2_link_quality_rx(&delivery,1,(uint16_t)i,fake_now);
  delivery_tick(fake_now,fake_now);
  CHECK(r2_wd_policy_step(&wd,(uint32_t)(fake_now/1000),true,true,
      upstream_usable,false,0)==R2_WD_NONE);
 }
 CHECK(relay_fallback&&!wd.retries);
 seen(11,true,true,-25,fake_now); // Current RC1 remains loud but unreliable.
 seen(22,true,true,-40,fake_now); // Nearby eligible RC2 gets no depth bonus.
 collect(fake_now);CHECK(choose(fake_now+RC_SEARCH_COLLECT_US)==22);
 parent_failure_record(fake_now+10000000,4);
 CHECK(rc_stream_blocked(&stream_history,11,true,fake_now+10000000));
 // With no trouble, the current parent remains retained despite alternatives.
 bind(true);sample(10,false);seen(22,true,true,-20,fake_now);collect(fake_now);
 CHECK(!choose(fake_now+RC_SEARCH_COLLECT_US));
 // Valid output still disappears immediately when its source expires.
 bind(true);sample(10,false);CHECK(upstream_usable);
 current_origin.expires=fake_now;delivery_tick(fake_now,fake_now);
 CHECK(!upstream_usable&&!relay_fallback);
 // Power loss of a settled parent bypasses its remaining acquisition trial.
 // No alternative locator is needed to retire the dead selection.
 bind(true);sample(10,false);CHECK(parent_locked);
 parent_synced=captured=tracking=false;delivery_tick(fake_now,fake_now);
 uint64_t lost=fake_now;
 CHECK(parent_acquiring(lost)&&!loss_due(lost+RC_STREAM_RELAY_OUTAGE_US-1));
 fake_now=lost+RC_STREAM_RELAY_OUTAGE_US;delivery_tick(fake_now,fake_now);
 CHECK(!relay_fallback&&loss_due(fake_now));
 // A single later PA establishment/admission stage cannot restart this loss.
 parent_wait(3);parent_synced=false;
 fake_now++;delivery_tick(fake_now,fake_now);CHECK(loss_due(fake_now));
 // Before the grace expires the same scope may resume usable time.
 bind(true);sample(10,false);parent_synced=false;captured=false;
 delivery_tick(fake_now,fake_now);fake_now+=9000000;
 parent_synced=captured=tracking=true;delivery_tick(fake_now,fake_now);
 CHECK(upstream_usable&&!loss_due(fake_now));
 // Cold admission and a live PA carrying no usable source keep their own
 // bounded trials, then exhausted recovery must retire without a candidate.
 bind(true);parent_locked=false;parent_synced=false;captured=false;
 fake_now+=10000000;delivery_tick(fake_now,fake_now);CHECK(!loss_due(fake_now));
 fake_now=parent_selected_at+RC_STREAM_TRIAL_US;delivery_tick(fake_now,fake_now);
 CHECK(relay_fallback&&loss_due(fake_now));
 bind(true);sample(10,false);captured=false;
 delivery_tick(fake_now,fake_now);fake_now+=10000000;delivery_tick(fake_now,fake_now);
 CHECK(parent_synced&&!loss_due(fake_now));
 fake_now+=RC_STREAM_RELAY_LOSS_US;delivery_tick(fake_now,fake_now);
 CHECK(loss_due(fake_now));
 // A cleared failed selection can reauthenticate the same identity after
 // probation; quality history and the failure penalty are still retained.
 parent_failure_record(fake_now,5);CHECK(parent_failed);
 parent_known=false;candidate_defer(11,fake_now);fake_now+=31000000;
 seen(11,true,true,-40,fake_now);collect(fake_now);
 CHECK(choose(fake_now+RC_SEARCH_COLLECT_US)==11);
 // An admitted direct GM can deliver intermittent corrections for longer
 // than the original acquisition trial without meeting sustained lock.
 bind(false);parent_wait(3);fake_now+=RC_STREAM_GM_TRIAL_US;
 captured=false;delivery_tick(fake_now,fake_now);
 CHECK(relay_fallback&&!upstream_usable&&!parent_locked);
 timing.bound=true;timing.context_until=(fake_now+10000000)*16;
 discipline_at=(fake_now-1000000)*16;
 CHECK(!loss_due(fake_now));
 seen(11,false,false,-20,fake_now);collect(fake_now);
 CHECK(!choose(fake_now+RC_SEARCH_COLLECT_US)&&!parent_failed);
 timing.context_until=fake_now*16;CHECK(loss_due(fake_now));
 timing.context_until=(fake_now+10000000)*16;
 CHECK(!loss_due(fake_now+999999));CHECK(loss_due(fake_now+1000000));
 parent_failure_record(fake_now,5);
 CHECK(rc_stream_blocked(&stream_history,11,false,fake_now+9999999));
 CHECK(!rc_stream_blocked(&stream_history,11,false,fake_now+10000000));
 parent_known=false;candidate_defer(11,fake_now);
 fake_now+=5000000;seen(11,false,false,-20,fake_now);collect(fake_now);
 CHECK(choose(fake_now+RC_SEARCH_COLLECT_US)==11);
 // Explicit parent identity accepts the same exact ID through its observed
 // GM or RC class. It does not change the default automatic retention policy.
 CHECK(rc_admission_g1_direct(1,true));
 CHECK(!rc_admission_g1_direct(65,true)); // Passive client is not a directGM.
 CHECK(!rc_admission_g1_direct(1,false));
 CHECK(!rc_admission_g1_direct(0,true));
 clear();forced_parent=11;seen(11,false,false,-60,1000000);
 seen(22,false,false,-20,1000000);seen(33,true,true,-20,1000000);
 CHECK(choose(1040000)==11);CHECK(!candidate_choose(1040001)->relay);
 unsigned kept=0;for(unsigned i=0;i<8;i++)kept+=candidates[i].id!=0;CHECK(kept==1);
 clear();forced_parent=22;seen(11,false,false,-20,1000000);
 seen(22,true,false,-60,1000000);CHECK(choose(1040000)==22);
 CHECK(candidate_choose(1040001)->relay);
 clear();forced_parent=44;seen(11,false,false,-20,1000000);
 seen(22,true,true,-20,1000000);CHECK(!choose(1040000));
 // An enrollment that excludes directGM still excludes it when ID is forced.
 clear();forced_parent=11;exclude_direct=true;
 seen(11,false,false,-20,1000000);CHECK(!choose(1040000));
 // Stale and nonfresh forced-ID locators are not manufactured into a parent.
 clear();forced_parent=11;seen(11,false,false,-20,1000000);
 CHECK(!choose(1200000));
 clear();forced_parent=11;seen(11,false,false,-20,1000000);
 candidate_defer(11,1000001);CHECK(!choose(1040000));
 // Explicit relay-only diagnostics retain their fast collection and role fence.
 clear();exclude_direct=true;seen(11,false,false,-20,1000000);
 seen(22,true,false,-40,1000000);CHECK(choose(1040000)==22);
 // A known shallow path is excluded. A pathless locator also revokes an earlier rooted hint.
 for(unsigned floor=1;floor<=3;floor++){
  clear();parent_min_hop=floor;
  bt_addr_le_t address={{0}};
  for(unsigned depth=0;depth<=4;depth++){
   candidate_seen(&address,21+depth,true,true,depth,-40,1000000);
   CHECK(!!candidate_find(21+depth,true)==(depth>=floor));
  }
  seen(11,false,false,-20,1000000);CHECK(!candidate_find(11,false));
  collect(1000000);
  CHECK(choose(1000000+RC_SEARCH_COLLECT_US)>=21+floor);
  candidate_seen(&address,21+floor,true,true,floor-1,-40,1000001);
  CHECK(!candidate_find(21+floor,true)->fresh);
  candidate_seen(&address,41,true,false,0,-40,1000002);
  CHECK(!candidate_find(41,true));
  candidate_seen(&address,41,true,false,floor,-40,1000003);
  CHECK(candidate_find(41,true)->fresh);
  candidate_seen(&address,41,true,false,0,-40,1000004);
  CHECK(!candidate_find(41,true)->fresh);
 }
 printf("PASS %u production field-selection assertions\n",checks);
 return 0;
}
