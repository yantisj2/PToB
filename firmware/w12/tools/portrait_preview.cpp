// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Host-only display input fixtures; export exactly the bytes sent to the OLED.
#define W12_DISPLAY_PREVIEW 1
#define PTOB_W12_DUAL_UI 1
#define PTOB_W12_PORTRAIT 1
#define R2_TZ_WIRE 1
#include "../legacy/display.cpp"
#include "../main/portrait_hold.hpp"
#include "../main/portrait_time_zone.hpp"
#include <array>
#include <cassert>
#include <fstream>
#include <string>

namespace {
bool lit(int x,int y){return bool(fb[(x/8)*128+127-y] & (1u<<(x%8)));}
void save(const std::string& out, const char* name, const DisplayState& frame) {
    display_show(frame);
    std::ofstream file(out + "/" + name + ".bin", std::ios::binary);
    file.exceptions(std::ios::failbit | std::ios::badbit);
    file.write(reinterpret_cast<const char*>(fb), sizeof(fb));
}

DisplayState following() {
    DisplayState s;
    s.page = display_pages::Front;
    s.unit_label = "W-1";
    s.followed_clock = "W-2";
    s.r2_connection = "RC1";
    s.role = "LOCK_EST";
    s.r2_dashboard = s.r2_relative_lock = true;
    s.valid = s.ble_model_live = s.precision_live = s.precision_fine = true;
    s.utc = s.ble_model_utc = 10 * 3600 + 8 * 60 + 32;
    s.rms_ns = s.ble_model_rms = 82;
    s.timing_source = DisplayState::Ble;
    s.ble_rx_enabled = s.lora_supported = s.lora_requested = true;
    s.lora_ui_phase = w12::LoRaUiPhase::Live;
    s.lora_time_valid = true;
    s.lora_utc_us = uint64_t(s.utc) * 1000000;
    s.lora_emitter = "TC-A";
    s.lora_link_samples = 8;
    s.lora_fit_span_ms = 211000;
    s.lora_pair_age_ms = 2000;
    s.lora_link_rms_ns = 715;
    s.clients = 2;
    s.temperature_c = 41;
    s.cadence_hz = 16;
    s.r2_lock_seconds = 12 * 60 + 34;
    s.signal_bars = 3;
    return s;
}

// A pulse changes eight satellite pixels around its existing one-pixel idle
// lamp. The inverse of the physical mounting is checked independently here.
void verify_packet_bank() {
    auto s = following();
    s.packet_mask = 0;
    display_show(s);
    std::array<uint8_t, sizeof(fb)> idle{};
    std::copy(std::begin(fb), std::end(fb), idle.begin());
    constexpr int rows[] = {8, 14, 23, 29};
    for (unsigned i = 0; i < 8; ++i) {
        auto expected = idle;
        int x = 2 + 6 * int(i % 2), y = rows[i / 2];
        for (int col = x; col < x + 3; ++col) {
            for (int line = y; line < y + 3; ++line) {
                auto& value = expected[(col / 8) * 128 + 127 - line];
                uint8_t bit = 1u << (col % 8);
                assert(bool(value & bit) == (col == x + 1 && line == y + 1));
                value |= bit;
            }
        }
        s.packet_mask = 1u << i;
        display_show(s);
        assert(std::equal(expected.begin(), expected.end(), std::begin(fb)));
    }
}


void verify_saver_packets() {
    auto s = following();
    for (int position = -1; position < 4; ++position) {
        s.saver_position = position;
        s.packet_mask = 0;
        display_show(s);
        std::array<uint8_t, sizeof(fb)> shadow{}, panel{};
        std::copy(std::begin(fb), std::end(fb), shadow.begin());
        panel = shadow;
        const int top = position < 0 ? 8 : 4 + 32 * position;
        if (position >= 0) {
            // Exactly eight idle lamp pixels in the entire green strip.
            unsigned lit = 0;
            for (int native_page = 0; native_page < 2; ++native_page)
                for (int col = 0; col < 128; ++col)
                    lit += __builtin_popcount(shadow[native_page * 128 + col]);
            assert(lit == 8);
        }
        bool valid = true;
        unsigned writes = 0;
        auto send = [&](unsigned page, unsigned first, const uint8_t* bytes, unsigned n) {
            assert(page < 2 && first == unsigned(127 - top - 23) && n == 24);
            std::copy(bytes, bytes + n, panel.begin() + page * 128 + first);
            ++writes;
            return true;
        };
        assert(portrait::flush_lamps(0xff,shadow.data(),valid,send) && writes == 2);
        assert(portrait::flush_lamps(0xff,shadow.data(),valid,send) && writes == 2);
        s.packet_mask = 0xff;
        display_show(s);
        assert(std::equal(panel.begin(),panel.end(),std::begin(fb)) && panel == shadow);
        auto fail = [](unsigned, unsigned, const uint8_t*, unsigned){return false;};
        assert(!portrait::flush_lamps(0,shadow.data(),valid,fail) && !valid);
        assert(portrait::flush_lamps(1,shadow.data(),valid,send) && writes == 2);
    }
}

void verify_lock_footer() {
    auto s = following();
    char duration[12];
    portrait::elapsed_lock(duration,0); assert(std::strcmp(duration,"00:00")==0);
    portrait::elapsed_lock(duration,5999); assert(std::strcmp(duration,"99:59")==0);
    portrait::elapsed_lock(duration,6000); assert(std::strcmp(duration,"100:00")==0);
    portrait::elapsed_lock(duration,UINT64_MAX); assert(std::strcmp(duration,"999999m+")==0);
    display_show(s);
    assert(lit(23,99) && lit(22,103));
    s.r2_relative_lock=false;
    display_show(s);
    assert(!lit(23,99) && !lit(22,103));
    s.r2_relative_lock=true;
    s.ble_model_rms=UINT32_MAX;
    display_show(s);
    assert(!lit(23,99) && !lit(22,103));
}

// Compare the controller page bytes across loss, deadline and recovery.
void verify_hold_region(){
    for(int position : {-1,0,1,2,3}){
        auto live=following();
        live.saver_position=position;
        display_show(live);
        std::array<uint8_t,sizeof(fb)> before{};
        std::copy(std::begin(fb),std::end(fb),before.begin());
        auto held=live;
        held.role="FOLLOW";
        held.r2_relative_lock=false;
        display_show(held);
        // A transient BLE loss changes only the lock, including at 82 ns.
        if(position<0)assert(!lit(23,99)&&!lit(22,103));
        for(unsigned i=0;i<before.size();++i){
            const unsigned delta=before[i]^fb[i];
            for(unsigned bit=0;bit<8;++bit)if(delta&(1u<<bit)){
                const int x=8*(i/128)+bit,y=127-int(i%128);
                assert(position<0&&x>=22&&x<28&&y>=99&&y<110);
            }
        }
        display_show(live);
        assert(std::equal(before.begin(),before.end(),std::begin(fb)));
        held.role=held.r2_connection="HOLD";held.followed_clock="NONE";
        held.ble_model_live=held.r2_relative_lock=false;
        held.timing_source=DisplayState::NoSource;
        held.rms_ns=held.ble_model_rms=UINT32_MAX;
        held.portrait_hold=true;held.portrait_hold_s=0;
        w12::PortraitHold timer;
        for(unsigned age : {0u,249999u,250000u,250001u}){
            timer.observe(1000000+age,true);
            held.portrait_show_hold=timer.visible;
            display_show(held);
            const int cy=position<0?65:4+18*position+33;
            unsigned changed=0;
            for(unsigned i=0;i<before.size();++i){
                const unsigned delta=before[i]^fb[i];
                for(unsigned bit=0;bit<8;++bit)if(delta&(1u<<bit)){
                    ++changed;
                    const int x=8*(i/128)+bit,y=127-int(i%128);
                    assert(x>=19&&x<=62&&y>=cy-18&&y<=cy+18);
                }
            }
            assert(bool(changed)==(age>250000));
        }
        display_show(live);
        assert(std::equal(before.begin(),before.end(),std::begin(fb)));
        timer.observe(1300000,false);timer.observe(1350000,true);
        assert(!timer.visible&&!timer.due(1600000)&&timer.due(1600001));
    }
}

void verify_alias_and_zone(){
    char label[12];
    portrait::alias_text(label,sizeof label,"TC-02 RC3");assert(!std::strcmp(label,"TC-2"));
    portrait::alias_text(label,sizeof label,"TC-09");assert(!std::strcmp(label,"TC-9"));
    portrait::alias_text(label,sizeof label,"TC-12");assert(!std::strcmp(label,"TC-12"));
    portrait::alias_text(label,sizeof label,"TC-012");assert(!std::strcmp(label,"TC-012"));
    v12::PortraitTimeZone cache;
    auto status=following();
    auto current=[&]{return cache.current(1,2,3,4,5,6,7);};
    cache.remember({2,-360},1,2,3,4,5,6,7);
    status.portrait_zone=cache.current(1,2,0,0,0,0,0);
    status.tz_until_us=0;
    for(auto source:{DisplayState::Ble,DisplayState::NoSource,DisplayState::Lora,DisplayState::Rc9}){
        status.timing_source=source;
        assert(!std::strcmp(shown_zone(status),"CST")&&shown_clock(status)==int64_t(status.utc)-21600);
    }
    cache.remember({2,-300},1,2,3,4,5,6,7);status.portrait_zone=current();
    assert(!std::strcmp(shown_zone(status),"CDT")&&shown_clock(status)==int64_t(status.utc)-18000);
    cache.remember(r2_tz_unknown(),1,2,3,4,5,6,7);assert(!r2_tz_valid(current()));
    cache.remember({2,-360},1,2,3,4,5,6,7);assert(!r2_tz_valid(cache.current(1,2,3,8,5,6,7)));
    assert(!r2_tz_valid(current()));
    cache.remember({2,-360},1,2,3,4,5,6,7);assert(!r2_tz_valid(cache.current(9,2,0,0,0,0,0)));
}

void verify_previous_day() {
    auto local = following();
    local.utc = 2 * 3600;
    local.tz = {2, -300};
    local.tz_sampled_us = 1000000;
    local.tz_until_us = 1750000;
    display_show(local);
    std::array<uint8_t, sizeof(fb)> previous_day{};
    std::copy(std::begin(fb), std::end(fb), previous_day.begin());

    local.tz_until_us = 0;
    local.utc = 21 * 3600;
    display_show(local);
    // The zone label changes, but the clock digits and dial must coincide.
    for (int y = 30; y < 88; ++y) {
        for (int x = 19; x < 62; ++x) {
            int i = (x / 8) * 128 + 127 - y;
            assert(((fb[i] ^ previous_day[i]) & (1u << (x % 8))) == 0);
        }
    }
}

}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    verify_packet_bank();
    verify_previous_day();
    verify_alias_and_zone();
    verify_saver_packets();
    verify_lock_footer();
    verify_hold_region();
    const std::string out = argv[1];
    auto s = following();
    s.packet_mask = (1 << 0) | (1 << 2);
    save(out, "clock", s);

    for (int pos=0; pos<4; ++pos) {
        s.saver_position = pos;
        save(out, ("saver-" + std::to_string(pos)).c_str(), s);
    }
    s.saver_position = -1;

    s.packet_mask = 1 << 3;
    s.page = display_pages::Precision;
    save(out, "precision", s);
    s.packet_mask = 0;
    s.page = display_pages::LoraRx;
    save(out, "lora", s);

    s.page = display_pages::Front;
    s.packet_mask = (1 << 4) | (1 << 7);
    s.menu_item = 0;
    save(out, "menu", s);
    s.packet_mask = 0;
    s.menu_item = 1;
    s.menu_progress = 65;
    save(out, "power", s);

    s = following();
    s.followed_clock = "TC-02";
    s.r2_connection = "BLE";
    s.signal_bars = 4;
    s.rms_ns = s.ble_model_rms = 48;
    save(out, "direct", s);
    s.followed_clock = "W-3";
    s.r2_connection = "RC2";
    s.role = "FOLLOW";
    s.r2_relative_lock = false;
    s.clients = 0;
    s.cadence_hz = 0;
    s.signal_bars = 2;
    s.rms_ns = s.ble_model_rms = 216;
    save(out, "relay2", s);

    for (const char* depth : {"RC3", "RC4"}) {
        s.r2_connection = depth;
        s.followed_clock = "TC-02";
        assert(std::strcmp(portrait::source(s), depth) == 0);
        s.page = display_pages::Front;
        save(out, (std::string(depth) + "-clock").c_str(), s);
        s.page = display_pages::Precision;
        save(out, (std::string(depth) + "-precision").c_str(), s);
    }
    s.page = display_pages::Front;
    s.ble_model_live = false;
    s.packet_mask = 0xff;
    assert(std::strcmp(portrait::source(s), "--") == 0);
    save(out, "wait", s);
    s.packet_mask = 0;
    s.followed_clock = s.r2_connection = "NONE";
    s.role = "HOLD";
    s.precision_live = s.ble_model_live = false;
    s.signal_bars = 0;
    s.ble_model_rms = s.rms_ns = UINT32_MAX;
    s.timing_source = DisplayState::NoSource;
    s.utc_holdover = true;
    s.portrait_hold_s = 12;
    assert(std::strcmp(portrait::source(s), "HOLD") == 0);
    // Enter HOLD from a painted source so the preview includes the last measurements.
    auto before_hold=following();
    display_show(before_hold);
    s.portrait_hold=s.portrait_show_hold=true;
    save(out, "hold", s);
    s.portrait_hold=s.portrait_show_hold=false;

    s.page = display_pages::Precision;
    s.timing_source = DisplayState::Lora;
    s.followed_clock = s.lora_emitter;
    s.r2_connection = s.role = "LORA";
    s.utc_holdover = false;
    s.rms_ns = s.lora_link_rms_ns;
    s.precision_lora = s.precision_live = true;
    save(out, "fallback", s);
