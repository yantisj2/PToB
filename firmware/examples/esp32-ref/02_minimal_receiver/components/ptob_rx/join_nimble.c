// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "join_nimble.h"
#include "relay_wire.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "host/ble_att.h"
#include "host/ble_gap.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "os/os_mbuf.h"
#include <string.h>

// GM reciprocal discovery and ESP relay admission require the same ATT floor.
enum { ADMISSION_MTU = 226 };
enum { NO_LINK = UINT16_MAX, JOIN_TIMEOUT_US = 5000000 };
typedef enum {
    IDLE,
    CONNECTING,
    MTU,
    LOCATING,
    SEND_REQUEST,
    WAIT_CHALLENGE,
    SEND_PROOF,
    WAIT_ACCEPT,
    READ_CAP,
    WRITING,
    READ_RESPONSE,
    READING,
    CLOSING
} JoinState;
static const ble_uuid128_t service_id = BLE_UUID128_INIT(0x5c, 0xd4, 0x4e, 0x7d, 0x8a, 0x18, 0x4b, 0x97,
                                                         0x75, 0x47, 0xef, 0xa6, 0x00, 0x04, 0x0d, 0x85);
static const ble_uuid128_t data_id = BLE_UUID128_INIT(0x5c, 0xd4, 0x4e, 0x7d, 0x8a, 0x18, 0x4b, 0x97, 0x75,
                                                      0x47, 0xef, 0xa6, 0x01, 0x04, 0x0d, 0x85);
static const ble_uuid128_t relay_data = BLE_UUID128_INIT(0x07, 0x00, 0xbd, 0x51, 0xe2, 0xd4, 0x38, 0x8c,
                                                         0x94, 0x4a, 0xc4, 0x76, 0x38, 0xe5, 0xf6, 0x48);
static const uint8_t marker[] = {'R', '2', 'G', '1', 1};
static JoinState state;
static uint16_t connection = NO_LINK, value_handle;
static uint64_t client_id, client_boot, connect_until_us, deadline_us, inbox_us;
static bool connecting, closing, inbox_full, anchor_ready;
static uint8_t inbox[PTOB_JOIN_BYTES];
static PtobJoin exchange;
static PtobLocator peer;
static PtobGmAnchor accepted;
static const PtobTrust *group;
static uint32_t incarnation, sequence;
static uint64_t read_at, closing_at, lease_cap;
static PtobDemand demand;
static bool pending, reading_reply;
static uint8_t relay_record[PTOB_RQ_BYTES];
static struct {
    uint64_t mesh, parent, boot, high;
} challenges[8];

uint64_t ptob_client_id(void)
{
    return client_id;
}
bool ptob_relay_pending(void)
{
    return pending;
}
bool ptob_link_stuck(uint64_t now)
{
    return state == CLOSING && closing_at && now >= closing_at + 2000000;
}
static bool owned(uint16_t h, void *arg)
{
    return h == connection && (uintptr_t)arg == incarnation;
}

static int relay_found(uint16_t h, const struct ble_gatt_error *e, const struct ble_gatt_chr *c, void *arg)
{
    if (!owned(h, arg) || state != LOCATING) return 1;
    if (e->status || !c || !c->val_handle || (c->properties & 10) != 10 ||
        ble_uuid_cmp(&c->uuid.u, &relay_data.u))
        state = CLOSING;
    else {
        value_handle = c->val_handle;
        state = READ_CAP;
    }
    return 1;
}

static int relay_written(uint16_t h, const struct ble_gatt_error *e, struct ble_gatt_attr *a, void *arg)
{
    (void)a;
    if (!owned(h, arg) || state != WRITING) return 0;
    state = e->status ? CLOSING : READ_RESPONSE;
    read_at = esp_timer_get_time() + 50000;
    return 0;
}

