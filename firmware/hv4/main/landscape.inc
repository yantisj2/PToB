// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Implements the shared W12 display hooks in native 128 x 64 coordinates.
#include "menu.hpp"
namespace portrait {
uint8_t last_mask;
bool pulse;
void lamps(uint8_t mask) {
    for (int col = 0; col < 4; ++col) {
        const int x = 108 + 5 * col;
        for (int i = 0; i < 3; ++i) {
            fb[x + i] = uint8_t(((mask & (1 << (2 * col))) ? 7
                                 : i == 1                  ? 2
                                                           : 0) |
                                ((mask & (2 << (2 * col))) ? 112
                                 : i == 1                  ? 32
                                                           : 0));
        }
    }
    for (int x = 99; x <= 104; ++x)
        fb[x] = pulse || x == 99 || x == 104 ? 126 : 66;
    last_mask = mask;
}
template <class Send> bool flush_lamps(uint8_t mask, uint8_t *shadow, bool &valid, Send send) {
    if (!valid)
        return true;
    lamps(mask);
    if (!std::memcmp(fb + 99, shadow + 99, 27))
        return true;
    if (!send(0, 99, fb + 99, 27)) {
        valid = false;
        return false;
    }
    std::memcpy(shadow + 99, fb + 99, 27);
    return true;
}
void label(int x, int y, const char *value, int width) {
    char buf[22]{};
    for (int i = 0; i < width && value[i]; ++i) {
        char c = value[i];
        if (c >= 'a' && c <= 'z')
            c = char(c - 'a' + 'A');
        buf[i] = c == '_' ? '-' : c;
    }
    if (int(std::strlen(value)) > width)
        buf[width - 1] = '.';
    text(x, y, buf);
}
void heading(const char *title, const DisplayState &s) {
    label(1, 0, title, 13);
    line(81, 0, 95, 0);
    line(81, 6, 95, 6);
    line(81, 0, 81, 6);
    line(95, 0, 95, 6);
    line(96, 2, 96, 4);
    if (!s.panel.battery)
        line(86, 3, 90, 3);
    for (int i = 0; i < s.panel.battery; ++i)
        for (int x = 83 + 3 * i; x <= 84 + 3 * i; ++x)
            line(x, 2, x, 4);
    lamps(s.packet_mask);
    line(0, 9, 127, 9);
}
const char *status(const DisplayState &s) {
    if (s.r2_mode_pending)
        return "SWITCH";
    if (!s.valid)
        return s.role;
    if (!std::strcmp(s.role, "HOLD"))
        return "HOLD";
    if (s.precision_lora)
        return "LORA";
    if (!s.panel.live)
        return "WAIT";
    return s.r2_relative_lock ? "LOCK" : "FOLLOW";
}
void dial(int x, int y, int radius, int sec) {
    circle(x, y, radius);
    auto mark = [&](int step, int from, int to) {
        double angle = step * 3.141592653589793 / 30;
        auto dx = [&](int r) { return int(std::lround(std::sin(angle) * r)); };
        auto dy = [&](int r) { return int(std::lround(std::cos(angle) * r)); };
        line(x + dx(from), y - dy(from), x + dx(to), y - dy(to));
    };
    for (int i = 0; i < 60; i += 5)
        mark(i, radius - 1, radius - (i % 15 ? 2 : 4));
    for(int i=0;i<60;++i)if(i%5)mark(i,radius-1,radius-1);
    mark(sec / 720, 0, radius / 2);
    mark(sec / 720 + 1, 0, radius / 2 - 1);
    mark(sec / 60 % 60, 0, radius - 5);
    mark(sec % 60, radius - 9, radius - 2);
    circle(x, y, 1);
}
void metric(int x, int y, int64_t ns, bool valid, bool sign = false) {
    if (!valid) {
        text(x, y, "--");
        return;
    }
    char buf[20];
    const auto magnitude = std::abs(ns);
    const auto scale = magnitude < 10000        ? 1
                       : magnitude < 1000000    ? 1000
                       : magnitude < 1000000000 ? 1000000
                                                : 1000000000;
    if (magnitude >= INT64_C(1000000000000)) {
        text(x, y, "RANGE");
        return;
    }
    std::snprintf(buf, sizeof buf, "%s%ld%s",
                  !sign    ? ""
                  : ns < 0 ? "-"
                           : "+",
                  long(magnitude / scale),
                  scale == 1         ? "ns"
                  : scale == 1000    ? "us"
                  : scale == 1000000 ? "ms"
                                     : "s");
    text(x, y, buf);
}
void utc(int y, const char *title, uint32_t sec) {
    char clock[12] = "--:--:--";
    if (sec)
        format_clock(clock, sizeof clock, sec);
    text(1, y, title);
    text(31, y, clock);
}
// Keep the selected clock's quality separate from the background receiver.
uint32_t face_rms(const DisplayState &s) {
    if (!s.valid || s.r2_mode_pending || !std::strcmp(s.role, "HOLD"))
        return UINT32_MAX;
    if (s.precision_lora)
        return s.precision_live && s.lora_time_valid ? s.rms_ns : UINT32_MAX;
    return s.panel.live ? s.ble_model_rms : UINT32_MAX;
}
bool show_dial(const DisplayState &s) {
    return face_rms(s) <= 200 && (s.precision_lora || s.r2_relative_lock);
}
void invert(int x, int y, int w, int h) {
    for (int row = y; row < y + h; ++row)
        for (int col = x; col < x + w; ++col)
            fb[(row / 8) * 128 + col] ^= uint8_t(1u << (row % 8));
}
void centered(int cx, int y, const char *value) { text(cx - int(std::strlen(value)) * 3 + 1, y, value); }
void instrument(const DisplayState &s, int cx, int cy, int sec) {
    if (show_dial(s)) {
        dial(cx, cy, 20, sec);
        return;
    }
    const auto &p = s.panel;
    const bool hold = !std::strcmp(s.role, "HOLD");
    const char *state = s.r2_mode_pending ? "SWITCH" : hold ? "HOLD" : !s.valid ? status(s) : "SYNCING";
    label(cx - 3 * int(std::min<size_t>(7, std::strlen(state))) + 1, cy - 16, state, 7);
    invert(cx - 22, cy - 17, 45, 9);
    char info[16];
    if (s.saver_position >= 0)
        metric(cx - 17, cy - 3, face_rms(s), face_rms(s) != UINT32_MAX);
    else if (hold && s.portrait_hold_s != UINT32_MAX) {
        std::snprintf(info, sizeof info, "%lus",
                      (unsigned long)std::min<uint32_t>(s.portrait_hold_s, 999999u));
        centered(cx, cy - 3, info);
    } else if (s.precision_lora) {
        std::snprintf(info, sizeof info, "N %u", unsigned(s.lora_link_samples));
        centered(cx, cy - 3, info);
    } else if (p.fix && p.satellites >= 0) {
        std::snprintf(info, sizeof info, "%02d SV", p.satellites);
        centered(cx, cy - 3, info);
    } else
        centered(cx, cy - 3, !p.configured ? "NO GNSS" : p.fix ? "FIX" : "NO FIX");
    centered(cx, cy + 9, !p.configured ? "PPS OFF" : p.pps ? "PPS OK" : "PPS --");
}
#include "clock.inc"
#include "controls.inc"
#include "lora.inc"
void system(const DisplayState &s) {
    const auto &p = s.panel;
    char buf[24];
    utc(13, "BLE", p.ble);
    utc(23, "GPS", p.gps);
    line(84, 12, 84, 30);
    text(91, 13, "UTC");
    text(91, 23, !p.configured ? "OFF" : p.fix ? "FIX" : "NO FIX");
    line(0, 33, 127, 33);
    text(1, 36, "BLE-GPS");
    metric(55, 36, p.offset, p.compare, true);
    text(1, 46, "DRIFT");
    if (p.live) {
        std::snprintf(buf, sizeof buf, "%+ld PPB", long(p.ble_rate));
        text(55, 46, buf);
    } else
        text(55, 46, "--");
    std::snprintf(buf, sizeof buf, "RC %d", int(s.clients));
    text(1, 56, s.clients < 0 ? "RC --" : buf);
    std::snprintf(buf, sizeof buf, "%dC", int(s.temperature_c));
    text(46, 56, s.temperature_c == INT8_MIN ? "--C" : buf);
    text(87, 56, s.ble_rx_enabled ? "RX ON" : "RX OFF");
}
void precision(const DisplayState &s) {
    const auto &p = s.panel;
    char buf[24];
    label(1, 13, s.followed_clock, 15);
    text(98, 13, s.precision_fine ? "80MHz" : "20MHz");
    line(0, 23, 127, 23);
    line(65, 26, 65, 63);
    text(1, 26, "PLL");
    label(70, 26, status(s), 9);
    text(1, 36, s.precision_lora ? "LINK RMS" : "BEAT RMS");
    metric(70, 36, face_rms(s), face_rms(s) != UINT32_MAX);
    if (!p.configured)
        text(1, 46, "GNSS OFF");
    else if (!p.fix)
        text(1, 46, "NO FIX");
    else {
        std::snprintf(buf, sizeof buf, "%s %02d SV",
                      p.dimension == 3   ? "3D"
                      : p.dimension == 2 ? "2D"
                                         : "FIX",
                      p.satellites);
        text(1, 46, p.satellites < 0 ? "FIX -- SV" : buf);
    }
    text(70, 46, p.pps ? "PPS LIVE" : "PPS --");
    text(1, 56, "LOCK TIME");
    std::snprintf(buf, sizeof buf, "%02u:%02u:%02u",
                  unsigned(std::min<uint64_t>(99, s.r2_lock_seconds / 3600)),
                  unsigned(s.r2_lock_seconds / 60 % 60), unsigned(s.r2_lock_seconds % 60));
    text(70, 56,
         !p.live || !s.r2_relative_lock ? "--:--:--"
         : s.r2_lock_seconds >= 360000  ? "100H+"
                                        : buf);
}
void shadow(const DisplayState &s) {
    const auto &p = s.panel;
    bool fresh = s.gps_compare_fresh;
    char buf[32];
    if (p.elapsed < 100000)
        std::snprintf(buf, sizeof buf, "LIVE %lus", (unsigned long)p.elapsed);
    else
        std::snprintf(buf, sizeof buf, "LIVE %lud", (unsigned long)(p.elapsed / 86400));
    text(1, 13,
         fresh           ? buf
         : !p.configured ? "GNSS OFF"
         : !p.pps        ? "WAIT PPS"
         : !p.fix        ? "WAIT FIX"
         : !p.live       ? "WAIT BLE"
                         : "WAIT PAIR");
    text(1, 24, "MEAN");
    metric(31, 24, s.gps_compare_mean_ns, fresh, true);
    text(1, 34, "RMS");
    metric(31, 34, s.gps_compare_rms_ns, fresh);
    text(1, 44, "MAX");
    metric(31, 44, s.gps_compare_max_ns, fresh);
    line(76, 13, 76, 51);
    line(0, 53, 127, 53);
    text(82, 14, "P95");
    metric(82, 23, p.p95, fresh);
    text(82, 35, "P99");
    metric(82, 44, p.p99, fresh);
    std::snprintf(buf, sizeof buf, "N %lu/%lu", (unsigned long)p.accepted, (unsigned long)p.seen);
    if (s.lora_supported) {
        label(1, 56, buf, 10);
        text(64, 56, "LR");
        metric(81, 56, p.lora_phase, p.lora_phase != INT32_MIN, true);
    } else
        label(1, 56, buf, 21);
}
void render(const DisplayState &s) {
    std::memset(fb,0,sizeof fb);
#ifdef PTOB_HV4_GM
    const bool gm=s.panel.gm.enabled;
    if(s.panel.gm.changing){
        heading("MODE CHANGE",s);
        centered(63,26,"CLOSING LINK");
        centered(63,42,"PLEASE WAIT");
        return;
    }
#else
    constexpr bool gm=false;
#endif
    if(s.menu_item!=hv4::Menu::Closed){
        controls(s,gm);
        return;
    }
    const auto shown=s.panel.utc?int64_t(s.utc):shown_clock(s);
    const int sec=s.valid?int((shown%86400+86400)%86400):-1;
    if(s.saver_position>=0&&!gm){
        instrument(s,26+25*s.saver_position,36,sec);
        lamps(s.packet_mask);
    }else if(s.page==display_pages::LoraRx&&s.lora_supported){
        lora(s);
#ifdef PTOB_HV4_GM
    }else if(gm&&s.page==display_pages::Front){
        gm_face(s);
    }else if(gm&&s.page==display_pages::Network){
        gm_peer(s);
    }else if(gm&&s.page==display_pages::Precision){
        gm_precision(s);
    }else if(gm&&s.panel.gm.serving&&s.page==display_pages::Gps){
        heading("SHADOW PPS",s);
        centered(63,17,"LOCAL GNSS ROOT");
        centered(63,32,"MEASURE ON RC");
        centered(63,48,"NO UPSTREAM BLE");
#endif
    }else if(s.page==display_pages::System){
        heading("BLE / SYSTEM",s);
        system(s);
    }else if(s.page==display_pages::Precision){
        heading("PRECISION",s);
        precision(s);
    }else if(s.page==display_pages::Gps){
        heading("SHADOW PPS",s);
        shadow(s);
    }else face(s,sec);
    if(s.menu_progress>=15){
        std::memset(fb+5*128,0,384);
        centered(63,45,"HOLD FOR MENU");
        line(2,61,2+123*s.menu_progress/100,61);
        line(2,62,2+123*s.menu_progress/100,62);
    }
}
} // namespace portrait
