// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Exercise the actual host owner with deterministic async completions.
// The scanner, controller, clock and admissions below are fakes.
#include "rx_port.h"
#include "fixture_mac.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define CONFIG_BT_NIMBLE_MAX_PERIODIC_SYNCS 1
enum {
    BLE_HS_EALREADY = 10,
    BLE_HS_ENOTCONN = 11,
    BLE_ADDR_RANDOM = 1,
    BLE_NPL_OK = 0,
    BLE_GAP_EVENT_EXT_DISC,
    BLE_GAP_EVENT_DISC_COMPLETE,
    BLE_GAP_EVENT_PERIODIC_SYNC,
    BLE_GAP_EVENT_PERIODIC_SYNC_LOST,
    BLE_GAP_EVENT_PERIODIC_REPORT,
    BLE_HCI_LE_PHY_1M = 1,
    BLE_HCI_ADV_DATA_STATUS_COMPLETE = 0,
    BLE_HCI_PERIODIC_DATA_STATUS_COMPLETE = 0
};
typedef struct {
    uint8_t type, val[6];
} ble_addr_t;
struct ble_gap_ext_disc_desc {
    unsigned sid, props, length_data, data_status;
    int rssi;
    ble_addr_t addr;
    uint8_t *data;
};
struct ble_gap_event {
    int type;
    struct ble_gap_ext_disc_desc ext_disc;
    struct {
        unsigned status, sync_handle, sid, per_adv_ival, adv_phy;
        ble_addr_t adv_addr;
    } periodic_sync;
    struct {
        unsigned sync_handle;
    } periodic_sync_lost;
    struct {
        unsigned sync_handle, data_length, data_status;
        uint8_t *data;
    } periodic_report;
};
struct ble_gap_periodic_sync_params {
    int sync_timeout;
};
struct ble_gap_ext_disc_params {
    unsigned itvl, window, passive;
};
struct ble_npl_event {
    int unused;
};
struct ble_npl_callout {
    int unused;
};
static int64_t uptime = 1000000;
static bool scanner, request, ready, valid, counter, hook;
static unsigned cancels, terminations, requests;
static PtobRxState state;
static void *token;
static int64_t esp_timer_get_time(void)
{
    return uptime;
}
static unsigned esp_random(void)
{
    return 0;
}
static int ble_gap_disc_active(void)
{
    return scanner;
}
static int ble_gap_disc_cancel(void)
{
    assert(scanner);
    scanner = false;
    return 0;
}
static int ble_gap_periodic_adv_sync_create_cancel(void)
{
    ++cancels;
    return 0;
}
static int ble_gap_periodic_adv_sync_terminate(unsigned h)
{
    assert(h == 17);
    ++terminations;
    return 0;
}
#define ble_gap_ext_disc(a, b, c, d, e, x, p, f, g, h) (assert((p)->window == 40), scanner = true, 0)
#define ble_gap_periodic_adv_sync_create(a, b, c, d, e) (assert((c)->sync_timeout == 200), token = (e), 0)
#define ble_npl_callout_stop(a) ((void)(a))
#define ble_npl_callout_deinit(a) ((void)(a))
#define ble_npl_callout_init(a, b, c, d) (0)
#define ble_npl_callout_reset(a, b) ((void)(b), 0)
#define ble_npl_time_ms_to_ticks32(a) (a)
#define ble_hs_util_ensure_addr(a) (0)
#define ble_hs_id_infer_auto(a, b) (*(b) = 1, 0)
#define xPortGetCoreID() (0)
#include "rx_nimble.c"

PtobTrust ptob_rx_trust;
void ptob_rx_port_state(PtobRxState s)
{
    state = s;
}
bool ptob_rx_port_fault(void)
{
    return state == PTOB_FAULT;
}
void ptob_rx_counter_available(bool b)
{
    assert(!b || counter);
}
bool ref_counter_port_begin(void)
{
    assert(!counter);
    return counter = true;
}
bool ref_counter_port_stop(void)
{
    assert(!hook);
    counter = false;
    return true;
}
bool ref_counter_port_now(uint64_t *t)
{
    *t = uptime * 20;
    return counter;
}
bool ptob_stamp_install(uint32_t us)
{
    assert(us && counter);
    return hook = true;
}
bool ptob_stamp_stop(void)
{
    hook = false;
    return true;
}
void ptob_stamp_flush(void)
{
}
uint32_t ptob_stamp_drops(void)
{
    return 0;
}
bool ptob_stamp_fault(void)
{
    return false;
}
bool ptob_stamp_match(const uint8_t data[190], uint64_t t, PtobCapture *c)
{
    (void)data;
    (void)t;
    (void)c;
    return false;
}
void ptob_rx_port_capture(const PtobLocator *p, PtobCapture c, const uint8_t b[190])
{
    (void)p;
    (void)c;
    (void)b;
    assert(false);
}
bool ptob_bootstrap_register(void)
{
    return true;
}
bool ptob_bootstrap_start(const PtobTrust *t, const PtobLocator *p, uint64_t now, bool warm)
{
    (void)t;
    assert(!request && now == (uint64_t)uptime && p->depth == 1 && !warm);
    assert(p->mesh == TEST_MESH && p->parent == 2 && p->root == TEST_ROOT);
    ++requests;
    return request = true;
}
bool ptob_bootstrap_busy(void)
{
    return request;
}
bool ptob_bootstrap_stop(void)
{
    request = false;
    return true;
}
void ptob_bootstrap_reset(void)
{
    request = false;
}
bool ptob_link_stuck(uint64_t t)
{
    (void)t;
    return false;
}
bool ptob_relay_pending(void)
{
    return !ready;
}
uint64_t ptob_client_id(void)
{
    return 42;
}
bool ptob_bootstrap_poll(uint64_t now, PtobGmAnchor *a)
{
    if (!request) return false;
    request = false;
    *a = (PtobGmAnchor){.received_us = now, .lease_until_us = now + 360000000};
    return ready;
}
void ptob_rx_port_set_anchor(const PtobGmAnchor *a)
{
    (void)a;
    valid = true;
}
bool ptob_rx_port_refresh_anchor(const PtobGmAnchor *a)
{
    (void)a;
    return false;
}
void ptob_rx_port_clear_anchor(void)
{
    valid = false;
}
bool ptob_rx_port_anchor_live(void)
{
    return valid;
}
bool ptob_rx_port_reacquire(void)
{
    return false;
}
uint64_t ptob_rx_port_last_pair_us(void)
{
    return 0;
}
static void advance(unsigned steps)
{
    while (steps--) {
        uptime += 100000;
        service(NULL);
    }
}

