/* SPDX-License-Identifier: Apache-2.0 */
#include "app.h"
#include <errno.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/drivers/clock_control.h>
#include <zephyr/drivers/clock_control/nrf_clock_control.h>
#include <zephyr/sys/onoff.h>
#define R2_LOCK_UNIT 7u
#include "health_lock.h"
static struct r2_platform state={.clock_result=-EAGAIN,.bt_result=-EAGAIN,.bt_submit=-EAGAIN,.close_result=-EAGAIN};
static struct k_spinlock lock;
static struct onoff_client clock_client;
K_SEM_DEFINE(close_requested,0,1);
K_THREAD_STACK_DEFINE(platform_stack,2048);
static struct k_thread platform_thread;
static void bluetooth_ready(int result)
{
#ifdef R2_BLE_CHANNEL_MAP
  /* Set once before publishing Bluetooth readiness. The controller inherits
   * this map at local train creation. Peer RX always uses the peer's map. */
  if (!result) {
    _Static_assert(!(R2_BLE_CHANNEL_MAP & 0xe0) &&
                   __builtin_popcountll(R2_BLE_CHANNEL_MAP) >= 21, "Invalid BLE channel map");
    uint8_t map[5];
    for (unsigned i = 0; i < sizeof map; ++i)
      map[i] = (uint8_t)(R2_BLE_CHANNEL_MAP >> (8 * (4 - i)));
    result = bt_le_set_chan_map(map);
  }
#endif
  k_spinlock_key_t key=k_spin_lock(&lock);
  state.bt_result=result; state.bt_end=k_uptime_get(); state.bt_done=true;
  k_spin_unlock(&lock,key);
}
static void worker(void *a,void *b,void *c)
{
  k_spinlock_key_t key=k_spin_lock(&lock); state.bt_start=k_uptime_get(); k_spin_unlock(&lock,key);
  int rc=bt_enable(bluetooth_ready);
  key=k_spin_lock(&lock); state.bt_submit=rc; k_spin_unlock(&lock,key);
  if(rc) bluetooth_ready(rc);
  (void)k_sem_take(&close_requested,K_FOREVER);
  rc=bt_disable();
  key=k_spin_lock(&lock);
  state.close_result=rc; state.close_end=k_uptime_get(); state.close_done=true;
  k_spin_unlock(&lock,key);
}
void r2_platform_start(void)
{
  /* This request ends before USB or bt_enable. The 20 ms probe is a test,
   * not an adopted HFXO reference or a delay used to repair the driver. */
  struct onoff_manager *manager=z_nrf_clock_control_get_onoff(CLOCK_CONTROL_NRF_SUBSYS_HF);
  state.clock_start=k_uptime_get();
  sys_notify_init_spinwait(&clock_client.notify);
  state.clock_request=onoff_request(manager,&clock_client);
  int result=-EAGAIN;
  if(state.clock_request>=0) {
    while(k_uptime_get()-state.clock_start<R2_CLOCK_MS) {
      if(!sys_notify_fetch_result(&clock_client.notify,&result)) break;
      k_sleep(K_MSEC(1));
    }
    state.clock_end=k_uptime_get();
    state.clock_result=state.clock_end-state.clock_start>=R2_CLOCK_MS?-ETIMEDOUT:result;
    state.clock_status=clock_control_get_status(DEVICE_DT_GET(DT_NODELABEL(clock)),CLOCK_CONTROL_NRF_SUBSYS_HF);
    state.clock_release=onoff_cancel_or_release(manager,&clock_client);
  } else {
    state.clock_result=state.clock_request; state.clock_end=k_uptime_get(); state.clock_release=0;
  }
  state.clock_done=true;
  /* No attempt to initialize Bluetooth after uncertain clock ownership. */
  if(state.clock_result || state.clock_release<0) return;
  k_thread_create(&platform_thread,platform_stack,K_THREAD_STACK_SIZEOF(platform_stack),worker,
    NULL,NULL,NULL,8,0,K_NO_WAIT);
  k_thread_name_set(&platform_thread,"r2_platform");
}
int r2_platform_close(void)
{
  struct r2_platform s; r2_platform_snapshot(&s);
  if(!s.bt_done || s.bt_result || s.bt_submit || s.close_done) return -EACCES;
  k_sem_give(&close_requested); return 0;
}
void r2_platform_snapshot(struct r2_platform *out)
{
  k_spinlock_key_t key=k_spin_lock(&lock); *out=state; k_spin_unlock(&lock,key);
}