static int relay_read(uint16_t h, const struct ble_gatt_error *e, struct ble_gatt_attr *a, void *arg)
{
    if (!owned(h, arg) || state != READING) return 0;
    if (e->status || !a || !a->om || a->handle != value_handle ||
        OS_MBUF_PKTLEN(a->om) != sizeof relay_record ||
        os_mbuf_copydata(a->om, 0, sizeof relay_record, relay_record))
        state = CLOSING;
    else {
        inbox_full = true;
        inbox_us = esp_timer_get_time();
    }
    return 0;
}

static void relay_poll(uint64_t now)
{
    void *arg = (void *)(uintptr_t)incarnation;
    if (state == READING && inbox_full) {
        inbox_full = false;
        if (reading_reply) {
            // An asynchronous server can still expose its original capability.
            if (relay_record[7] == 1 && ptob_get_le(relay_record + 72, 8) == demand.challenge) {
                read_at = now + 50000;
                state = READ_RESPONSE;
                return;
            }
            const PtobReply result =
                ptob_relay_reply(group, &peer, &demand, relay_record, inbox_us, &accepted);
            anchor_ready = result == RQ_READY;
            pending = result == RQ_PENDING;
            state = CLOSING;
            return;
        }
        unsigned slot = 0;
        for (unsigned i = 0; i < 8; ++i) {
            if (challenges[i].mesh == peer.mesh && challenges[i].parent == peer.parent) {
                slot = i;
                break;
            }
            if (!challenges[i].parent) slot = i;
        }
        if (sequence == UINT32_MAX) {
            state = CLOSING;
            return;
        }
        demand = (PtobDemand){.client = client_id,
                              .boot = client_boot,
                              .nonce = exchange.nonce,
                              .sequence = ++sequence,
                              .sent_us = now};
        if (challenges[slot].mesh == peer.mesh && challenges[slot].parent == peer.parent &&
            challenges[slot].boot == peer.parent_boot)
            demand.challenge = challenges[slot].high;
        uint8_t request[PTOB_RQ_BYTES];
        if (!ptob_relay_request(group, &peer, &demand, relay_record, request)) {
            state = CLOSING;
            return;
        }
        challenges[slot].mesh = peer.mesh;
        challenges[slot].parent = peer.parent;
        challenges[slot].boot = peer.parent_boot;
        challenges[slot].high = demand.challenge;
        state = WRITING;
        if (ble_gattc_write_flat(connection, value_handle, request, sizeof request, relay_written, arg))
            state = CLOSING;
    } else if (state == READ_CAP || (state == READ_RESPONSE && now >= read_at)) {
        reading_reply = state == READ_RESPONSE;
        state = READING;
        if (ble_gattc_read(connection, value_handle, relay_read, arg)) state = CLOSING;
    }
}

static int access_record(uint16_t handle, uint16_t attr, struct ble_gatt_access_ctxt *ctx, void *arg)
{
    (void)attr;
    (void)arg;
    if (handle == NO_LINK || handle != connection || state == CLOSING ||
        ble_att_mtu(handle) < ADMISSION_MTU)
        return BLE_ATT_ERR_UNLIKELY;
    if (ctx->op == BLE_GATT_ACCESS_OP_READ_CHR)
        return os_mbuf_append(ctx->om, marker, sizeof marker) ? BLE_ATT_ERR_INSUFFICIENT_RES : 0;
    if ((state != WAIT_CHALLENGE && state != WAIT_ACCEPT) || inbox_full ||
        OS_MBUF_PKTLEN(ctx->om) != sizeof inbox || os_mbuf_copydata(ctx->om, 0, sizeof inbox, inbox))
        return BLE_ATT_ERR_UNLIKELY;
    // Measure arrival here. The host poll authenticates the record later,
    // and its scheduling delay must not shift the arrival time.
    inbox_us = (uint64_t)esp_timer_get_time();
    inbox_full = true;
    return 0;
}

static const struct ble_gatt_chr_def characteristics[] = {
    {.uuid = &data_id.u,
     .access_cb = access_record,
     .flags = BLE_GATT_CHR_F_READ | BLE_GATT_CHR_F_WRITE_NO_RSP},
    {0},
};
static const struct ble_gatt_svc_def services[] = {
    {.type = BLE_GATT_SVC_TYPE_PRIMARY, .uuid = &service_id.u, .characteristics = characteristics},
    {0},
};

