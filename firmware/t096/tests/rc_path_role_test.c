/* MIT. Copyright (c) 2026 Jonathan Yantis. Actual layout/extension boundary. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "rc_dynamic.h"
#include "rc_phase_policy.h"
#include "rc_slots.h"
#include "rc_stream_quality.h"
#include "rc_transport_hold.h"
static struct rc_pa_recovery pa_recovery;
static struct rc_stream_sample stream_sample;
#define RC_FIELD_HOLD_TICKS UINT64_C(8000000)
static bool transmitter=true,running,phase_admitted,start_prepared,slot_selected,holdover_expired,fit_rms_valid;
static uint64_t self_identity=3001,local_boot=31,restart_at,discipline_at,phase_rx,phase_step_at,phase_log_at;
static uint32_t capture_epoch=4,train=1,sent_count;
static uint8_t retained_slot,current_proof[16];
static struct rc5_routes routes;
static struct rc5_state timing;
static struct rc5_rate_fit fit;
static struct rc5_clock local_clock;
static struct rc5_origin current_origin;
static struct rc_phase_retry phase_retry;
static struct rc7_path upstream_path,publication_path;
static struct rc_slots slot_state;
static int64_t slot_target_ns,parent_slot_delta_ns;
static bool stop(void){running=false;return true;}
static void check(bool yes,const char *why){(void)why;assert(yes);}
static void r2_shadow_normal_withdraw(void){}
#include "rc_path_role_under_test.h"
_Static_assert(sizeof(node)==1&&sizeof(parent_index)==1,"Actual bounded owner storage");
static struct rc7_path parent(unsigned depth,unsigned slot){
 struct rc7_path p={.depth=depth,.source_epoch=1};
 p.node[0]=(struct rc7_node){.id=1001,.boot=11,.train=1,.epoch=1,.slot=0,.role=0};
 p.node[1]=(struct rc7_node){.id=2001,.boot=21,.train=1,.epoch=2,.slot=depth==1?slot:1,.role=1};
 if(depth==2)p.node[2]=(struct rc7_node){.id=2501,.boot=25,.train=1,.epoch=3,.slot=slot,.role=1};
 assert(rc7_path_valid(&p));return p;
}
static void reset(void){
 memset(&routes,0,sizeof routes);memset(&upstream_path,0,sizeof upstream_path);node=0;retained_slot=0;slot_selected=false;running=false;transmitter=true;self_identity=3001;
}
int main(void){
 assert(rc_map_hold_until(UINT64_MAX-10,UINT64_MAX-5,12000000,UINT64_MAX)==UINT64_MAX);
 assert(rc_map_hold_until(10,15,12000000,999)==999);
 for(unsigned first_slot=1;first_slot<=2;first_slot++){
  reset();struct rc7_path p=parent(1,first_slot);
  rc_phase_retry_failed(&phase_retry,123);
  assert(parent_path_usable(&p)&&layout_path(&p));
  assert(!phase_retry.until&&!phase_retry.shift);
  assert(routes.node[node].transmitter&&routes.node[node].depth==2&&routes.node[node].slot==first_slot+1);
  assert(local_clock.hold_ticks==12000000);
  assert(make_publication_path()&&publication_path.depth==2&&publication_path.node[2].id==self_identity);
  /* An explicitly receive-only client accepts any eligible publisher. */
  struct rc7_path rc2=publication_path;reset();self_identity=4001;transmitter=false;
  assert(parent_path_usable(&rc2)&&layout_path(&rc2));
  assert(node==3&&parent_index==2&&local_clock.hold_ticks==12000000);
  assert(!routes.node[node].transmitter&&routes.node[node].depth==2&&routes.node[node].slot==255);
  assert(!make_publication_path());
 }
 reset();struct rc7_path terminal=parent(1,3);
 assert(parent_path_usable(&terminal)&&layout_path(&terminal));
 assert(!routes.node[node].transmitter&&routes.node[node].slot==255&&!make_publication_path());
 reset();terminal=parent(2,3);assert(parent_path_usable(&terminal)&&layout_path(&terminal));
 assert(slot_state.cyclic&&routes.node[node].slot==1&&parent_slot_delta_ns==31250000);
 assert(make_publication_path()&&publication_path.depth==3&&local_clock.hold_ticks==12000000);
 /* Same-path admission renewal while a deep relay is on air. A retained
  * slot from a previous topology is legal here but differs from the active one. */
 retained_slot=2;running=true;slot_selected=true;phase_admitted=true;
 timing.continuity=true;
 const uint32_t previous_train=train;
 assert(layout_path(&terminal));
 assert(timing.continuity);
 assert(routes.node[node].slot==1&&slot_target_ns==15625000&&running&&
        phase_admitted&&train==previous_train&&slot_selected);
 slot_selected=false;slot_state.scanning=true;
 assert(layout_path(&terminal)&&slot_state.scanning&&routes.node[node].slot==1);
 struct rc7_path rc3=publication_path;reset();self_identity=4001;
 stream_sample.count = RC_STREAM_WINDOW;
 stream_sample.total = RC_STREAM_WINDOW * 100u;
 assert(layout_path(&rc3)&&make_publication_path()&&publication_path.depth==4&&local_clock.hold_ticks==12000000);
 assert(!rc_stream_settled(&stream_sample)&&!timing.continuity);
 struct rc7_path rc4=publication_path;reset();self_identity=5001;
 assert(layout_path(&rc4)&&!routes.node[node].transmitter&&!make_publication_path()&&local_clock.hold_ticks==12000000);
 reset();transmitter=false;terminal=parent(1,1);
 assert(layout_path(&terminal)&&local_clock.hold_ticks==8000000);
 reset();terminal=parent(1,1);terminal.node[1].id=self_identity;
 assert(!parent_path_usable(&terminal)&&!layout_path(&terminal));
 puts("PASS actual RC1 through RC4 layout, phase wrap, terminal receive-only and loop refusal");
}
