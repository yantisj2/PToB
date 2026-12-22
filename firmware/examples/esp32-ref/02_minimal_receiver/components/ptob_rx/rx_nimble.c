// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "rx_port.h"
#include "counter.h"
#include "radio_math.h"
#include "relay_wire.h"
#include "esp_random.h"
#include <stdatomic.h>
#include "join_nimble.h"
#include "receive_stamp.h"
#include "esp_timer.h"
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

#if CONFIG_BT_NIMBLE_MAX_PERIODIC_SYNCS != 1
#error "Example 02 owns one periodic sync"
#endif

#ifndef PTOB_TIER
#define PTOB_TIER 0
#endif
enum {
    NO_SYNC = UINT16_MAX,
    ACQUIRE_US = 5000000,
    JOIN_RETRY_US = 2000000,
    REFRESH_US = 20000000,
    REFRESH_RETRY_US = 5000000
};
static struct ble_npl_callout poll;
static PtobLocator gm, candidate;
static PtobRoute route;
static RefCounterHealth health;
static unsigned max_depth, scan_window;
static int candidate_score;
static uint32_t sync_token;
static uint64_t blocked_peer, starts[2], reserve;
static int64_t choose_at, blocked_until, drain_until;
static bool attempting;
static atomic_uint attempts, pendings;

void ptob_port_diagnostics(PtobRxStatus *s)
{
    s->capture_drops = ptob_stamp_drops();
    s->relay_attempts = atomic_load(&attempts);
    s->relay_pending = atomic_load(&pendings);
}

static bool relay_budget(uint64_t now, bool warm)
{
    const uint64_t gap = now - starts[1];
    const bool normal = (!starts[1] || gap >= 20000000) && (!starts[0] || now - starts[0] >= 60000000);
    if (!normal) {
        if (warm || gap < 10000000 || (reserve && now - reserve < 60000000)) return false;
        reserve = now;
    }
    starts[0] = starts[1];
    starts[1] = now;
    atomic_fetch_add(&attempts, 1);
    return true;
}
static uint16_t sync_handle = NO_SYNC;
static int64_t sync_until, acquire_until, retry_at, refresh_at;
static uint8_t own_addr;
static bool poll_initialized;
static bool admitted, pending, scan_owned, running, stop_requested, terminate_requested, lost, fault;
static int gap_event(struct ble_gap_event *event, void *arg);

static bool stop_scan(void)
{
    if (!scan_owned) return true;
    const int rc = ble_gap_disc_cancel();
    if (rc && rc != BLE_HS_EALREADY) return false;
    scan_owned = false;
    return true;
}

static bool scan(void)
{
    // A different application owner may be using the global scanner.
    if (scan_owned) return true;
    if (ble_gap_disc_active()) return false;
    const struct ble_gap_ext_disc_params params = {.passive = 1, .itvl = 160, .window = scan_window};
    const int rc = ble_gap_ext_disc(own_addr, 0, 0, 0, 0, 0, &params, NULL, gap_event, NULL);
    scan_owned = rc == 0;
    return scan_owned;
}

static bool retire_sync(void)
{
    if (pending) {
        if (!terminate_requested) {
            const int rc = ble_gap_periodic_adv_sync_create_cancel();
            if (rc && rc != BLE_HS_EALREADY) return false;
            terminate_requested = true;
        }
        return false; // Wait for the real create completion, including cancellation.
    }
    if (sync_handle != NO_SYNC) {
        const int rc = ble_gap_periodic_adv_sync_terminate(sync_handle);
        if (rc && rc != BLE_HS_ENOTCONN && rc != BLE_HS_EALREADY) return false;
        sync_handle = NO_SYNC;
    }
    terminate_requested = false;
    admitted = false;
    memset(&gm, 0, sizeof gm);
    ptob_stamp_flush();
    return true;
}

