// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Host harness for the actual NimBLE admission callbacks.
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

struct ble_gatt_error { int status; };
struct ble_gatt_access_ctxt { int op; uint8_t *om; };
enum { BLE_GATT_ACCESS_OP_READ_CHR = 1, BLE_ATT_ERR_UNLIKELY = 14, BLE_ATT_ERR_INSUFFICIENT_RES = 17 };
static struct { unsigned depth; } peer;
static uint16_t connection = 7, negotiated;
static uint32_t incarnation = 3;
static unsigned state, direct, relay;
static bool inbox_full;
static uint64_t inbox_us;
static uint8_t inbox[168], marker[5];
static uint16_t ble_att_mtu(uint16_t h) { assert(h == connection); return negotiated; }
#define ble_gattc_disc_chrs_by_uuid(...) (++relay, 0)
#define ble_gattc_read_by_uuid(...) (++direct, 0)
#define OS_MBUF_PKTLEN(om) sizeof inbox
#define os_mbuf_copydata(om, off, len, dst) (memcpy(dst, om, len), 0)
#define os_mbuf_append(om, src, len) (memcpy(om, src, len), 0)
#define esp_timer_get_time() 123
#include "admission_callbacks.h"

int main(void)
{
    void *tag = (void *)(uintptr_t)incarnation;
    struct ble_gatt_error e = {0};
    uint8_t bytes[sizeof inbox] = {0};
    struct ble_gatt_access_ctxt ctx = {BLE_GATT_ACCESS_OP_READ_CHR, bytes};
    for (peer.depth = 0; peer.depth <= 1; ++peer.depth) {
        const uint16_t sizes[] = {170, 171, 218, 219, 225, 226, 247};
        for (unsigned i = 0; i < sizeof sizes / sizeof sizes[0]; ++i) {
            direct = relay = 0;
            negotiated = sizes[i];
            state = MTU;
            mtu_done(connection, &e, negotiated, tag);
            assert(state == (negotiated >= 226 ? LOCATING : CLOSING));
            assert(direct + relay == (unsigned)(negotiated >= 226));
        }
        direct = relay = 0;
        state = MTU;
        negotiated = 225;
        mtu_done(7, &e, 247, tag);
        assert(state == CLOSING);
        state = MTU;
        negotiated = 226;
        mtu_done(7, &e, 225, tag);
        assert(state == CLOSING);
        state = MTU;
        e.status = 5;
        mtu_done(7, &e, 226, tag);
        assert(state == CLOSING);
        state = MTU;
        e.status = 0;
        mtu_done(8, &e, 226, tag);
        mtu_done(7, &e, 226, NULL);
        assert(state == MTU && !direct && !relay);
        mtu_done(7, &e, 226, tag);
        assert(state == LOCATING && relay == peer.depth && direct == 1 - peer.depth);
    }
    state = WAIT_CHALLENGE;
    assert(access_record(8, 0, &ctx, NULL) == BLE_ATT_ERR_UNLIKELY);
    negotiated = 225;
    assert(access_record(7, 0, &ctx, NULL) == BLE_ATT_ERR_UNLIKELY);
    negotiated = 226;
    assert(!access_record(7, 0, &ctx, NULL));
    ctx.op = 2;
    negotiated = 225;
    assert(access_record(7, 0, &ctx, NULL) == BLE_ATT_ERR_UNLIKELY && !inbox_full);
    negotiated = 226;
    assert(!access_record(7, 0, &ctx, NULL) && inbox_full && inbox_us == 123);
}
