// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#ifdef PTOB_HV4_GM
#include "gm7_monitor.hpp"
#endif
#include <algorithm>
#include <cstdint>
#include <cstring>

namespace hv4 {
template<class State> const char *radio_profile(const State &s) {
#ifdef R2_LORA_DUAL_PROFILE
    if (s.lora_hf)return "HF";
    if (s.lora_sr)return "SR";
    if (s.lora_mr)return "MR";
#else
    (void)s;
#endif
    return "LR";
}
// Keep the selected clock's quality separate from the background receiver.
template<class State> uint32_t face_rms(const State &s) {
    if (!s.valid || s.r2_mode_pending || !std::strcmp(s.role, "HOLD"))
        return UINT32_MAX;
#ifdef R2_LORA_DUAL_PROFILE
    if (s.lora_early)return s.rms_ns;
#endif
    if (s.precision_lora)
        return s.precision_live && s.lora_time_valid ? s.rms_ns : UINT32_MAX;
    return s.panel.live ? s.ble_model_rms : UINT32_MAX;
}
#ifdef PTOB_HV4_GM
// Receiving mesh time never grants authority to originate it. Use the
// selected receiver clock until GM7 actually takes ownership.
template<class State> bool mesh_face(const State& s){
    return !s.panel.gm.serving && s.valid && !s.r2_mode_pending &&
           (s.panel.live || s.precision_lora || !std::strcmp(s.role,"HOLD"));
}
// GM profile also covers receivers waiting for nomination or on standby.
// A local fit and a LoRa link estimate cannot substitute for BLE sync.
template<class State> uint32_t gm_rms(const State& s){
    const auto& p=s.panel;
    if(p.gm.failed)return UINT32_MAX;
    if(p.gm.serving)return p.gps&&p.pps&&p.fix?p.fit_rms:UINT32_MAX;
    return s.precision_lora?UINT32_MAX:face_rms(s);
}
#endif
inline int bands(int mv) {
    return mv < 2700 || mv > 4350 ? 0 : 1 + (mv >= 3550) + (mv >= 3770) + (mv >= 4020);
}
struct Panel {
    uint8_t min_hop=0;
    bool release=false, utc=false;
    uint32_t fit_rms=UINT32_MAX;
    const char *leader_name="";
#ifdef PTOB_HV4_GM
    gm::Status gm{};
#endif
    int battery = 0;
    int32_t lora_phase = INT32_MIN;
    int32_t ble_rate = 0;
    int satellites = -1, dimension = -1;
    bool fix = false, pps = false, configured = false, live = false, compare = false;
    uint32_t gps = 0, ble = 0, elapsed = 0, accepted = 0, seen = 0, p95 = 0, p99 = 0;
    int64_t offset = 0;
};

// Called only on the main task after NMEA framing and checksum validation.
struct Sky {
    uint64_t gga = 0, gsa = 0;
    int used = -1, dimension = -1;
    static int field(const char *s, unsigned n) {
        while (n--) {
            s = std::strchr(s, ',');
            if (!s)
                return -1;
            ++s;
        }
        int value = 0;
        for (int i = 0; i < 3; ++i) {
            if (i && (s[i] == ',' || s[i] == '*'))
                return value;
            if (s[i] < '0' || s[i] > '9')
                return -1;
            value = value * 10 + s[i] - '0';
        }
        return -1;
    }
    void checked(const char *s, uint64_t tick) {
        if (!std::strncmp(s + 3, "GGA,", 4)) {
            used = field(s, 6) > 0 ? field(s, 7) : -1;
            gga = tick;
        } else if (!std::strncmp(s + 3, "GSA,", 4)) {
            dimension = field(s, 2);
            gsa = tick;
        }
    }
    void apply(Panel &panel, uint64_t now) const {
        if (!panel.fix)
            return;
        if (gga && now >= gga && now - gga < 40000000)
            panel.satellites = used;
        if (gsa && now >= gsa && now - gsa < 40000000 && (dimension == 2 || dimension == 3))
            panel.dimension = dimension;
    }
};
inline Sky sky;

// Session aggregates come from G1. Quantiles use the last 128 accepted
// absolute phases. Keep the sort scratch off the firmware task stack.
struct Tails {
    uint32_t ring[128]{}, scratch[128]{}, session = 0, scope = 0, seen = 0;
    unsigned head = 0, count = 0;
    uint64_t start = 0;
    void edge(uint32_t id, uint32_t generation, uint64_t tick, bool ok, int32_t ns) {
        if (ok && (session != id || scope != generation)) {
            session = id;
            scope = generation;
            start = tick;
            head = count = seen = 0;
        }
        if (seen != UINT32_MAX)
            ++seen;
        if (!ok)
            return;
        ring[head] = uint32_t(ns < 0 ? -int64_t(ns) : ns);
        head = (head + 1) % 128;
        count = std::min(128u, count + 1);
        std::copy_n(ring, count, scratch);
        std::sort(scratch, scratch + count);
    }
    uint32_t quantile(unsigned percent) const {
        return count ? scratch[(count * percent + 99) / 100 - 1] : UINT32_MAX;
    }
};
} // namespace hv4