static void stop_poll(void)
{
    if (poll_initialized) {
        ble_npl_callout_stop(&poll);
        ble_npl_callout_deinit(&poll);
        poll_initialized = false;
    }
}

static bool start_sync(void)
{
    const struct ble_gap_periodic_sync_params params = {.sync_timeout = 200};
    if (sync_token == UINT32_MAX) {
        fault = true;
        return false;
    }
    ++sync_token;
    ble_addr_t address = {.type = gm.address_type};
    memcpy(address.val, gm.address, sizeof address.val);
    pending = true;
    sync_until = esp_timer_get_time() + 3000000;
    if (!ble_gap_periodic_adv_sync_create(&address, PTOB_GM_SID, &params, gap_event,
                                          (void *)(uintptr_t)sync_token))
        return true;
    pending = false;
    return false;
}

static void follow_or_discover(int64_t now)
{
    PtobGmAnchor anchor;
    if (ptob_bootstrap_poll(now, &anchor) && !lost) {
        attempting = false;
        refresh_at = gm.depth
                         ? (int64_t)(anchor.received_us + (anchor.lease_until_us - anchor.received_us) / 2)
                         : now + REFRESH_US;
        if (admitted) {
            if (!ptob_rx_port_refresh_anchor(&anchor)) lost = true;
        } else {
            ptob_rx_port_set_anchor(&anchor);
            admitted = true;
            // Scan for the train's SyncInfo. Stop once sync completes.
            if (!scan() || !start_sync()) lost = true;
        }
    }

    if (attempting && !ptob_bootstrap_busy()) {
        attempting = false;
        if (gm.depth && ptob_relay_pending()) atomic_fetch_add(&pendings, 1);
        if (!admitted) {
            blocked_peer = gm.parent;
            blocked_until = now + (gm.depth ? 10000000 : 5000000) + esp_random() % 500000;
        }
    }
    uint64_t last_pair = 0;
    if (sync_handle != NO_SYNC) {
        // Unmatched reports alone cannot keep a stalled train selected.
        last_pair = ptob_rx_port_last_pair_us();
        const int64_t grace = gm.depth ? 15000000 : ACQUIRE_US;
        if (last_pair && (int64_t)last_pair + grace > acquire_until)
            acquire_until = (int64_t)last_pair + grace;
    }
    // A periodic train can survive while GATT fails. Reacquire before the
    // aging causal bound repeatedly clips valid pairs at each source expiry.
    if (ptob_rx_port_reacquire() || (admitted && !ptob_rx_port_anchor_live()) ||
        (pending && now >= sync_until) || (sync_handle != NO_SYNC && now >= acquire_until))
        lost = true;
    if (lost) {
        if (!drain_until) {
            drain_until = now + 2000000;
            blocked_peer = gm.parent;
            blocked_until = now + 5000000;
        }
        if (admitted) ptob_rx_port_clear_anchor();
        admitted = false;
        if (!ptob_bootstrap_stop() || !stop_scan() || !retire_sync()) return;
        lost = attempting = false;
        drain_until = 0;
    }
    if (ptob_bootstrap_busy()) return;
    if (admitted) {
        if (last_pair && now >= refresh_at) {
            if (gm.depth && !relay_budget(now, true)) return;
            refresh_at = now + (gm.depth ? 20000000 + esp_random() % 10000001 : REFRESH_RETRY_US);
            ptob_rx_port_note_refresh_attempt();
            attempting = ptob_bootstrap_start(&ptob_rx_trust, &gm, now, true);
        }
        return;
    }

    if (candidate.root && now >= choose_at) {
        if (now - choose_at > 500000) {
            candidate = (PtobLocator){0};
            return;
        }
        gm = candidate;
        candidate = (PtobLocator){0};
        if (gm.depth && !relay_budget(now, false)) {
            blocked_peer = gm.parent;
            blocked_until = now + 1000000;
            return;
        }
        retry_at = now + JOIN_RETRY_US + esp_random() % 500001;
        if (stop_scan() && ptob_bootstrap_start(&ptob_rx_trust, &gm, now, false)) {
            attempting = true;
            ptob_rx_port_state(PTOB_BOOTSTRAPPING);
            return;
        }
    }
    if (!scan()) {
        if (ble_gap_disc_active()) return; // App scanner is busy.
        fault = true;
    } else
        ptob_rx_port_state(PTOB_SEARCHING);
}

