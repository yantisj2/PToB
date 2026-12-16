// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include "events.hpp"
#include <cstddef>
#ifdef PTOB_HV4_PRIMARY
#include "ptob_gps_shadow_clock.hpp"
extern "C" {
#include "../../t096/protocol/gm7_owner.h"
}
#endif
struct r2_group_config;
namespace hv4::gm {
// Lower wins. Prefer native GNSS clocks (128) over estimated TX, then M-HAT (254).
inline constexpr uint8_t PrimaryPriority = 192;
#ifdef PTOB_HV4_PRIMARY
extern gm7_owner owner;
extern gm7_preparation preparation;
extern uint32_t publications, joins, failure;
void model(const ptob_gps::Affine<20000000>::Model&,uint64_t tick,int64_t utc);
bool project(uint64_t tick,int64_t& utc);
#endif
struct Status {
    uint64_t leader, boot, expires;
    uint32_t dwell, accepted;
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