bool ptob_bootstrap_register(void)
{
    uint8_t factory[6];
    if (esp_efuse_mac_get_default(factory) != ESP_OK) return false;
    for (unsigned i = 0; i < sizeof factory; ++i)
        client_id = (client_id << 8) | factory[i];
    return client_id && !ble_gatts_count_cfg(services) && !ble_gatts_add_svcs(services);
}

static int located(uint16_t handle, const struct ble_gatt_error *error, struct ble_gatt_attr *attr,
                   void *arg)
{
    if (!owned(handle, arg) || state != LOCATING) return 1;
    uint8_t received[sizeof marker];
    if (!error->status && attr && attr->handle && attr->om && OS_MBUF_PKTLEN(attr->om) == sizeof marker &&
        !os_mbuf_copydata(attr->om, 0, sizeof received, received) &&
        !memcmp(received, marker, sizeof marker)) {
        value_handle = attr->handle;
        state = SEND_REQUEST;
        return 1;
    }
    if (error->status) state = CLOSING;
    return 0;
}

static int mtu_done(uint16_t handle, const struct ble_gatt_error *error, uint16_t mtu, void *arg)
{
    if (!owned(handle, arg) || state != MTU) return 0;
    if (!error || error->status || mtu < ADMISSION_MTU ||
        ble_att_mtu(handle) < ADMISSION_MTU) {
        state = CLOSING;
        return 0;
    }
    state = LOCATING;
    if (peer.depth) {
        if (ble_gattc_disc_chrs_by_uuid(handle, 1, UINT16_MAX, &relay_data.u, relay_found, arg))
            state = CLOSING;
    } else if (ble_gattc_read_by_uuid(handle, 1, UINT16_MAX, &data_id.u, located, arg))
        state = CLOSING;
    return 0;
}

static int link_event(struct ble_gap_event *event, void *arg)
{
    if ((uintptr_t)arg != incarnation) return 0;
    if (event->type == BLE_GAP_EVENT_CONNECT && connecting) {
        connecting = closing = false;
        if (event->connect.status)
            state = IDLE;
        else {
            connection = event->connect.conn_handle;
            const uint64_t now = esp_timer_get_time();
            struct ble_gap_conn_desc desc;
            if (now >= connect_until_us || ble_gap_conn_find(connection, &desc) ||
                desc.role != BLE_GAP_ROLE_MASTER || desc.peer_id_addr.type != peer.address_type ||
                memcmp(desc.peer_id_addr.val, peer.address, 6))
                state = CLOSING;
            if (state == CONNECTING) {
                if (peer.depth) {
                    deadline_us = now + 2000000;
                    if (lease_cap && deadline_us > lease_cap) deadline_us = lease_cap;
                }
                state = MTU;
                const int rc = ble_gattc_exchange_mtu(connection, mtu_done, arg);
                if (rc == BLE_HS_EALREADY) {
                    const struct ble_gatt_error ok = {0};
                    mtu_done(connection, &ok, ble_att_mtu(connection), arg);
                } else if (rc)
                    state = CLOSING;
            }
        }
    } else if (event->type == BLE_GAP_EVENT_DISCONNECT &&
               event->disconnect.conn.conn_handle == connection) {
        connection = NO_LINK;
        state = IDLE;
        closing = inbox_full = false;
    }
    return 0;
}