static void service(struct ble_npl_event *unused)
{
    (void)unused;
    if (!running) return;
    const int64_t now = esp_timer_get_time();
    uint64_t tick;
    if (ptob_stamp_fault() || ptob_rx_port_fault() || ptob_link_stuck(now) ||
        (drain_until && now >= drain_until))
        fault = true;
    if (!fault && !stop_requested &&
        (!ref_counter_port_now(&tick) || !ref_counter_health(&health, tick, (uint64_t)now)))
        fault = true;
    if (stop_requested || fault) {
        if (!drain_until) drain_until = now + 2000000;
        if (fault) ptob_rx_port_state(PTOB_FAULT);
        if (now >= drain_until) {
            stop_poll();
            return;
        }
        if (ptob_bootstrap_stop() && stop_scan() && retire_sync()) {
            ptob_rx_counter_available(false);
            if (ptob_stamp_stop() && ref_counter_port_stop()) {
                running = false;
                stop_poll();
                if (!fault) ptob_rx_port_state(PTOB_STOPPED);
                return;
            }
            fault = true;
        }
    } else
        follow_or_discover(esp_timer_get_time());
    const uint32_t interval_ms = ptob_bootstrap_busy() ? 15 : 100;
    if (ble_npl_callout_reset(&poll, ble_npl_time_ms_to_ticks32(interval_ms)) != BLE_NPL_OK)
        ptob_rx_port_state(PTOB_FAULT);
}

static void discover(const struct ble_gap_ext_disc_desc *d)
{
    const int64_t now = esp_timer_get_time();
    if (!scan_owned || d->data_status != BLE_HCI_ADV_DATA_STATUS_COMPLETE || !(d->props & 1) ||
        d->length_data > 190 || d->addr.type > BLE_ADDR_RANDOM)
        return;
    PtobLocator seen;
    if (d->sid == 13) {
        if (route == PTOB_DIRECT ||
            !ptob_relay_locator(&ptob_rx_trust, ptob_client_id(), d->data, d->length_data, &seen) ||
            seen.depth > max_depth)
            return;
        seen.address_type = d->addr.type;
        memcpy(seen.address, d->addr.val, 6);
    } else if (route == PTOB_RELAY_ONLY || d->addr.type != BLE_ADDR_RANDOM ||
               !ptob_locator(&ptob_rx_trust, d->data, d->length_data, d->addr.val, &seen)) {
        return;
    }
    if (now < retry_at || (seen.parent == blocked_peer && now < blocked_until)) return;
    const int score = (d->rssi > 0 ? -100 : d->rssi) - 8 * seen.depth;
    if (!candidate.root) choose_at = now + (route == PTOB_DIRECT ? 0 : 400000);
    if (!candidate.root || score > candidate_score) {
        candidate = seen;
        candidate_score = score;
    }
}

