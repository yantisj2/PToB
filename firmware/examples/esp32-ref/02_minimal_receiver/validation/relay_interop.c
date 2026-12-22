// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Optional offline interoperability with the public T096 codec, no radio.
#include "relay_wire.h"
#include "receiver_clock.h"
#include "ref_timebase.h"
#define R2_TZ_WIRE 1
#include "rc_dynamic.h"
#include <tinycrypt/hmac.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>

bool ptob_rx_hmac(const uint8_t key[32], const uint8_t *data, size_t len, uint8_t mac[32])
{
    struct tc_hmac_state_struct h;
    return tc_hmac_set_key(&h, key, 32) && tc_hmac_init(&h) && tc_hmac_update(&h, data, len) &&
           tc_hmac_final(mac, 32, &h);
}

// Intercept the real T096 SID 13 setter. Use the current T096/HT1
// flags and service UUID in the same order as the radio host.
#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))
enum {
    BT_DATA_FLAGS = 1,
    BT_DATA_UUID128_ALL = 7,
    BT_DATA_MANUFACTURER_DATA = 255,
    BT_LE_AD_GENERAL = 2,
    BT_LE_AD_NO_BREDR = 4
};
struct bt_data {
    uint8_t type, data_len;
    const uint8_t *data;
};
static const struct {
    uint8_t val[16];
} lt_service_uuid = {{7, 0, 188, 81, 226, 212, 56, 140, 148, 74, 196, 118, 56, 229, 246, 72}};
static struct r2_group_config group = {.psk = {3}, .id = UINT64_C(0x81fedcba98765432), .epoch = 5};
static struct rc7_control offer;
static struct rc7_control capability(void)
{
    return offer;
}
static struct r2_tz advertised_tz;
static int lt_adv = 1;
static uint8_t report[185];
static void check(bool ok, const char *reason)
{
    (void)reason;
    assert(ok);
}
static int bt_le_ext_adv_set_data(int handle, const struct bt_data *data, size_t n, const void *scan,
                                  size_t scan_len)
{
    assert(handle == lt_adv && !scan && !scan_len);
    size_t used = 0;
    for (size_t i = 0; i < n; ++i) {
        assert(used + 2 + data[i].data_len <= sizeof report);
        report[used++] = data[i].data_len + 1;
        report[used++] = data[i].type;
        memcpy(report + used, data[i].data, data[i].data_len);
        used += data[i].data_len;
    }
    assert(used == sizeof report);
    return 0;
}
#include "publisher.inc"

