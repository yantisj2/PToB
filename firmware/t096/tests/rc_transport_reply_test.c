/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <sys/types.h>
#include "rc_dynamic.h"
#define MIN(a, b) ((a)<(b)?(a):(b))
#define K_FOREVER 0
#define BT_ATT_ERR_UNLIKELY 14
#define BT_GATT_ERR(n) (-(n))

struct r2_capture {uint64_t tick;uint32_t epoch;};
#define BT_CONN_STATE_CONNECTED 2
struct bt_conn {int id;};
struct bt_conn_info {unsigned state;};
static uint16_t mtu=226;
static uint16_t bt_gatt_get_mtu(struct bt_conn *c){assert(c);return mtu;}
static int bt_conn_get_info(struct bt_conn *c,struct bt_conn_info *i){
  assert(c);i->state=BT_CONN_STATE_CONNECTED;return 0;
}
struct bt_gatt_attr {int id;};
static struct bt_conn connection, other;
static struct bt_conn *lt_conn=&connection;
static const bool lt_server=true;
static int lt_reply_lock;
static uint64_t lt_ready_until, lt_deadline=32000000;
static uint32_t lt_ready_epoch, capture_epoch=7, publication=1000;
static uint8_t lt_wire[RC_DYNAMIC_CONTROL_BYTES],lt_server_wire[RC_DYNAMIC_CONTROL_BYTES];
static bool slot_move_pending, captured=true;
static struct {bool scanning;} slot_state;
static struct rc7_control lt_reply,lt_request;
static struct rc5_clock local_clock;
static struct rc5_state timing={.bound=true,.context_until=31000000};
static struct rc5_origin current_origin={.expires=2550000000};
static const struct r2_group_config group={{1,2,3},7,9};
static struct r2_capture live_sample={.tick=16000000,.epoch=7};
static struct rc5_stamp current_stamp={.ns=1000000000,.state=RC5_LOCKED,.pll_tracking=true,.age_us=100000};

static bool r2_switch_rc_active(void){return true;}
static bool r2_capture_now(struct r2_capture *out){*out=live_sample;return captured;}
static void check(bool ok,const char *why){(void)why;assert(ok);}
static void k_mutex_lock(int *lock,unsigned wait){(void)wait;assert(!*lock);*lock=1;}
static void k_mutex_unlock(int *lock){assert(*lock);*lock=0;}
static ssize_t bt_gatt_attr_read(struct bt_conn *conn,const struct bt_gatt_attr *attr,void *buf,
                                 uint16_t len,uint16_t offset,const uint8_t *wire,size_t size){
  (void)attr;assert(conn==lt_conn && lt_reply_lock && offset==0 && len==size);
  memcpy(buf,wire,size);return len;
}
#define rc5_clock_capture clock_capture_under_test_control
static bool clock_capture_under_test_control(const struct rc5_clock *clock,const struct rc5_state *state,
                                              uint64_t tick,struct rc5_stamp *stamp){
  assert(clock==&local_clock&&state==&timing&&tick==live_sample.tick);
  *stamp=current_stamp;return captured;
}
#include "rc_transport_reply_under_test.h"

static struct rc7_control read_bound(void){
  uint8_t wire[RC_DYNAMIC_CONTROL_BYTES];
  assert(lt_server_read(lt_conn,NULL,wire,sizeof wire,0)==sizeof wire);
  struct rc7_control answer={0};
  assert(!rc7_control_decode(&answer,wire,sizeof wire,&group));
  return answer;
}

int main(void){
  struct rc7_path path={.source_epoch=9,.depth=1,
    .node={{.id=11,.boot=22,.train=1,.epoch=1},
           {.id=33,.boot=44,.train=1,.epoch=1,.slot=1,.role=1}}};
  const struct rc7_control capability={.type=RC7_CAPABILITY,.sender=33,.sender_boot=44,
    .next_challenge=7,.path=path,.publishing=true};
  lt_request=(struct rc7_control){.type=RC7_REQUEST,.sender=55,.target=33,.sender_boot=66,.target_boot=44,
    .challenge=7,.nonce=77,.sequence=88,.lease_us=1000000,.path=path};
  lt_reply=(struct rc7_control){.type=RC7_RESPONSE,.sender=33,.target=55,.sender_boot=44,.target_boot=66,
    .challenge=7,.nonce=77,.sequence=88,.lease_us=1000000,.next_challenge=8,.path=path};
  lt_publish_reply(&capability);
  struct rc7_control response=read_bound();
  assert(response.type==RC7_CAPABILITY&&response.next_challenge==7);
  assert(lt_server_read(&other,NULL,NULL,0,0)==BT_GATT_ERR(BT_ATT_ERR_UNLIKELY));
  mtu=225;
  assert(lt_server_read(lt_conn,NULL,NULL,0,0)==BT_GATT_ERR(BT_ATT_ERR_UNLIKELY));
  mtu=226;
  lt_server_response(live_sample.tick,true);
  response=read_bound();
  assert(response.ready&&response.publication_floor==1000&&response.nonce==77&&response.sequence==88);
  assert(lt_ready_until==16000000+(250000-100000)*16);
  live_sample.tick=lt_ready_until-1;
  assert(read_bound().ready);
  live_sample.tick=lt_ready_until;
  response=read_bound();
  assert(response.type==RC7_CAPABILITY&&response.next_challenge==7&&rc7_path_same(&path,&response.path));
  // A subsequent qualified sample may answer the same nonce. The old response
  // and stale publication floor are unavailable throughout the correction gap.
  publication=1001;current_stamp.ns+=150000000;
  lt_server_response(live_sample.tick,true);
  response=read_bound();
  assert(response.ready&&response.publication_floor==1001&&response.nonce==77&&response.lease_us==1000000);
  assert(lt_deadline==32000000);
  live_sample.epoch++;
  assert(read_bound().type==RC7_CAPABILITY);
  live_sample.epoch--;
  captured=false;
  assert(read_bound().type==RC7_CAPABILITY);
  captured=true;
  // The bounded response ceiling also follows the original upstream context.
  timing.context_until=live_sample.tick+40;
  lt_server_response(live_sample.tick,true);
  assert(lt_ready_until==timing.context_until&&read_bound().ready);
  live_sample.tick=timing.context_until;
  assert(read_bound().type==RC7_CAPABILITY);
  lt_server_response(live_sample.tick,false);
  response=read_bound();
  assert(response.type==RC7_RESPONSE&&!response.ready&&response.nonce==77&&response.sequence==88);
  assert(!response.root_hi_ns&&!response.root_lo_ns&&!response.source_expires_ns&&!response.publication_floor);
}