int main(int argc, char **argv)
{
    assert(argc == 2);
    PtobRxConfig cfg = {.route = !strcmp(argv[1], "auto") ? PTOB_AUTO : PTOB_RELAY_ONLY,
                        .scan_percent = 25,
                        .allow_address_change = true};
    ptob_rx_trust.epoch = TEST_EPOCH;
    memcpy(ptob_rx_trust.psk, TEST_KEY, sizeof TEST_KEY);
    assert(ptob_port_init(&cfg));
    ptob_port_start();
    uint8_t report[sizeof RELAY_AD];
    memcpy(report, RELAY_AD, sizeof report);
    struct ble_gap_event ad = {
        .type = BLE_GAP_EVENT_EXT_DISC,
        .ext_disc = {.props = 1, .sid = 13, .data = report, .length_data = sizeof report - 14}};
    gap_event(&ad, NULL); // Missing M1 cannot initiate a request.
    assert(!candidate.root && !requests);
    ad.ext_disc.length_data = sizeof report;
    report[sizeof report - 1] ^= 1;
    gap_event(&ad, NULL);
    assert(!candidate.root && !requests && !valid);
    report[sizeof report - 1] ^= 1;
    ad.ext_disc.data_status = 1;
    gap_event(&ad, NULL);
    assert(!candidate.root);
    ad.ext_disc.data_status = 0;
    gap_event(&ad, NULL);
    assert(candidate.mesh == TEST_MESH && !valid);
    advance(5);
    assert(requests == 1 && !valid && pendings == 1 && scanner);
    advance(110);
    ready = true;
    assert(!valid);
    ad.ext_disc.length_data -= 14;
    gap_event(&ad, NULL); // A previous valid offer cannot supply a missing M1.
    assert(!candidate.root && requests == 1);
    ad.ext_disc.length_data += 14;
    gap_event(&ad, NULL);
    advance(5);
    assert(pending && requests == 2 && valid);
    struct ble_gap_event sync = {
        .type = BLE_GAP_EVENT_PERIODIC_SYNC,
        .periodic_sync = {.sync_handle = 17, .sid = 12, .per_adv_ival = 50, .adv_phy = 1}};
    void *old = token;
    ptob_port_stop();
    assert(cancels == 1 && hook && counter);
    gap_event(&sync, old); // Create succeeded after our cancel.
    advance(1);
    assert(terminations == 1 && state == PTOB_STOPPED && !counter && !hook);
    // Even a valid, freshly observed GM cannot authorize a stronger M1-less offer.
    uptime += 60000000;
    assert(ptob_port_prepare_resume());
    ptob_port_start();
    uint8_t locator[sizeof LOCATOR];
    memcpy(locator, LOCATOR, sizeof locator);
    struct ble_gap_event direct = {
        .type = BLE_GAP_EVENT_EXT_DISC,
        .ext_disc = {.props = 1, .rssi = -90, .addr = {.type = BLE_ADDR_RANDOM},
                     .data = locator, .length_data = sizeof locator}};
    memcpy(direct.ext_disc.addr.val, ADDRESS, sizeof ADDRESS);
    gap_event(&direct, NULL);
    assert(candidate.root == (cfg.route == PTOB_AUTO ? TEST_ROOT : 0));
    ad.ext_disc.rssi = -20;
    ad.ext_disc.length_data -= 14;
    gap_event(&ad, NULL);
    assert(!candidate.depth && candidate.root == (cfg.route == PTOB_AUTO ? TEST_ROOT : 0));
    assert(!admitted && !pending && requests == 2);
    ptob_port_stop();
    for (unsigned i = 0; i < 1000; ++i) {
        assert(ptob_port_prepare_resume());
        ptob_port_start();
        assert(scanner && hook && counter);
        gm = (PtobLocator){.parent = 2, .depth = 1};
        admitted = valid = true;
        assert(start_sync());
        gap_event(&sync, old);
        assert(pending);
        gap_event(&sync, token);
        assert(!pending && !scanner && sync_handle == 17);
        old = token;
        ptob_port_stop();
        assert(!hook && !counter && !scanner && state == PTOB_STOPPED);
    }
    assert(terminations == 1001);
    assert(ptob_port_prepare_resume());
    ptob_port_start();
    assert(start_sync());
    ptob_port_stop();
    advance(20);
    assert(state == PTOB_FAULT && hook && counter && !ptob_port_prepare_resume());
    printf("PASS %s cold boot, M1 required, PENDING, cancellation race, 1000 drains and missing "
           "completion\n",
           argv[1]);
}