bool ptob_bootstrap_start(const PtobTrust *trust, const PtobLocator *gm, uint64_t now_us, bool tracking)
{
    uint8_t address[6];
    if (state != IDLE || gm->root == client_id || incarnation == UINT32_MAX) return false;
    ++incarnation;
    closing_at = 0;
    pending = false;
    if (!tracking &&
        (!ptob_join_address(trust, gm->mesh, client_id, address) || ble_hs_id_set_rnd(address)))
        return false;
    // The Bluetooth controller has started and supplies hardware RNG entropy.
    if (!client_boot) esp_fill_random(&client_boot, sizeof client_boot);
    exchange = (PtobJoin){.client = client_id, .boot = client_boot};
    esp_fill_random(&exchange.nonce, sizeof exchange.nonce);
    if (!client_boot || !exchange.nonce) return false;
    group = trust;
    peer = *gm;
    lease_cap = tracking && gm->depth ? accepted.lease_until_us : 0;
    connect_until_us = now_us + (tracking ? (gm->depth ? 12000000 : 1500000) : 4000000);
    if (lease_cap && connect_until_us > lease_cap) connect_until_us = lease_cap;
    deadline_us = now_us + JOIN_TIMEOUT_US;
    if (gm->depth) deadline_us = connect_until_us;
    inbox_full = anchor_ready = false;
    ble_addr_t target = {.type = gm->address_type};
    memcpy(target.val, gm->address, sizeof target.val);
    // A refresh uses the existing mesh address and leaves gaps for periodic RX.
    const bool warm = tracking && gm->depth;
    const struct ble_gap_conn_params params = {.scan_itvl = warm ? 67 : 32,
                                               .scan_window = tracking ? 8 : 32,
                                               .itvl_min = warm ? 20 : 6,
                                               .itvl_max = warm ? 20 : 6,
                                               .supervision_timeout = warm ? 10 : 50};
    state = CONNECTING;
    connecting = true;
    // Keep one deadline owner. The SDK's own timer also sends a cancel and
    // can race with our teardown. Completion still belongs to link_event.
    if (!ble_gap_connect(BLE_OWN_ADDR_RANDOM, &target, BLE_HS_FOREVER, &params, link_event,
                         (void *)(uintptr_t)incarnation))
        return true;
    connecting = false;
    state = IDLE;
    return false;
}

bool ptob_bootstrap_busy(void)
{
    return state != IDLE;
}

static void close_link(void)
{
    state = CLOSING;
    if (!closing_at) closing_at = esp_timer_get_time();
    if (closing) return;
    if (connecting)
        closing = !ble_gap_conn_cancel();
    else if (connection != NO_LINK)
        closing = !ble_gap_terminate(connection, BLE_ERR_REM_USER_CONN_TERM);
    else
        state = IDLE;
}

bool ptob_bootstrap_stop(void)
{
    anchor_ready = false;
    if (state != IDLE) close_link();
    return state == IDLE;
}

void ptob_bootstrap_reset(void)
{
    state = IDLE;
    connection = NO_LINK;
    connecting = closing = inbox_full = anchor_ready = false;
}

bool ptob_bootstrap_poll(uint64_t now_us, PtobGmAnchor *anchor)
{
    if (state == IDLE) {
        if (!anchor_ready) return false;
        anchor_ready = false;
        *anchor = accepted;
        return now_us < anchor->bootstrap_until_us &&
               (!peer.depth || (now_us < anchor->lease_until_us && (!lease_cap || now_us < lease_cap)));
    }
    if (state == CLOSING || now_us >= deadline_us || (state == CONNECTING && now_us >= connect_until_us)) {
        close_link();
        return false;
    }
    if (peer.depth) {
        relay_poll(now_us);
        if (state == CLOSING) close_link();
        return false;
    }
    if (inbox_full) {
        inbox_full = false;
        if (state == WAIT_CHALLENGE && ptob_join_challenge(group, &peer, &exchange, inbox))
            state = SEND_PROOF;
        else if (state == WAIT_ACCEPT &&
                 ptob_join_accept(group, &peer, &exchange, inbox, inbox_us, &accepted)) {
            anchor_ready = true;
            close_link();
        }
    }
    if (state == SEND_REQUEST || state == SEND_PROOF) {
        uint8_t wire[PTOB_JOIN_BYTES];
        const JoinState next = state == SEND_REQUEST ? WAIT_CHALLENGE : WAIT_ACCEPT;
        if (!ptob_join_send(group, &peer, &exchange, now_us, wire))
            close_link();
        else {
            state = next;
            if (ble_gattc_write_no_rsp_flat(connection, value_handle, wire, sizeof wire)) close_link();
        }
    }
    return false;
}