static int gap_event(struct ble_gap_event *e, void *arg)
{
    if (arg && (uintptr_t)arg != sync_token) return 0;
    if (!running) return 0;
    switch (e->type) {
    case BLE_GAP_EVENT_EXT_DISC:
        if (!admitted && !ptob_bootstrap_busy() && !lost && !stop_requested && !fault)
            discover(&e->ext_disc);
        break;
    case BLE_GAP_EVENT_DISC_COMPLETE:
        // A delayed completion for our previous scan may arrive after restart.
        if (!ble_gap_disc_active()) scan_owned = false;
        break;
    case BLE_GAP_EVENT_PERIODIC_SYNC:
        if (!pending) break;
        pending = false;
        if (e->periodic_sync.status) {
            lost = true;
            break;
        }
        sync_handle = e->periodic_sync.sync_handle;
        if (terminate_requested || stop_requested || fault || e->periodic_sync.sid != PTOB_GM_SID ||
            e->periodic_sync.per_adv_ival != 50 || e->periodic_sync.adv_phy != BLE_HCI_LE_PHY_1M ||
            e->periodic_sync.adv_addr.type != gm.address_type ||
            memcmp(gm.address, e->periodic_sync.adv_addr.val, 6) || !stop_scan()) {
            lost = true;
            break;
        }
        ptob_stamp_flush();
        acquire_until = esp_timer_get_time() + ACQUIRE_US;
        ptob_rx_port_state(PTOB_ACQUIRING);
        break;
    case BLE_GAP_EVENT_PERIODIC_SYNC_LOST:
        if (e->periodic_sync_lost.sync_handle == sync_handle) {
            sync_handle = NO_SYNC;
            lost = true;
            ptob_rx_port_state(PTOB_TIME_LOST);
        }
        break;
    case BLE_GAP_EVENT_PERIODIC_REPORT: {
        uint64_t now;
        PtobCapture capture;
        if (stop_requested || fault || lost || e->periodic_report.sync_handle != sync_handle ||
            e->periodic_report.data_status != BLE_HCI_PERIODIC_DATA_STATUS_COMPLETE ||
            e->periodic_report.data_length != PTOB_GR3_BYTES || !ref_counter_port_now(&now))
            break;
        if (ptob_stamp_match(e->periodic_report.data, now, &capture))
            ptob_rx_port_capture(&gm, capture, e->periodic_report.data);
        break;
    }
    default:
        break;
    }
    return 0;
}

bool ptob_port_init(const PtobRxConfig *config)
{
    route = config->route;
    max_depth = config->max_depth ? config->max_depth : 2;
    scan_window = config->scan_percent ? (160u * config->scan_percent + 99) / 100 : 80;
    if (scan_window < 4) scan_window = 4;
    if (!ptob_bootstrap_register()) return false;
    poll_initialized = ble_npl_callout_init(&poll, nimble_port_get_dflt_eventq(), service, NULL) == 0;
    return poll_initialized;
}

bool ptob_port_prepare_resume(void)
{
    if (!stop_requested || fault || running || poll_initialized || pending || sync_handle != NO_SYNC ||
        scan_owned || ptob_bootstrap_busy() || xPortGetCoreID() != 0)
        return false;
    if (ble_npl_callout_init(&poll, nimble_port_get_dflt_eventq(), service, NULL)) return false;
    poll_initialized = true;
    stop_requested = attempting = lost = false;
    candidate = (PtobLocator){0};
    health = (RefCounterHealth){0};
    drain_until = 0;
    return true;
}

void ptob_port_start(void)
{
    if (running) return;
    running = true; // Service must also unwind partial startup.
    if (ble_hs_util_ensure_addr(0) || ble_hs_id_infer_auto(0, &own_addr) || !ref_counter_port_begin() ||
        !ptob_stamp_install(PTOB_TIER == 0 ? 20 : 12)) {
        fault = true;
    } else
        ptob_rx_counter_available(true);
    service(NULL);
}

void ptob_port_stop(void)
{
    stop_requested = true;
    if (running)
        service(NULL);
    else {
        stop_poll();
        ptob_rx_port_state(PTOB_STOPPED);
    }
}

void ptob_port_reset(void)
{
    // A host reset has invalidated its handles. Retire the adapter on CPU0.
    scan_owned = pending = false;
    sync_handle = NO_SYNC;
    ptob_bootstrap_reset();
    fault = true;
    ptob_rx_port_state(PTOB_FAULT);
}
