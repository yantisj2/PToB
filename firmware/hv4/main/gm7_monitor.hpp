// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include "events.hpp"
#include "central.hpp"
#include <cstddef>
#ifdef PTOB_HV4_PRIMARY
#include "ptob_gps_shadow_clock.hpp"
#include "tx_phase.hpp"
extern "C" {
#include "../../t096/protocol/gm7_owner.h"
}
#endif
struct r2_group_config;
namespace hv4::gm {
// Lower wins. Prefer native GNSS clocks (128) over estimated TX, then M-HAT (254).
inline constexpr uint8_t PrimaryPriority = 192;
#ifdef PTOB_HV4_PRIMARY
inline int encode_control(uint8_t *ad, size_t capacity, gm7_packet& packet, const r2_group_config& group) {
#ifdef R2_TZ_WIRE
    auto& c = packet.body.control;
    c.tz = {2, hv4::central_minutes(c.sent_utc_us)};
    if (!r2_tz_valid(c.tz)) c.tz = r2_tz_unknown();
#endif
    return gm7_ad_encode(ad, capacity, &packet, &group);
}
extern gm7_owner owner;
extern gm7_preparation preparation;
extern uint32_t publications, joins, failure;
void model(const ptob_gps::Affine<20000000>::Model&,uint64_t tick,int64_t utc);
bool project(uint64_t tick,int64_t& utc);
// Read-only observations of published follow-ups, never RF captures.
struct TxObservation {
    uint64_t programmed, wire, pps;
    int64_t utc, pps_second;
    uint32_t sequence, train, publication, cookie, event, channel, generation, width;
    int32_t projection[4], adjustment;
    unsigned samples;
};
void observe_tx(TxObservation& row);
TxObservation tx_observation(uint32_t sequence); // zero requests newest

#endif
struct Status {
    uint64_t leader, boot, expires;
    uint32_t dwell, accepted;
    uint64_t nominee=0;
    uint32_t preference_s=0, status_age_ms=0;
    uint8_t priority=0, flags=0;
    int16_t zone_minutes=INT16_MIN;
    uint32_t required=60, role_seconds=0, pps_seconds=0;
    uint16_t blockers;
    bool observing, eligible, failed;
    bool serving=false, armed=false, fallback=false;
    uint32_t sent=0, clients=0, reason=0;
    bool enabled = true, changing = false;
    uint32_t queued = 0, errors = 0;
};
bool init(const r2_group_config &, uint64_t id, uint64_t boot);
void sample(uint64_t now, uint64_t utc, uint64_t pps_age, uint64_t rmc_age, uint32_t generation, Evidence = {});
void receive(const uint8_t *ad, size_t length, const uint8_t *address, uint64_t callback);
void poll();
void suspend();
size_t cold_status(uint8_t *ad, size_t capacity, uint64_t root, uint64_t boot);
Status status();
}
