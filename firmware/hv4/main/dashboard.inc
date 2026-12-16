// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Read-only projection inside the W12 main-task UI snapshot.
auto &panel = state.panel;
#ifdef PTOB_HV4_GM
panel.gm = hv4::gm::status();
panel.gm.enabled = mesh.gm_enabled;
if (panel.gm.leader)
    panel.leader_name = v12::R2Dashboard::name(panel.gm.leader);
panel.gm.changing = mesh.gm_changing;
panel.gm.queued = mesh.gm_queued;
panel.gm.errors = mesh.gm_errors;
#endif
#if HV4_BATTERY
panel.battery = hv4::battery(now_us);
#endif
panel.min_hop = mesh.hv4_min_hop;
panel.release = menu.release;
panel.utc = menu.utc;
panel.configured = PTOB_GNSS_INDICATORS;
panel.fix = activity.fix;
panel.pps =
    activity.pps20 && indicator_tick >= activity.pps20 && indicator_tick - activity.pps20 < 30000000;
hv4::sky.apply(panel, indicator_tick);
panel.live = state.valid && mesh.following && state.precision_live && v12::r2_clock_witness(mesh) &&
             !mesh.rc_parent.pending() && mesh.service_until_us > now_us && until_us > now_us;
if (panel.live)
    panel.ble_rate = int32_t(std::llround(mesh.g1_clock_model.rate));
const auto local = gnss_pps::shadow_view(indicator_tick);
const auto ble_ns = panel.live ? mesh.g1_clock_model.at(indicator_tick) : 0;
if (ble_ns > 0)
    panel.ble = uint32_t(ble_ns / 1000000000);
if (local.valid && panel.fix && panel.pps && gnss_pps::source_models_ready())
    panel.fit_rms = local.mapped_rms_ns;
if (local.valid && panel.fix)
    panel.gps = uint32_t(local.ns / 1000000000);
panel.compare = panel.ble && panel.gps;
if (panel.compare)
    panel.offset = ble_ns - local.ns;
#ifdef PTOB_G1_PPS_DIAGNOSTIC
const auto summary = production_pps_diagnostic.view();
panel.seen = hv4_tails.seen;
panel.accepted = summary.samples;
state.gps_compare_fresh =
    panel.live && panel.pps && panel.fix && summary.samples && summary.reason == v12::G1GpsShadow::Ok &&
    summary.last20 <= indicator_tick && indicator_tick - summary.last20 < 30000000 &&
    summary.gps_epoch == local.generation && summary.root == mesh.root_identity &&
    summary.boot == mesh.root_boot && summary.source == mesh.source_epoch &&
    summary.train == mesh.publication && hv4_tails.scope == mesh.g1_relative_quality.scope_generation;
if (state.gps_compare_fresh) {
    panel.elapsed = uint32_t((summary.last20 - hv4_tails.start) / 20000000);
    panel.p95 = hv4_tails.quantile(95);
    panel.p99 = hv4_tails.quantile(99);
    state.gps_compare_mean_ns = summary.mean_ns;
    state.gps_compare_rms_ns = summary.rms_ns;
    state.gps_compare_max_ns = summary.max_ns;
}
#endif
