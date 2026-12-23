// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#define W12_DISPLAY_PREVIEW 1
#define PTOB_W12_DUAL_UI 1
#define PTOB_W12_PORTRAIT 1
#define PTOB_W12_SYNC_WATCHDOG 1
#define PTOB_HV4 1
#define W12_COPY_BOARD_PROFILE 4
#define R2_TZ_WIRE 1
#include "../../w12/legacy/display.cpp"
#include "g1_gps_shadow.hpp"
#include "w12_phase_offsets.hpp"
#include "rc7_tx_reference.hpp"
#include <cassert>
#include <fstream>
#include <string>

static_assert(w12_board::vext == 36 && w12_board::reset == 21 && !w12_board::vext_on);
static_assert(v12::W12PhaseOffsets::ReceiveNs == 7671 && v12::W12PhaseOffsets::RelayNs == 4026);

#include "g1_pps_diagnostic.hpp"
#include "sync_watchdog.hpp"
#include "ptob_gps_shadow_clock.hpp"
#define PTOB_GNSS_INDICATORS 1
#define PTOB_G1_PPS_DIAGNOSTIC 1
namespace gnss_pps {
bool source_models_ready(){return true;}
ptob_gps::Shadow::View shadow_view(uint64_t tick) {
    ptob_gps::Shadow::View local;
    local.valid = true;
    local.generation = 2;
    local.ns = 1000000000 + int64_t(tick - 100) * 50;
    return local;
}
} // namespace gnss_pps

#ifdef PTOB_HV4_GM
namespace v12 {struct R2Dashboard {static const char* name(uint64_t){return "TEST";}};}
hv4::gm::Status hv4::gm::status() { return {}; }
#endif
void snapshot() {
    hv4::Menu menu;
    v12::R2Status mesh;
    mesh.requested = mesh.following = mesh.clock_valid = true;
    mesh.root_identity = mesh.g1_clock_origin = 7;
    mesh.root_boot = 3;
    mesh.source_epoch = 4;
    mesh.publication = 1;
    mesh.g1_relative_quality.scope_generation = 5;
    mesh.follower_snapshot_us = 100;
    mesh.follower_utc_us = 1000000;
    mesh.g1_clock_model.tick = 100;
    mesh.g1_clock_model.epoch = 1000000148;
    const auto raw = mesh.g1_clock_model;
    mesh.g1_clock_model = v12::W12PhaseOffsets::delivered(raw);
    assert(v12::W12PhaseOffsets::delivered(mesh.g1_clock_model).relative_at(200) == raw.relative_at(200) + 7671);
    v12::Rc7TxReference::Projection tx;
    assert(v12::Rc7TxReference::project(mesh.g1_clock_model, 200, 1000, 1, false, 0, tx));
    assert(tx.base_ns == 40000 && tx.residual_ns == 4026);
    assert(tx.emitted_ns == raw.relative_at(1000) + 7671 + 4026);
    mesh.service_until_us = mesh.g1_corrected_until_us = mesh.g1_anchor_deadline_us = 1000;
    v12::G1PpsDiagnostic production_pps_diagnostic;
    production_pps_diagnostic.observe(mesh, 101, 102, 101);
    auto score = production_pps_diagnostic.edge(200, 1, 5, true, {90, 1, 2, true});
    assert(score.row.reason == v12::G1GpsShadow::Ok);
    hv4::Tails hv4_tails;
    hv4_tails.edge(score.row.session, score.map.scope, 200, true, score.row.phase_ns);
    struct {
        bool fix;
        uint64_t pps20;
    } activity{true, 200};
    auto project = [&](uint64_t now_us) {
        DisplayState state;
        state.valid = mesh.clock_valid;
        state.precision_live = w12::synchronized_until(mesh, now_us) != 0;
        const uint64_t indicator_tick = 210;
        const auto until_us = std::min(mesh.g1_anchor_deadline_us, mesh.g1_corrected_until_us);
#include "dashboard.inc"
        return state;
    };
    auto current = project(110);
    assert(current.panel.compare && current.panel.offset == 7819 && current.gps_compare_fresh);
    assert(current.panel.p95 == 12819 && current.gps_compare_mean_ns == 12819);
    mesh.g1_relative_quality.scope_generation++;
    assert(!project(111).gps_compare_fresh);
    mesh.g1_relative_quality.scope_generation--;
    activity.fix = false;
    assert(!project(112).panel.compare && !project(112).gps_compare_fresh);
    activity.fix = true;
    assert(!project(1000).panel.compare && !project(1000).gps_compare_fresh);
    mesh.g1_retained_estimate = true;
    assert(!project(113).panel.live && !project(113).gps_compare_fresh);
}