static void route(unsigned depth)
{
    const PtobTrust trust = {.psk = {3}, .epoch = 5};
    struct rc7_path path = {.source_epoch = 7, .depth = depth};
    for (unsigned i = 0; i <= depth; i++)
        path.node[i] = (struct rc7_node){
            .id = 10 + i, .boot = 30 + i, .train = 1 + i, .epoch = 101 + i, .slot = i, .role = i != 0};
    const struct rc7_node parent = path.node[depth];
    struct rc7_control cap = {.type = RC7_CAPABILITY,
                              .sender = parent.id,
                              .sender_boot = parent.boot,
                              .path = path,
                              .next_challenge = 43};
    uint8_t wire[216], request[216];
    offer = cap;
    slot_hint_update();
    PtobLocator relay = {0};
    assert(!ptob_relay_locator(&trust, 10, report, sizeof report, &relay)); // Self in path.
    PtobTrust bad = trust;
    bad.psk[0] ^= 1;
    assert(!ptob_relay_locator(&bad, 99, report, sizeof report, &relay));
    bad = trust;
    ++bad.epoch;
    assert(!ptob_relay_locator(&bad, 99, report, sizeof report, &relay));
    for (size_t i = 0; i < sizeof report; i++) {
        assert(!ptob_relay_locator(&trust, 99, report, i, &relay));
        for (unsigned bit = 0; bit < 8; ++bit) {
            report[i] ^= 1u << bit;
            assert(!ptob_relay_locator(&trust, 99, report, sizeof report, &relay));
            report[i] ^= 1u << bit;
        }
    }
    uint8_t duplicate[sizeof report + 14];
    memcpy(duplicate, report, sizeof report);
    memcpy(duplicate + sizeof report, report + 171, 14);
    assert(!ptob_relay_locator(&trust, 99, duplicate, sizeof duplicate, &relay));
    memset(duplicate + 177, 0, 8);
    assert(!ptob_relay_locator(&trust, 99, duplicate, sizeof report, &relay));
    assert(!relay.mesh && !relay.root && !relay.parent);
    assert(ptob_relay_locator(&trust, 99, report, sizeof report, &relay));
    assert(relay.mesh == group.id);
    assert(relay.parent == parent.id && relay.depth == depth && relay.root == 10);
    assert(!rc7_control_encode_tz(wire, &cap, &group));
    PtobDemand d = {.client = 99, .boot = 35, .nonce = 37, .sequence = 8, .sent_us = 999000};
    // A different mesh with the same key, epoch, peer and path needs its own admission.
    group.id ^= 1;
    slot_hint_update();
    PtobLocator other;
    assert(ptob_relay_locator(&trust, 99, report, sizeof report, &other));
    assert(other.mesh != relay.mesh && !ptob_relay_request(&trust, &other, &d, wire, request));
    group.id ^= 1;
    assert(ptob_relay_request(&trust, &relay, &d, wire, request));
    assert(!ptob_relay_request(&trust, &relay, &d, wire, request)); // challenge reused
    struct rc7_control req;
    assert(!rc7_control_decode_tz(&req, request, sizeof request, &group));
    assert(req.type == RC7_REQUEST && req.challenge == 43 && req.nonce == 37 && req.target == parent.id &&
           req.sender == 99 && req.lease_us == 360000000 && rc7_path_same(&req.path, &path) &&
           !req.operation);
    struct rc7_control answer = {.type = RC7_RESPONSE,
                                 .path = path,
                                 .sender = req.target,
                                 .target = req.sender,
                                 .sender_boot = req.target_boot,
                                 .target_boot = req.sender_boot,
                                 .challenge = req.challenge,
                                 .nonce = req.nonce,
                                 .sequence = req.sequence,
                                 .lease_us = req.lease_us,
                                 .next_challenge = 44};
    PtobGmAnchor anchor = {0};
    assert(!rc7_control_encode_tz(wire, &answer, &group));
    assert(ptob_relay_reply(&trust, &relay, &d, wire, 1000000, &anchor) == RQ_PENDING);
    assert(!anchor.boot && !anchor.lease_until_us);
    answer.ready = true;
    answer.publication_floor = 100;
    answer.root_lo_ns = 999000000;
    answer.root_hi_ns = 1000000000;
    answer.source_expires_ns = 2000000000;
    assert(!rc7_control_encode_tz(wire, &answer, &group));
    assert(ptob_relay_reply(&trust, &relay, &d, wire, 2999000, &anchor) == RQ_INVALID);
    for (unsigned j = 0; j < sizeof wire; ++j) {
        wire[j] ^= 1;
        assert(ptob_relay_reply(&trust, &relay, &d, wire, 1000000, &anchor) == RQ_INVALID);
        wire[j] ^= 1;
    }
    assert(ptob_relay_reply(&trust, &other, &d, wire, 1000000, &anchor) == RQ_INVALID);
    assert(ptob_relay_reply(&trust, &relay, &d, wire, 1000000, &anchor) == RQ_READY);
    PtobAdmission admission = {.root = relay.root,
                               .boot = anchor.boot,
                               .utc_ns = anchor.utc_ns,
                               .at_us = anchor.received_us,
                               .session_until_us = anchor.lease_until_us,
                               .epoch = anchor.epoch,
                               .train = anchor.train,
                               .uncertainty_us = anchor.uncertainty_us,
                               .floor = anchor.publication_floor,
                               .depth = relay.depth};
    PtobReceiverClock rx;
    ptob_clock_begin(&rx, PTOB_RX_REFINED, &admission);
    for (unsigned i = 0; i < 165; ++i) {
        const uint64_t us = 1000000u + 62500u * i, ns = us * 1000;
        struct rc7_packet p = {.origin = {.root = 10,
                                          .boot = 30,
                                          .epoch = 7,
                                          .issued = ns - 100000000,
                                          .expires = ns + 1000000000,
                                          .utc_offset = INT64_C(1794000000000000000)},
                               .sender = parent.id,
                               .boot = parent.boot,
                               .depth = depth,
                               .slot = parent.slot,
                               .train = parent.train,
                               .epoch = parent.epoch,
                               .publication = 101 + i,
                               .count = i != 0 && i != 164};
        if (p.count)
            p.correction[0] = (struct rc5_correction){.publication = 100 + i,
                                                      .event = i - 1,
                                                      .channel = 22,
                                                      .generation = 1,
                                                      .age_us = i == 160 || i == 161 ? 260000 : 100000,
                                                      .tx_ns = ns - 62500000,
                                                      .bound = UINT32_MAX};
        assert(!rc7_origin_sign(p.proof, &p.origin, &group));
        assert(!rc7_encode(wire, &p, &path, &group));
        PtobFrame f;
        if (i == 5) {
            for (unsigned j = 0; j < 190; ++j) {
                wire[j] ^= 1;
                assert(!ptob_rc7_read(&trust, &relay, wire, 190, &f));
                wire[j] ^= 1;
            }
        }
        assert(!ptob_rc7_read(&trust, &other, wire, 190, &f));
        assert(ptob_rc7_read(&trust, &relay, wire, 190, &f));
        const PtobCapture capture = {us * REF_TICKS_PER_US, i, 22};
        const uint64_t now = us + 2000, tick = now * REF_TICKS_PER_US;
        assert(ptob_clock_packet(&rx, &f, capture, tick, now));
        assert(!ptob_clock_packet(&rx, &f, capture, tick, now));
        if (i < 164) assert(rx.pairs == i - (i >= 161));
        if (i >= 150 && i <= 160) assert(rx.tracking.settled && rx.tracking.until > now);
        if (i == 161) assert(!ptob_tracking_current(&rx.tracking, now));
        if (i == 162) assert(!rx.tracking.settled);
        if (i == 160) {
            assert(rx.tracking.until - now == 50500);
            const uint64_t deadline = rx.tracking.until;
            admission.at_us = now;
            admission.utc_ns = now * 1000;
            ptob_clock_refresh(&rx, &admission);
            assert(rx.tracking.until == deadline);
        }
    }
    assert(!rx.permission_us && !rx.tracking.settled);
    printf("PASS RC%u T096 M1 cold discovery, scoped demand, PENDING, READY, tampering, rollover, age and "
           "withdrawal\n",
           depth);
}

int main(void)
{
    route(1);
    route(2);
}
