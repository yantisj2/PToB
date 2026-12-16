// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// BLE host worker only. Sets 0 and 1 belong to the RC7 relay. This set
// carries one management event per request and never supplies a timing edge.
static_assert(BLE_ADV_INSTANCES >= 3);
constexpr uint8_t GmSet = 2;
bool gm_configured = false;
uint64_t gm_next = 0, gm_limit = 0;

#ifdef PTOB_HV4_PRIMARY
void gatt_poll(uint64_t);
#include "gm7_primary.inc"
#include "gm7_handover.inc"
#endif
void gm_air_stop() {
#ifdef PTOB_HV4_PRIMARY
    primary::retire();
#else
    hv4::gm::suspend();
#endif
    gm_next = gm_limit = 0;
    if (!gm_configured) return;
    if (ble_gap_ext_adv_active(GmSet)) {
        const int rc = ble_gap_ext_adv_stop(GmSet);
        if (rc && rc != BLE_HS_EALREADY) return;
    }
    if (ble_gap_ext_adv_active(GmSet)) return;
    const int rc = ble_gap_ext_adv_remove(GmSet);
    if (!rc || rc == BLE_HS_ENOENT || rc == BLE_HS_EALREADY) gm_configured = false;
}

#ifndef PTOB_HV4_PRIMARY
W12_STACK_FRAME void gm_air_poll(uint64_t now) {
    if (gm_configured && ble_gap_ext_adv_active(GmSet)) {
        if (now >= gm_limit) {
            inc(gm_errors);
            gm_air_stop();
            if (gm_configured) fault = true;
        }
        return;
    }
    if (now < gm_next || !timely() || !current_parent_time(now) ||
        peer.handle != None || peer.connecting || sync_pending) return;
    gm_next = now + 250000;
    uint8_t wire[GM7_TZ_MAX_AD_BYTES];
    const size_t n = hv4::gm::cold_status(wire, sizeof wire, anchor.root, anchor.boot);
    if (!n) return;
    gm_next = now + 2017000;
    if (!gm_configured) {
        ble_gap_ext_adv_params a{};
        a.own_addr_type = BLE_OWN_ADDR_RANDOM;
        a.itvl_min = a.itvl_max = 64;
        // T096 scans channel 37 and arms management capture only for 2M AUX.
        a.channel_map = 1;
        a.primary_phy = BLE_HCI_LE_PHY_1M;
        a.secondary_phy = BLE_HCI_LE_PHY_2M;
        a.sid = 14;
        int8_t power = 127;
        if (ble_gap_ext_adv_configure(GmSet, &a, &power, nullptr, nullptr)) {
            inc(gm_errors);
            return;
        }
        gm_configured = true;
        if (ble_gap_ext_adv_set_addr(GmSet, &own_address)) {
            inc(gm_errors);
            gm_air_stop();
            if (gm_configured) fault = true;
            return;
        }
    }
    auto *mb = ble_hs_mbuf_from_flat(wire, n);
    if (!mb || ble_gap_ext_adv_set_data(GmSet, mb)) {
        inc(gm_errors);
        return;
    }
    if (!timely() || !current_parent_time(micros()) || micros() - now > 50000) return;
    gm_limit = now + 250000;
    if (ble_gap_ext_adv_start(GmSet, 15, 1)) inc(gm_errors);
    else inc(gm_queued);
}
#endif