void observations() {
    snapshot();
    static_assert(sizeof(fb) == 1024);
    assert(!hv4::bands(0) && hv4::bands(3500) == 1 && hv4::bands(4100) == 4 && !hv4::bands(4900));
    hv4::Sky sky;
    sky.checked("$GNGGA,102040,0000,N,00000,E,1,12,0.9,0,M", 100);
    sky.checked("$GPGSA,A,3,02,04", 101);
    hv4::Panel p;
    p.fix = true;
    sky.apply(p, 102);
    assert(p.satellites == 12 && p.dimension == 3);
    p = {};
    p.fix = true;
    sky.apply(p, 40000101);
    assert(p.satellites == -1 && p.dimension == -1);
    hv4::Tails tails;
    for (int i = 1; i <= 128; ++i)
        tails.edge(1, 3, i, true, -i);
    assert(tails.quantile(95) == 122 && tails.quantile(99) == 127);
    tails.edge(1, 3, 129, false, 9999);
    assert(tails.seen == 129 && tails.count == 128);
    tails.edge(1, 3, 130, true, 1000);
    assert(tails.quantile(99) == 128);
    tails.edge(1, 4, 131, true, 7);
    assert(tails.seen == 1 && tails.quantile(95) == 7);
    v12::G1GpsShadow witness;
    v12::G1GpsShadow::Map m;
    m.valid = m.following = true;
    m.scope = 5;
    m.root = 7;
    m.boot = 8;
    m.source = 9;
    m.train = 1;
    m.clock.tick = 100;
    m.clock.epoch = 1000000000;
    m.until = m.permission = 5000;
    witness.observe(m, 101, 102, 1, 1);
    v12::G1GpsShadow::Reference ref{90, 1, 2, true};
    assert(witness.edge(101, 1, 5, true, ref).row.reason == v12::G1GpsShadow::Race);
    assert(witness.edge(200, 2, 5, true, ref).row.reason == v12::G1GpsShadow::Ok);
    m.scope++;
    m.clock.tick = 300;
    witness.observe(m, 301, 302, 1, 1);
    assert(witness.edge(400, 3, 5, true, ref).row.session == 2);
    assert(witness.view().samples == 1);
    assert(witness.edge(5000, 4, 5, true, ref).row.reason == v12::G1GpsShadow::Expired);
}
int main(int argc, char **argv) {
    assert(argc == 2);
    observations();
    DisplayState s;
    auto save = [&](const char *name) {
        display_show(s);
        std::ofstream f(std::string(argv[1]) + "/" + name + ".bin", std::ios::binary);
        f.write(reinterpret_cast<const char *>(fb), sizeof fb);
        assert(f.good());
    };
    s.role = "SEARCH";
    s.unit_label="HV4-1";
    s.ble_rx_enabled = true;
    s.panel.configured = true;
#ifdef PTOB_HV4_GM
    s.page = display_pages::Front;
    save("gm-search");
    s.panel.gps = 1797372518;
    s.panel.pps = s.panel.fix = s.panel.gm.observing = true;
    s.panel.fit_rms = 63;
    s.panel.battery = 3;
    s.panel.dimension = 3;
    s.panel.satellites = 18;
    s.panel.leader_name="TC-02";
    s.panel.gm.dwell = 47;
    assert(portrait::gm_rms(s)==UINT32_MAX);
    s.valid=s.panel.live=s.r2_relative_lock=true;
    s.role="LOCK_EST";
    s.ble_model_rms=148;
    s.utc=1797372517;
    assert(portrait::gm_rms(s)==148 && portrait::gm_dial(s));
    s.panel.pps=s.panel.fix=false;
    assert(portrait::mesh_face(s) && portrait::gm_dial(s) && portrait::show_dial(s));
    save("gm-follow-no-pps");
    s.panel.gm.enabled=false;
    assert(portrait::show_dial(s));
    save("rc-no-pps");
    s.panel.gm.enabled=true;
    s.panel.gm.serving=true;
    assert(!portrait::mesh_face(s) && !portrait::gm_dial(s));
    s.panel.gm.serving=false;
    s.panel.pps=s.panel.fix=true;
    save("gm-dwell");
    s.panel.gm.eligible = true;
    s.panel.gm.dwell = 60;
    s.panel.gm.leader = 0x123456789abcdef0;
    s.panel.gm.accepted = 834;
    s.panel.gm.blockers = 1968;
    s.panel.live = true;
    save("gm-ready");
    s.page = display_pages::Network;
    save("gm-peer");
    s.page = display_pages::Front;
    s.panel.gm.armed = true;
    assert(portrait::gm_dial(s));
    save("gm-hot");
    s.page=display_pages::Precision;
    save("gm-hot-precision");
    s.page=display_pages::Front;
    s.ble_model_rms=200;
    assert(portrait::gm_dial(s));
    s.ble_model_rms=201;
    assert(!portrait::gm_dial(s));
    save("gm-hot-sync");
    s.panel.live=false;
    assert(portrait::gm_rms(s)==UINT32_MAX && !portrait::gm_dial(s));
    s.panel.live=true;
    s.precision_lora=true;
    assert(portrait::gm_rms(s)==UINT32_MAX && !portrait::gm_dial(s));
    s.precision_lora=false;
    s.role="HOLD";
    assert(portrait::gm_rms(s)==UINT32_MAX);
    s.role="LOCK_EST";
    s.panel.gm.armed = false;
    s.panel.gm.serving = true;
    s.panel.gm.fallback = true;
    s.panel.gm.sent = 31882;
    s.panel.gm.clients = 3;
    assert(portrait::gm_rms(s)==63 && portrait::gm_dial(s));
    save("gm-active");
    s.panel.gm.role_seconds=75;
    s.panel.gm.pps_seconds=113;
    s.page=display_pages::Precision;
    save("gm-precision");
    s.page=display_pages::Network;
    save("gm-service");
    s.page=display_pages::Gps;
    save("gm-shadow");
    s.page=display_pages::Front;
    s.panel.fit_rms=201;
    assert(!portrait::gm_dial(s));
    save("gm-sync");
    s.panel.fit_rms=63;
    s.panel.gm.fallback = false;
    s.panel.gm.serving = false;
    s.page = display_pages::Network;
    hv4::Menu menu;
    using Action = hv4::Menu::Action;
    menu.update(true, 100, true);
    menu.update(true, 40100, true);
    menu.update(true, 2000100, true);
    assert(menu.item == hv4::Menu::Profile);
    s.menu_item = menu.item;
    s.lora_supported = true;
    save("gm-menu");
    s.menu_item=hv4::Menu::Radio;
    save("gm-ble");
    s.menu_item=hv4::Menu::Receiver;
    save("lora-menu");
    s.menu_item=hv4::Menu::Cancel;
    save("power-menu");
    s.menu_item=hv4::Menu::Profile;
    menu.update(false, 2100100, true);
    menu.update(false, 2200100, true);
    menu.update(true, 2300100, true);
    menu.update(true, 2400100, true);
    assert(menu.update(true, 4300100, true) == Action::Profile);
    assert(menu.item == hv4::Menu::Profile);
    menu.result(true);
    assert(menu.item == hv4::Menu::Closed);
    s.panel.gm.enabled = false;
    save("rc-menu");
    s.menu_item=hv4::Menu::Parent;
    save("rc-ble");
    s.menu_item=hv4::Menu::Hop3;
    s.panel.min_hop=3;
    save("hop3");
    s.menu_feedback="REQUESTED";
    save("requested");
    s.menu_feedback="";
    s.menu_item=hv4::Menu::Closed;
    s.page=display_pages::LoraRx;
    s.lora_ui_phase=w12::LoRaUiPhase::WaitMeta;
    s.lora_requested=true;
    save("lora-wait");
    s.lora_time_valid=true;
    s.lora_ui_phase=w12::LoRaUiPhase::Live;
    s.lora_link_rms_ns=3200;
    s.lora_pair_age_ms=12543;
    s.lora_rx_done=370;
    s.lora_crc=2;
    s.lora_emitter="TC-02";
    save("lora-live");
    s.lora_time_valid=s.lora_requested=false;
    s.menu_item=hv4::Menu::Exit;
    save("menu-exit");
    s.panel.gm.changing = true;
    save("gm-switch");
    s.panel.gm.changing = false;
    s.menu_item = menu.item;
    s.page = display_pages::Front;
    save("rc-profile");
    return 0;
#endif
    save("search");
    s.valid = s.r2_relative_lock = s.panel.live = s.panel.configured = s.panel.fix = s.panel.pps = true;
    s.followed_clock = "TC-02 RC1";
    s.role = "LOCK_EST";
    s.r2_connection = "RC1";
    s.utc = s.panel.gps = s.panel.ble = 10 * 3600 + 8 * 60 + 32;
    s.ble_model_rms = 63;
    s.cadence_hz = 16;
    s.signal_bars = 3;
    s.packet_mask = 0x65;
    s.panel.battery = 3;
    s.precision_fine = true;
    s.clients = 2;
    s.temperature_c = 41;
    s.panel.ble_rate = s.precision_rate_ppb = -17;
    s.r2_lock_seconds = 754;
    s.panel.compare = true;
    s.panel.offset = 148;
    s.panel.dimension = 3;
    s.panel.satellites = 12;
    s.gps_compare_fresh = true;
    s.gps_compare_mean_ns = -41;
    s.gps_compare_rms_ns = 152;
    s.gps_compare_max_ns = 411;
    s.panel.p95 = 267;
    s.panel.p99 = 352;
    s.panel.accepted = 179;
    s.panel.seen = 181;
    s.panel.elapsed = 180;
    portrait::pulse = true;
    for (uint32_t rms : {199u, 200u, 201u, UINT32_MAX}) {
        s.ble_model_rms = rms;
        assert(portrait::show_dial(s) == (rms <= 200));
        save(rms == 200 ? "limit" : rms == 201 ? "sync" : rms == UINT32_MAX ? "unknown" : "below");
        s.saver_position = 3;
        save(rms == 201 ? "sync-saver" : "idle");
        s.saver_position = -1;
    }
    s.ble_model_rms = 63;
    s.r2_relative_lock = false;
    assert(!portrait::show_dial(s));
    s.precision_lora = s.precision_live = s.lora_time_valid = true;
    s.rms_ns = 201;
    assert(!portrait::show_dial(s));
    s.rms_ns = 200;
    assert(portrait::show_dial(s));
    s.lora_time_valid = false;
    assert(!portrait::show_dial(s));
    s.precision_lora = false;
    s.r2_relative_lock = true;
    save("clock");
    s.menu_progress=60;
    save("opening");
    s.menu_progress=0;
    s.menu_item=hv4::Menu::Radio;
    s.panel.release=true;
    save("release");
    s.panel.release=false;
    s.menu_item=hv4::Menu::Closed;
    uint8_t mirror[1024];
    std::memcpy(mirror, fb, sizeof fb);
    bool valid = true;
    for (int bit = 0; bit < 8; ++bit) {
        assert(portrait::flush_lamps(1 << bit, mirror, valid,
                                     [&](unsigned page, unsigned x, const uint8_t *data, unsigned n) {
                                         assert(!page && x == 99 && n == 27);
                                         std::memcpy(mirror + x, data, n);
                                         return true;
                                     }));
        assert(!std::memcmp(mirror, fb, sizeof fb));
        assert((fb[108 + bit / 2 * 5] & (bit % 2 ? 112 : 7)) != 0);
    }
    s.page = display_pages::next(s.page);
    assert(s.page == display_pages::System);
    save("system");
    s.page = display_pages::next(s.page);
    assert(s.page == display_pages::Precision);
    save("precision");
    s.page = display_pages::next(s.page);
    assert(s.page == display_pages::Gps);
    s.lora_supported = s.lora_requested = true;
    s.panel.lora_phase = -870;
    save("shadow");
    s.panel = {};
    s.gps_compare_fresh = false;
    portrait::pulse = false;
    save("off");
    std::memcpy(mirror, fb, sizeof fb);
    s.gps_compare_mean_ns = 123456789;
    display_show(s);
    assert(!std::memcmp(fb, mirror, sizeof fb));
    s.page = display_pages::next(s.page);
    assert(s.page == display_pages::Front);
    s.role = "HOLD";
    s.portrait_hold_s = 24;
    assert(!portrait::show_dial(s));
    s.signal_bars = 0;
    s.followed_clock = "A_long_device_name RC4";
    save("hold");
    s.menu_item = hv4::Menu::Ble;
    save("menu");
    s.menu_item = hv4::Menu::Closed;
    for (int i = 0; i < 4; ++i) {
        s.saver_position = i;
        save("saver");
    }
}
