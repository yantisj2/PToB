// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "gm7_monitor.hpp"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include <algorithm>
extern "C" {
#include "../../t096/protocol/gm7_owner.h"
}

namespace hv4::gm {
// Only the BLE worker runs the owner. Never hold the snapshot lock during MAC work.
#ifdef PTOB_HV4_PRIMARY
gm7_owner owner;
gm7_preparation preparation;
uint32_t publications, joins, failure;
struct Mapping {
    ptob_gps::Affine<20000000>::Model fit;
    int64_t offset;
};
static Mapping staged, pending_map, current;
static TxObservation observations[16];
static uint32_t observed;
static portMUX_TYPE observation_lock = portMUX_INITIALIZER_UNLOCKED;

void observe_tx(TxObservation& row) {
    // Same serialized owner and model as project(). Only copy under lock.
    row.pps = current.fit.last_tick;
    row.pps_second = current.offset / 1000000000LL + current.fit.last_number;
    row.generation = current.fit.generation;
    portENTER_CRITICAL(&observation_lock);
    if (observed != UINT32_MAX) {
        row.sequence = ++observed;
        observations[observed % 16] = row;
    }
    portEXIT_CRITICAL(&observation_lock);
}
TxObservation tx_observation(uint32_t sequence) {
    portENTER_CRITICAL(&observation_lock);
    if (!sequence) sequence = observed;
    auto row = observations[sequence % 16];
    portEXIT_CRITICAL(&observation_lock);
    return row.sequence == sequence ? row : TxObservation{};
}
void model(const ptob_gps::Affine<20000000>::Model& fit,uint64_t tick,int64_t utc){
    int64_t relative;
    staged={};
    if(utc>0 && fit.predict(tick,tick,relative)) staged={fit,utc-relative};
}
bool project(uint64_t tick,int64_t& utc){
    int64_t relative;
    if(!current.fit.predict(tick,tick,relative))return false;
    utc=current.offset+relative;
    return utc>0;
}
#else
static gm7_owner owner;
#endif
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static gm7_source pending;
static Status published;
static uint32_t accepted;
static uint64_t resumed_after;
static uint64_t now_us(void * = nullptr) { return esp_timer_get_time(); }

#ifdef PTOB_HV4_PRIMARY
#include "events.inc"
#endif

bool init(const r2_group_config &group, uint64_t id, uint64_t boot) {
    if (gm7_owner_init(&owner, &group, id, boot, true, now_us()))
        return false;
    gm7_owner_clock(&owner, now_us, nullptr);
    return true;
}

void sample(uint64_t now, uint64_t utc, uint64_t pps_age, uint64_t rmc_age, uint32_t generation, [[maybe_unused]] Evidence detail) {
    gm7_source s{};
    if (generation && utc && pps_age < 30000000 && rmc_age < 44000000 && now > pps_age / 20) {
        s.sampled_us = now;
        s.utc_us = utc;
        s.pps_at = now - pps_age / 20;
        s.until_us = now + std::min<uint64_t>(250000, std::min(30000000 - pps_age, 44000000 - rmc_age) / 20);
        s.capture_gen = 1;
        s.source_gen = s.association_gen = generation;
        s.gnss_healthy = s.pps_healthy = s.utc_available = true;
        s.quality = {128, 248, 0xfe, 128, 0xffff};
#ifdef PTOB_HV4_PRIMARY
        s.quality.priority1 = PrimaryPriority;
        s.physical_ready=staged.fit.valid;
        s.until_us=now+std::min(30000000-pps_age,44000000-rmc_age)/20;
#else
        // physical_ready and commissioned UTC stay false. No estimated TX substitution.
#endif
    }
#ifdef PTOB_HV4_PRIMARY
    auto row = capture(detail,now,pps_age,rmc_age,generation);
#endif
    portENTER_CRITICAL(&lock);
    pending = s;
#ifdef PTOB_HV4_PRIMARY
    pending_evidence=row;
    pending_map=staged;
#endif
    portEXIT_CRITICAL(&lock);
}

void receive(const uint8_t *ad, size_t length, const uint8_t *address, uint64_t callback) {
    const auto now = now_us();
    // Management observation only. A host callback is never a physical phase sample.
    if (callback <= now && now - callback <= 250000 &&
        !gm7_owner_receive(&owner, ad, length, address, callback, now) && accepted != UINT32_MAX)
        ++accepted;
}

void poll() {
    portENTER_CRITICAL(&lock);
    const auto source = pending;
#ifdef PTOB_HV4_PRIMARY
    evidence=pending_evidence;
    current=pending_map;
#endif
    portEXIT_CRITICAL(&lock);
    const auto now = now_us();
#ifdef PTOB_HV4_PRIMARY
    const auto& unprepared=preparation;
#else
    static constexpr gm7_preparation unprepared{};
#endif
    gm7_owner_update(&owner, &source, &unprepared, now);
    Status out{};
#ifdef PTOB_HV4_PRIMARY
    trace(now,source);
    out.failed=owner.failed;
    out.serving=gm7_owner_output(&owner,now);
    out.armed=owner.armed;
    out.sent=publications;
    out.clients=joins;
    out.reason=failure;
    if (source.utc_available) out.zone_minutes = hv4::central_minutes(source.utc_us);
    if(out.serving){
        out.nominee=owner.nominee;
        if(owner.quality_better_id && now>=owner.quality_better_since)
            out.preference_s=(now-owner.quality_better_since)/1000000;
        out.leader=owner.identity;
        out.boot=owner.boot;
        for(const auto& peer:owner.peer){
            if(!peer.used || peer.identity!=owner.nominee || peer.boot!=owner.nominee_boot) continue;
            const auto& r=peer.received;
            out.priority=r.control.priority1;
            out.flags=peer.flags;
            if(r.control_until>=r.control.max_age_us && now>=r.control_until-r.control.max_age_us)
                out.status_age_ms=(now-(r.control_until-r.control.max_age_us))/1000;
            if((peer.flags&GM7_HOT) && gm7_candidate_mesh_current(&peer,&owner.scope,now))
                out.fallback=true;
        }
    }
#else
    out.failed = owner.failed || owner.serving || owner.armed;
#endif
    out.required=gm7_dwell_us(&owner)/1000000;
    if(owner.pps_observing)out.pps_seconds=(now-owner.pps_since)/1000000;
    if(out.serving||out.armed)
        out.role_seconds=(now-(out.serving?owner.active_since:owner.armed_since))/1000000;
    out.accepted = accepted;
    out.blockers = owner.blockers;
    out.expires = now + 250000;
    if (!out.failed && owner.source_observing && source.until_us > now) {
        out.observing = true;
        out.eligible = owner.eligible;
        out.dwell = (now - owner.source_since) / 1000000;
        out.expires = source.until_us;
    }
    if (!out.failed && owner.selected_contact > resumed_after && owner.selected_until > now && !owner.withdrawn) {
        out.leader = owner.selected.active;
        out.boot = owner.selected.active_boot;
        out.expires = std::min(out.expires, owner.selected_until);
    }
    portENTER_CRITICAL(&lock);
    published = out;
    portEXIT_CRITICAL(&lock);
}

// Keep replay floors and the publication sequence across runtime profile changes.
// Withdraw the source sample so that re-entry starts a fresh dwell.
void suspend() {
    static constexpr gm7_preparation empty{};
    const gm7_source absent{};
    resumed_after = now_us();
    gm7_owner_update(&owner, &absent, &empty, resumed_after);
#ifdef PTOB_HV4_PRIMARY
    trace(resumed_after,absent,true);
#endif
    portENTER_CRITICAL(&lock);
    published = {};
    pending = {};
    portEXIT_CRITICAL(&lock);
}

size_t cold_status(uint8_t *ad, size_t capacity, uint64_t root, uint64_t boot) {
    const auto now = now_us();
    gm7_packet packet{};
#ifdef PTOB_HV4_PRIMARY
    (void)root;(void)boot;
    if(gm7_owner_control(&owner,&packet,now))return 0;
#else
    if (!root || !boot || owner.failed || owner.serving || owner.armed ||
        owner.withdrawn || owner.selected_contact <= resumed_after || now >= owner.selected_until ||
        owner.selected.active != root || owner.selected.active_boot != boot ||
        gm7_owner_control(&owner, &packet, now) || packet.kind != GM7_STATUS)
        return 0;
    auto &control = packet.body.control;
    if (control.active != root || control.active_boot != boot ||
        (packet.flags & ~(GM7_ELIGIBLE | GM7_CAPABLE)))
        return 0;
    // A GNSS dwell does not qualify the ESP32 transmitter. Exclude this
    // participant from nomination and election, including cold startup.
    packet.flags = 0;
    control.clock_class = 255;
    control.accuracy = 0xff;
    control.variance = 0xffff;
#endif
#ifdef PTOB_HV4_PRIMARY
    if (encode_control(ad, capacity, packet, owner.group))
#else
    if (gm7_ad_encode(ad, capacity, &packet, &owner.group))
#endif
        return 0;
    return gm7_wire_size(packet.kind) + 4;
}

Status status() {
    portENTER_CRITICAL(&lock);
    const auto out = published;
    portEXIT_CRITICAL(&lock);
    return now_us() < out.expires ? out : Status{};
}
}