#ifdef R2_LORA_DUAL_PROFILE
    s.page = display_pages::Front;
    s.lora_time_valid = true;
    save(out, "lr", s);
    assert(!std::strcmp(portrait::cadence(s),"30s"));
    s.lora_mr = true;
    save(out, "mr", s);
    assert(!std::strcmp(portrait::cadence(s),"15s"));
    s.lora_time_valid = s.precision_live = false;
    s.lora_early = true;
    s.rms_ns = 9999;
    save(out, "mr-acquiring", s);
    s.lora_mr = false;
    s.lora_sr = true;
    save(out, "sr-acquiring", s);
    assert(!std::strcmp(portrait::cadence(s),"5s"));
    assert(!std::strcmp(portrait::source(s),"ACQ"));
#endif

    s = following();
    s.page = display_pages::LoraRx;
    s.lora_ui_phase = w12::LoRaUiPhase::Training;
    s.lora_time_valid = false;
    s.lora_utc_us = 0;
    s.lora_link_samples = 4;
    s.lora_fit_span_ms = 90000;
    save(out, "training", s);
    s = following();
    s.page = display_pages::Gps;
    s.gps_inputs = s.gps_valid = true;
    s.gps_pps_age_ms = 1100;
    s.gps_raw_rms_ns = 730;
    s.gps_mapped_rms_ns = 420;
    save(out, "gnss", s);
    s.gps_compare = s.gps_compare_fresh = true;
    s.gps_compare_samples = 16;
    s.gps_compare_mean_ns = -140;
    s.gps_compare_rms_ns = 360;
    s.gps_compare_max_ns = 720;
    save(out, "gnss-shadow", s);
    return 0;
}