#if defined(R2_GM7_NATIVE) && defined(R2_RC_PROFILE)
#include "rc_mesh.h"
/* Scan before either owner starts. Copy the report in the callback and do
 * key derivation on the calling thread. No callback references stack data. */
struct mesh_report { uint8_t g1[23], address[6]; };
K_MSGQ_DEFINE(mesh_reports, sizeof(struct mesh_report), 2, 1);
static bool mesh_field(struct bt_data *d, void *arg)
{
    if (d->type != BT_DATA_MANUFACTURER_DATA || d->data_len != 23 ||
        d->data[0] != 'G' || d->data[1] != '1')
        return true;
    struct mesh_report *r = arg;
    memcpy(r->g1, d->data, sizeof r->g1);
    (void)k_msgq_put(&mesh_reports, r, K_NO_WAIT);
    return false;
}
static void mesh_scan(const struct bt_le_scan_recv_info *info, struct net_buf_simple *ad)
{
    if (!(info->adv_props & BT_GAP_ADV_PROP_CONNECTABLE) ||
        info->addr->type != BT_ADDR_LE_RANDOM) return;
    struct mesh_report r;
    memcpy(r.address, info->addr->a.val, 6);
    bt_data_parse(ad, mesh_field, &r);
}
int r2_platform_discover(struct r2_group_config *trust, uint64_t self, bool cold)
{
    static struct bt_le_scan_cb cb = {.recv = mesh_scan};
    int rc = cold ? bt_enable(NULL) : 0;
    if (rc) return rc;
    k_msgq_purge(&mesh_reports);
    rc = bt_le_scan_cb_register(&cb);
    if (rc) { if (cold) (void)bt_disable(); return rc; }
    struct bt_le_scan_param scan = {.type = BT_LE_SCAN_TYPE_PASSIVE,
                                    .interval = 64, .window = 64};
    rc = bt_le_scan_start(&scan, NULL);
    if (!rc) {
        int64_t until = k_uptime_get() + 1500;
        struct mesh_report r;
        while (k_uptime_get() < until &&
               !k_msgq_get(&mesh_reports, &r, K_TIMEOUT_ABS_MS(until))) {
            uint64_t id = rc_mesh_g1(trust, r.g1, sizeof r.g1, true, r.address, self);
            if (id) { trust->id = id; break; }
        }
        rc = bt_le_scan_stop();
    }
    bt_le_scan_cb_unregister(&cb);
    int closed = cold ? bt_disable() : 0;
    return rc ? rc : closed;
}

/* ID0 cannot be reset in place. Caller has already joined the old owner
 * and verified the absence of UCS clients, advertising and pending work. */
int r2_platform_rebind(const struct r2_group_config *group, uint64_t self)
{
    uint8_t key[16];
    r2_group_pair_key(key, group, self, self);
    bt_addr_le_t own = {.type = BT_ADDR_LE_RANDOM};
    memcpy(own.a.val, key, 6);
    own.a.val[5] |= 0xc0;
    int rc = bt_disable();
    if (rc) return rc;
    rc = bt_id_create(&own, NULL);
    if (rc != BT_ID_DEFAULT) return rc < 0 ? rc : -EIO;
    rc = bt_enable(NULL);
#ifdef R2_BLE_CHANNEL_MAP
    if (!rc) {
        bluetooth_ready(0);
        rc = state.bt_result;
    }
#endif
    return rc;
}
#endif
