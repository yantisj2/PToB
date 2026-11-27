// Selected N30 adapter; provenance in imports.json.
// N30 adaptation of the selected public W12 entry point.
// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "native_transport.hpp"
#include "energy.hpp"
#include "board.hpp"
#include "console_power.hpp"
#include "native_device_binding.hpp"
#include "rc9_diagnostics.hpp"
#include "capture_contract.hpp"
#include "bounded_log.hpp"
#include "tx_capture.hpp"
#include "public_observer.hpp"
#include "native_lora.hpp"
#include "native_direct.hpp"
#include "native_diagnostic_tx.hpp"
#ifdef V12_R2_ENABLED
#include "native_r2.hpp"
#include "native_dashboard.hpp"
#include "g1_diagnostic_render.hpp"
#include "g1_record_budget.hpp"
#if V12_R2_CONFIG == 13 && PTOB_GNSS_INDICATORS && !defined(V12_GPS_SHADOW_OBSERVER)
#define PTOB_G1_PPS_DIAGNOSTIC 1
#include "g1_pps_diagnostic.hpp"
#endif
#if V12_R2_CONFIG == 13
#include "g1_ui_indicators.hpp"
#include "rc7_provisional_config.hpp"
#endif
#ifdef V12_GPS_SHADOW_OBSERVER
#include "g1_gps_shadow.hpp"
#endif
#endif
#include "update_gate.hpp"
#include "bootrom.hpp"
#include "esp_system.h"
#include "soc/soc.h"
#include "soc/rtc_cntl_reg.h"
#include "n30_power.hpp"
#include "fault_watchdog.hpp"
#include "radio_watchdog.hpp"
#include "radio_recovery.hpp"
#include "maintenance_proof.hpp"
#include "radio_power_fault.hpp"
#include "lora_shadow_input.h"
#include "driver/gptimer.h"
#include "lora_counter.h"
#include "command_scan.hpp"
#include "dual_command.hpp"
#include "s3_clock_reference.h"
#include "driver/gpio.h"
#include "n30_console.hpp"
#include "n30_display.hpp"
#include "n30_lora.hpp"
#include "sync_watchdog.hpp"
#include "timing_diagnostics_api.hpp"
#include "timing_command.hpp"
#include "fine_capture.hpp"
#include "fine_backend_api.hpp"
#include "watch_holdover.hpp"
#include "watch_button.hpp"
#include "window_diagnostics_api.hpp"
#include "window_command.hpp"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include <new>
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gnss_pps.hpp"
#include "shadow_gnss.hpp"
#include "dual_radio.hpp"
#include "watch.hpp"
#include "control_frame.hpp"
#include "w12_device_profile.hpp"
#include "display.hpp"
#include "button_input.hpp"
#include <cstdio>
#include <cstring>
#include <cinttypes>
// ESP-IDF Xtensa reports high-water marks in bytes. Keep the historical
// main_stack_free_words console key compatible; its value is bytes here.
static_assert(sizeof(StackType_t)==1,"W12 main stack watermark unit changed");
extern "C" bool clock_reference_read(uint64_t*);
bool n30_display_radio_toggle(unsigned);
bool n30_display_imu_restart();
void n30_display_imu_frame(v12::ConsoleFrame&);
namespace {
gptimer_handle_t clock_timer=nullptr;
uint64_t session=0,last_ui=0,console_bytes=0,console_work=0;
uint32_t console_max_us=0,commands_rejected=0,physical_pps=0;
char factory_text[18]{};
uint8_t page=display_pages::Front;
bool identity=false,gps_ready=false,ui_ready=false;
#ifdef V12_R2_ENABLED
v12::R2Dashboard dashboard;
// Main owner only. Avoid nesting full receiver/display snapshots under the
// publication/selector call chain. Allocation failure never borrows internal RAM.
struct UiPublishInput {v12::R2Status mesh;DisplayState state;};
static_assert(sizeof(UiPublishInput)<=6144,"Bounded PSRAM main presentation inputs");
UiPublishInput* ui_input=nullptr;
uint64_t last_g1_diagnostic=0;
unsigned g1_diagnostic_peer=0;
uint32_t g1_parent_history_sequence=0;uint64_t g1_parent_history_capture=0;
v12::G1RecordBudget g1_record_budget;
#if V12_R2_CONFIG == 13
v12::G1UiIndicators indicator_model{bool(PTOB_GNSS_INDICATORS)};
uint64_t last_indicator_us=0;
bool ui_subus=false,ui_gps_present=false;
#endif
#ifdef V12_GPS_SHADOW_OBSERVER
v12::G1GpsShadow gps_comparison;bool shadow_capture=false;unsigned shadow_dump=0;
#endif
#endif
char ui_follow[24]="NONE";
const char* ui_state="OFF";
uint32_t ui_utc=0;
bool ui_valid=false;
uint8_t ui_hold_percentile=95;
uint32_t ui_hold_ms=0,ui_hold_samples=0;
uint32_t ui_rms_ns=UINT32_MAX;uint8_t ui_gps_lamps=0;
v12::UpdateGate update_gate;
watch::Bootrom bootrom;
w12::PowerOff power_off;
bool fine_stop_pending=false;
bool ble_ui_off=false; // Explicit BLE-only OFF leaves independent LoRa policy alive.
bool lora_app_wanted=true; // Independent RX intent; a BLE fault cannot revoke it.
v12::ConsoleTicket ticket;
v12::ConsoleFrame response;
uint64_t last_nonce=0,update_completed_us=0;bool lora_diagnostic_response=false,rc9_diagnostic_response=false;
bool timing_diagnostic_response=false;uint32_t timing_after=0;
bool imu_diagnostic_response=false;
bool snapshot_diagnostic_response=false;
bool pps_diagnostic_response=false;uint32_t pps_after=0;
bool compact_control=false;bool shadow_diagnostic_response=false;bool dual_diagnostic_response=false;uint32_t dual_after=0,dual_parent_after=0;
bool fine_diagnostic_response=false;uint32_t fine_after=0;uint64_t fine_factory=0;
bool window_diagnostic_response=false,window_edge_response=false,window_late_response=false;uint32_t window_after=0;
struct CommandResult {uint64_t nonce=0,admitted_us=0;bool accepted=false;const char* action="STATUS";const char* reason="READ_ONLY";} last_command;
uint64_t ticks(){uint64_t t=0;return clock_reference_read(&t)?t:0;}
uint64_t micros(){const int64_t t=esp_timer_get_time();return t>0?uint64_t(t):0;}
#ifdef PTOB_G1_PPS_DIAGNOSTIC
v12::G1PpsDiagnostic production_pps_diagnostic;
// Complete an independent model snapshot before consuming queued physical PPS.
// Uncertain activation, later models and original expiry remain unscorable.
[[gnu::noinline]] void observe_production_pps_diagnostic(){
  const auto before20=ticks();const auto witness=v12::r2_status();const auto seen20=ticks();
  production_pps_diagnostic.observe(witness,before20,seen20,micros());
}
[[gnu::noinline]] void score_production_pps_diagnostic(const gnss_pps::Observation& edge){
  const auto ref=gnss_pps::reference();
  const auto score=production_pps_diagnostic.edge(edge.tick,edge.number,edge.map_bracket_ns,edge.mapped,
    {ref.rmc20,ref.second,ref.epoch,ref.fix&&ref.coherent>=3});
  const auto& m=score.map;const auto& r=score.row;
  const auto output_phase=v12::G1PpsDiagnostic::phase(score.utc_ns);
  const auto receiver_phase=score.map_valid?v12::G1PpsDiagnostic::phase(score.utc_ns-m.clock.output_correction_ns):0;
  const bool rate_known=m.clock.tick&&std::isfinite(m.clock.rate)&&std::abs(m.clock.rate)<=50000;
  const auto rate_mppb=rate_known?int64_t(std::llround(m.clock.rate*1000)):0;
  std::printf("W12_G1_PPS_SHADOW number=%" PRIu32 " edge20=%" PRIu64 " raw80=%" PRIu64 " enclosure_ns=%" PRIu32
    " map_valid=%u reason=%u reference=%u following=%u permission=%u session=%" PRIu32
    " root=%016" PRIx64 " root_boot=%016" PRIx64 " source=%" PRIu32 " train=%" PRIu32 " scope=%" PRIu32
    " model20=%" PRIu64 " activation_lo20=%" PRIu64 " known20=%" PRIu64 " until20=%" PRIu64 " permission20=%" PRIu64
    " epoch_ns=%" PRId64 " phase_left_ns=%" PRId64 " rate_mppb=%" PRId64 " rate_known=%u UTC_offset_ns=%" PRId64
    " relative_phase_ns=%" PRId32 " receiver_phase_ns=%" PRId32 " output_phase_ns=%" PRId32 " output_correction_ns=%" PRId32
    " GPS_epoch=%" PRIu32 " rmc20=%" PRIu64 " rmc_second=%" PRIu32
    " clock=PRODUCTION_G1_ACTUATOR association=EMPIRICAL_UNCALIBRATED RF_bound=UNKNOWN UTC_bound=UNKNOWN BLE_training=NONE\n",
    edge.number,edge.tick,edge.raw_extended,edge.map_bracket_ns,unsigned(score.map_valid),unsigned(r.reason),unsigned(r.reference),
    unsigned(r.following),unsigned(r.permission),r.session,m.root,m.boot,m.source,m.train,m.scope,m.clock.tick,m.lo,m.active,m.until,m.permission,
    m.clock.epoch,m.clock.phase,rate_mppb,unsigned(rate_known),m.clock.utc_offset,
    r.phase_ns,receiver_phase,output_phase,m.clock.output_correction_ns,ref.epoch,ref.rmc20,ref.second);
}
#endif
#ifdef V12_GPS_SHADOW_OBSERVER
// The large status snapshot must not remain in app_main's permanent frame
// while console/UI/PPS consumers run. Preserve the same availability bracket.
[[gnu::noinline]] void observe_gps_actuator(){
  const auto before20=ticks();const auto witness=v12::r2_status();const auto seen20=ticks();const auto observed_us=micros();
  const auto deadline20=[&](uint64_t until){return until>observed_us&&until-observed_us<UINT64_MAX/20&&before20<=UINT64_MAX-(until-observed_us)*20?before20+(until-observed_us)*20:before20;};
  v12::G1GpsShadow::Map map;map.clock=witness.g1_clock_model;map.root=witness.g1_clock_origin;
  map.boot=witness.root_boot;map.source=witness.source_epoch;map.train=witness.publication;map.scope=witness.g1_relative_quality.scope_generation;
  map.valid=v12::r2_clock_witness(witness);
  map.following=witness.following;map.until=deadline20(witness.g1_anchor_deadline_us);map.permission=deadline20(witness.g1_corrected_until_us);
  if(map.valid&&!map.following){const auto prior=gps_comparison.latest();if(prior&&prior->root==map.root&&prior->scope==map.scope){map.boot=prior->boot;map.source=prior->source;map.train=prior->train;}else map.valid=false;}
  gps_comparison.observe(map,before20,seen20,witness.g1_anchor_deadline_us,witness.g1_corrected_until_us);
  // Restore the existing one-shot L76K aid using this same authenticated
  // snapshot. The GNSS consumer checks freshness, uncertainty, original
  // permission and its TX deadline; all resulting PPS retain aided provenance.
  if(!update_gate.latched()&&witness.requested&&!witness.fault&&witness.following&&witness.group_member)
    gnss_pps::aid_time({true,witness.follower_utc_us,witness.follower_snapshot_us,witness.follower_received_us,
      witness.service_until_us,witness.root_identity,witness.root_boot,uint32_t(witness.g1_anchor_guard_us),witness.source_epoch,witness.publication},micros());
}
#endif
void pps(const gnss_pps::Observation& edge){
#ifdef V12_GPS_SHADOW_OBSERVER
  const auto ref=gnss_pps::reference();
  const auto score=gps_comparison.edge(edge.tick,edge.number,edge.map_bracket_ns,edge.mapped,{ref.rmc20,ref.second,ref.epoch,ref.fix&&ref.coherent>=3});
  const auto& m=score.map;const auto& r=score.row;
  std::printf("W12_GPS_PPS_SHADOW number=%" PRIu32 " edge20=%" PRIu64 " raw80=%" PRIu64 " enclosure_ns=%" PRIu32
    " reason=%u map_valid=%u reference=%u following=%u permission=%u session=%" PRIu32
    " root=%016" PRIx64 " root_boot=%016" PRIx64 " source=%" PRIu32 " train=%" PRIu32 " scope=%" PRIu32
    " model20=%" PRIu64 " activation_lo20=%" PRIu64 " known20=%" PRIu64 " until20=%" PRIu64
    " epoch_ns=%" PRId64 " phase_left_ns=%" PRId64 " rate_mppb=%" PRId64 " relative_ns=%" PRId64 " utc_ns=%" PRId64 " phase_ns=%" PRId32
    " GPS_epoch=%" PRIu32 " rmc20=%" PRIu64 " rmc_second=%" PRIu32
    " association=UNKNOWN calibration=UNQUALIFIED BLE_training=NONE aid_this_boot=%u prior_aid=UNKNOWN\n",
    edge.number,edge.tick,edge.raw_extended,edge.map_bracket_ns,unsigned(r.reason),unsigned(score.map_valid),unsigned(r.reference),unsigned(r.following),unsigned(r.permission),r.session,
    m.root,m.boot,m.source,m.train,m.scope,m.clock.tick,m.lo,m.active,m.until,m.clock.epoch,m.clock.phase,int64_t(std::llround(m.clock.rate*1000)),score.relative_ns,score.utc_ns,r.phase_ns,
    ref.epoch,ref.rmc20,ref.second,unsigned(gnss_pps::ble_aided()));
#elif defined(V12_R2_ENABLED)
  const auto followed=v12::r2_status();const auto comparison=v12::r2_shadow_pps(followed,edge.tick,ticks(),edge.mapped);
  std::printf("W12_R2_PPS_SHADOW number=%" PRIu32 " mapped20=%" PRIu64 " model_available20=%" PRIu64
    " root_identity=%016" PRIx64 " root_boot=%016" PRIx64 " source_epoch=%" PRIu32 " publication=%" PRIu32
    " BLE_prediction_valid=%u modulo_error_ns=%" PRId64 " association=UNKNOWN bias=UNKNOWN absolute_UTC=UNQUALIFIED BLE_training=NONE GNSS_aided_this_boot=%u\n",
    edge.number,edge.tick,followed.model_available20,followed.root_identity,followed.root_boot,followed.source_epoch,followed.publication,unsigned(comparison.valid),comparison.modulo_ns,unsigned(gnss_pps::ble_aided()));
  v12::r2_pps(edge.tick,ticks(),micros(),edge.mapped);
#ifdef PTOB_G1_PPS_DIAGNOSTIC
  score_production_pps_diagnostic(edge);
#endif
#endif
  if(physical_pps!=UINT32_MAX)++physical_pps;
  std::printf("W12_V12_PPS number=%" PRIu32 " physical_raw80=%" PRIu32 " raw_extended80=%" PRIu64
    " mapped20=%" PRIu64 " map_available20=%" PRIu64 " enclosure_ns=%" PRIu32
    " mapped=%u physical_bias=UNKNOWN independent_output=UNAVAILABLE BLE_training=NONE\n",
    edge.number,edge.capture,edge.raw_extended,edge.tick,edge.anchor_available,edge.map_bracket_ns,unsigned(edge.mapped));
}
[[gnu::noinline]] void lora_status_frame(uint64_t nonce,uint64_t begin){
 const auto next=ticket.issue(begin);v12::frame_begin(response,nonce,next,begin,factory_text,session,V12_SOURCE_REVISION,V12_BUILD_ID);
 const auto mesh=v12::r2_status();
  response.format("W12_R2_STATUS profile=%s enrollment_sha=%s self=3 client_capabilities=0 client_control=0 source=0 serving=0 group_id=%016" PRIx64 " key_epoch=%" PRIu32 " client_identity=%016" PRIx64 " following=%u requested=%u fault=%u pcfg=%08" PRIx32 "\n",V12_R2_PROFILE,V12_R2_ENROLLMENT_SHA,mesh.group_id,mesh.key_epoch,mesh.client_identity,unsigned(mesh.following),unsigned(mesh.requested),unsigned(mesh.fault),uint32_t(v12::rc7_provisional_config().id>>32));
 response.format("W12_V12_STATUS factory=%s source=%s build=%s session=%016" PRIx64 " GPS_inputs=0\n",factory_text,V12_SOURCE_REVISION,V12_BUILD_ID,session);
 if(snapshot_diagnostic_response)watchdual::snapshot_frame(response);else if(pps_diagnostic_response)watchdual::frame(response,pps_after);else if(shadow_diagnostic_response)watchshadow::detail(response);else if(imu_diagnostic_response)n30_display_imu_frame(response);else if(dual_diagnostic_response)n30_display_dual_frame(response,dual_after,dual_parent_after,begin);else if(rc9_diagnostic_response)n30_rc9_diagnostics(response);else if(window_diagnostic_response)n30_window_frame(response,window_edge_response,window_after,window_late_response);else if(fine_diagnostic_response)n30_fine_frame(response,fine_after,begin);else if(timing_diagnostic_response)n30_timing_frame(response,timing_after,begin);else {n30_lora_diagnostics(response);watch_lora_shadow_diagnostics(response);}
 response.format("W12_V12_COMMAND nonce=%016" PRIx64 " action=%s accepted=%u reason=%s admitted_us=%" PRIu64 " NVS=PRESERVED\n",last_command.nonce,last_command.action,unsigned(last_command.accepted),last_command.reason,last_command.admitted_us);
 if(!pps_diagnostic_response&&!snapshot_diagnostic_response)n30_display_status(response);
 v12::frame_submit(response);
}
[[gnu::noinline]] void status(uint64_t nonce,uint64_t begin){
  const uint64_t next=ticket.issue(begin);
  v12::frame_begin(response,nonce,next,begin,factory_text,session,V12_SOURCE_REVISION,V12_BUILD_ID);const auto s=v12::transport_status();
  [[maybe_unused]] const auto gps=gnss_pps::shadow_view(ticks());
  const auto log=v12::log_status();
  const auto lora=v12::lora_status();
  const auto direct=v12::direct_status();
  const auto tx=v12::diagnostic_tx_status();
  const auto wd=v12::fault_watchdog_status();
#ifdef V12_R2_ENABLED
  const auto mesh=v12::r2_status();
#if V12_R2_CONFIG == 13
  if(compact_control)watch::control_mesh(response,mesh,V12_R2_PROFILE,V12_R2_ENROLLMENT_SHA);
  else {
  response.format(

    "W12_R2_STATUS profile=%s enrollment_sha=%s self=%u mode=%u requested=%u scan=%u advertising=%u sync_pending=%u synced=%u connecting=%u connections=%"
    PRIu32
    " owner_busy=%u off_ack=%u fault=%u coordinator=%u root=%u standby=%u members=%u role=%u serving=%u following=%u source=%u boot_client=%u boot_client_attempted=%u boot_client_cancelled=%u group_member=%u group_id=%016"
    PRIx64 " key_epoch=%" PRIu32 " client_identity=%016" PRIx64 " joined_peer=%016" PRIx64 " joined_boot=%016" PRIx64 " join_attempts=%" PRIu32
    " join_accepts=%" PRIu32 " join_rejected=%" PRIu32 " join_busy=%" PRIu32
    " client_capabilities=%u client_control=%u g1_connection_owner_revision=3 g1_pending_disconnects=%" PRIu32 " g1_pending_link_teardowns=%" PRIu32
    " g1_cancel_calls=%" PRIu32 " g1_cancel_rc=%" PRId32 " g1_sdk_connect_pending=%u g1_last_disconnect_reason=%" PRId32 " g1_last_disconnect_at_us=%"
    PRIu64 " g1_discovery_diagnostic_revision=1 g1_adv_callbacks=%" PRIu32 " g1_adv_incomplete=%" PRIu32 " g1_adv_long=%" PRIu32 " g1_adv_nonrandom=%"
    PRIu32 " g1_discovery_checked=%" PRIu32 " g1_group_records=%" PRIu32 " g1_sdk_scan_active=%u g1_last_adv_at_us=%" PRIu64 " g1_last_group_id=%016"
    PRIx64 " g1_last_key_epoch=%" PRIu32 " g1_last_group_at_us=%" PRIu64 " root_boot=%016" PRIx64 " root_identity=%016" PRIx64 " source_epoch=%"
    PRIu32 " publication=%" PRIu32 " service_until_us=%" PRIu64
    " peer_mtu_min=%u precision_interval_units=%u precision_hz=%u schedule_descriptor=%016" PRIx64 " link_diagnostics_version=2 peer_losses=%" PRIu32
    " setup_retries=%" PRIu32 " last_api=%u last_api_rc=%" PRId32 " last_api_peer=%u last_api_at_us=%" PRIu64
    " link_mask=%u gatt_mask=%u first_error_api=%u first_error_rc=%" PRId32 " first_error_at_us=%" PRIu64 " scan_retry_deadline_us=%" PRIu64
    " adv_retry_deadline_us=%" PRIu64 " drops=%" PRIu32 " discoveries=%" PRIu32 " pa_reports=%" PRIu32 " p1_authenticated=%" PRIu32 " p1_refused=%"
    PRIu32 " api_errors=%" PRIu32 " deadline_exceeded=%u stop_generation=%" PRIu32 " stop_completed=%" PRIu32 " client_generation=%" PRIu32
    " client_request_id=%016" PRIx64 " client_pending=%u client_running=%u client_stopping=%u client_admitted_us=%" PRIu64
    " client_start_deadline_us=%" PRIu64 " client_started_us=%" PRIu64 " client_stop_requested_us=%" PRIu64 " client_stop_deadline_us=%" PRIu64
    " client_completed_us=%" PRIu64 " client_stop_generation=%" PRIu32 " client_stop_completed=%" PRIu32
    " client_deadline_exceeded=%u rx_shadow_version=1 rx_installed=%u rx_armed=%u rx_fault=%" PRIu32 " rx_calls=%" PRIu32 " rx_candidates=%" PRIu32
    " rx_matched=%" PRIu32 " rx_missed=%" PRIu32 " rx_ambiguous=%" PRIu32 " rx_overflow=%" PRIu32 " rx_epoch=%" PRIu32 " rx_peak=%" PRIu32
    " rx_hook_max_cycles=%" PRIu32 " host_stack_min_bytes=%" PRIu32 " host_stack_configured_bytes=%" PRIu32 " discipline_accepted=%" PRIu32
    " discipline_refused=%" PRIu32 " rms_ns=%" PRIu32 " hold_p99_ms=%" PRIu32 " hold_p99_samples=%" PRIu32
    " anchor_deadline_us=%" PRIu64 " anchor_guard_us=%" PRIu64 " refresh_needed=%u refresh_urgent=%u refresh_attempts=%" PRIu32
    " window_start_us=%" PRIu64 " window_closed_us=%" PRIu64 " window_max_owned_us=%" PRIu64 " windows=%" PRIu32 " window_misses=%" PRIu32
    " quiet_faults=%" PRIu32 " GR_authenticated=%" PRIu32 " GR_refused=%" PRIu32
    " rc7=2/%u/%u/%u rq7=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 " rc7_until=%" PRIu64 "/%" PRIu64 " rc7_delivery=%u rp=%016" PRIx64 "/%" PRIu32 "/%u/%" PRIu64 "/%" PRIu64 "/%u"
    " listening_percent=%u g1_rearm=%" PRIu32 " g1_join=%" PRIu32 "/%" PRIu32 " cal=%d/%u pcfg=%08" PRIx32
#ifdef V12_R2_RC7_TX_ESTIMATE_LAB
    " rs7=%08" PRIx32 "/%08" PRIx32 "/%08" PRIx32 " rcq=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%u"
#endif
    " path7=%s sel7=%u/%d/%d/%u"
    " roam_probe=1/%u/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32
    " roam_rx=1/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32
    " roam_try=1/%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%" PRIu32
    " roam_relays=1/%016" PRIx64 "/%016" PRIx64 "/%016" PRIx64
    " event_capture=SHADOW_ONLY precision=UNAVAILABLE RF_quiet=UNKNOWN WiFi=OFF PTS=OFF\n",
    V12_R2_PROFILE,V12_R2_ENROLLMENT_SHA,unsigned(mesh.self),unsigned(mesh.mode),unsigned(mesh.requested),unsigned(mesh.scan),unsigned(mesh.advertising),unsigned(mesh.sync_pending),unsigned(mesh.synced),unsigned(mesh.connecting),mesh.connections,unsigned(mesh.owner_busy),
    unsigned(mesh.off_ack),unsigned(mesh.fault),unsigned(mesh.coordinator),unsigned(mesh.root),unsigned(mesh.standby),unsigned(mesh.members),unsigned(mesh.role),unsigned(mesh.serving),unsigned(mesh.following),unsigned(mesh.source),unsigned(mesh.boot_client),unsigned(mesh.boot_client_attempted),
    unsigned(mesh.boot_client_cancelled),unsigned(mesh.group_member),mesh.group_id,mesh.key_epoch,mesh.client_identity,mesh.joined_peer,mesh.joined_boot,mesh.join_attempts,mesh.join_accepts,mesh.join_rejected,mesh.join_busy,unsigned(mesh.client_capabilities),
    unsigned(mesh.client_control),mesh.g1_pending_disconnects,mesh.g1_pending_link_teardowns,mesh.g1_cancel_calls,mesh.g1_cancel_rc,unsigned(mesh.g1_sdk_connect_pending),mesh.g1_last_disconnect_reason,mesh.g1_last_disconnect_at_us,mesh.g1_adv_callbacks,mesh.g1_adv_incomplete,mesh.g1_adv_long,mesh.g1_adv_nonrandom,
    mesh.g1_discovery_checked,mesh.g1_group_records,unsigned(mesh.g1_sdk_scan_active),mesh.g1_last_adv_at_us,mesh.g1_last_group_id,mesh.g1_last_key_epoch,mesh.g1_last_group_at_us,mesh.root_boot,mesh.root_identity,mesh.source_epoch,mesh.publication,mesh.service_until_us,
    unsigned(mesh.peer_mtu_min),unsigned(mesh.precision_interval_units),unsigned(mesh.precision_hz),mesh.schedule_descriptor,mesh.peer_losses,mesh.setup_retries,unsigned(mesh.last_api),mesh.last_api_rc,unsigned(mesh.last_api_peer),mesh.last_api_at_us,unsigned(mesh.link_mask),unsigned(mesh.gatt_mask),
    unsigned(mesh.first_error_api),mesh.first_error_rc,mesh.first_error_at_us,mesh.scan_retry_deadline_us,mesh.adv_retry_deadline_us,mesh.drops,mesh.discoveries,mesh.pa_reports,mesh.p1_authenticated,mesh.p1_refused,mesh.api_errors,unsigned(mesh.lease.deadline_exceeded),
    mesh.lease.stop_generation,mesh.lease.stop_completed,mesh.client.generation,mesh.client.request_id,unsigned(mesh.client.pending),unsigned(mesh.client.running),unsigned(mesh.client.stopping),mesh.client.admitted_us,mesh.client.start_deadline_us,mesh.client.started_us,mesh.client.stop_requested_us,mesh.client.stop_deadline_us,
    mesh.client.completed_us,mesh.client.stop_generation,mesh.client.stop_completed,unsigned(mesh.client.deadline_exceeded),unsigned(mesh.rx_capture.installed),unsigned(mesh.rx_capture.armed),mesh.rx_capture.fault,mesh.rx_capture.calls,mesh.rx_capture.candidates,mesh.rx_capture.matched,mesh.rx_capture.missed,mesh.rx_capture.ambiguous,
    mesh.rx_capture.overflow,mesh.rx_capture.epoch,mesh.rx_capture.peak,mesh.rx_capture.hook_max_cycles,mesh.host_stack_min_bytes,mesh.host_stack_configured_bytes,mesh.discipline_accepted,mesh.discipline_refused,mesh.rms_ns,mesh.hold_ms,mesh.hold_samples,mesh.g1_anchor_deadline_us,
    mesh.g1_anchor_guard_us,unsigned(mesh.g1_refresh_needed),unsigned(mesh.g1_refresh_urgent),mesh.g1_refresh_attempts,mesh.g1_window_start_us,mesh.g1_window_closed_us,mesh.g1_window_max_owned_us,mesh.g1_windows,mesh.g1_window_misses,mesh.g1_quiet_faults,mesh.g1_relay_authenticated,mesh.g1_relay_refused,unsigned(mesh.rc7_exclude_direct_gm),unsigned(mesh.rc7_bound),unsigned(mesh.rc7_depth),mesh.rc7_capabilities,mesh.rc7_requests,mesh.rc7_responses,mesh.rc7_pending,mesh.rc7_lease_until_us,mesh.rc7_renew_at_us,unsigned(mesh.rc7_delivery),mesh.rc_parent.target,mesh.rc_parent.generation,unsigned(mesh.rc_parent.state),mesh.rc_parent.deadline_us,mesh.rc_parent.completed_us,unsigned(mesh.rc_parent.relay),unsigned(mesh.g1_listening_percent),mesh.g1_recovery.rearms,mesh.rx,mesh.tx,int(mesh.g1_clock_model.output_correction_ns),unsigned(mesh.g1_clock_model.output_correction_ns!=0),uint32_t(v12::rc7_provisional_config().id>>32)
#ifdef V12_R2_RC7_TX_ESTIMATE_LAB
    ,mesh.rc7_server_flags,mesh.rc7_server_publication,mesh.rc7_server_admissions,mesh.rc7_admission_overlaps,mesh.rc7_quarantine_active,mesh.rc7_quarantine_timeouts,unsigned(mesh.g1_first_fault_site)
#endif
    ,mesh.rc7_path_hex,unsigned(mesh.g1_parent_entries),int(mesh.g1_parent_score),int(mesh.g1_parent_best),unsigned(mesh.g1_parent_reason)
    ,unsigned(mesh.standby_owned),mesh.standby_probes,mesh.standby_gm_ready,mesh.standby_relay_ready,mesh.standby_requests,mesh.standby_handoffs
    ,mesh.standby_gm_syncs,mesh.standby_relay_syncs,mesh.standby_gm_reports,mesh.standby_relay_reports,mesh.standby_gm_auth,mesh.standby_relay_auth
    ,mesh.standby_scheduled,mesh.standby_gm_attempts,mesh.standby_relay_attempts,mesh.standby_preferred_requests
    ,mesh.standby_relay_sampled[0],mesh.standby_relay_sampled[1],mesh.standby_relay_sampled[2]
    );
  }
#else
  response.format("W12_R2_STATUS profile=%s enrollment_sha=%s self=%u mode=%u requested=%u scan=%u advertising=%u sync_pending=%u synced=%u connecting=%u connections=%u owner_busy=%u off_ack=%u fault=%u active_used=%u"
    " ready=%u coordinator=%u root=%u standby=%u members=%u role=%u serving=%u following=%u source=%u clock_valid=%u follower_utc_us=%" PRIu64
    " boot_client=%u boot_client_attempted=%u boot_client_cancelled=%u"
    " group_member=%u group_id=%016" PRIx64 " key_epoch=%" PRIu32 " client_identity=%016" PRIx64 " joined_peer=%016" PRIx64 " joined_boot=%016" PRIx64 " join_attempts=%" PRIu32 " join_accepts=%" PRIu32 " join_rejected=%" PRIu32 " join_busy=%" PRIu32 " client_capabilities=%u client_control=%u"
    " g1_connection_owner_revision=3 g1_pending_disconnects=%" PRIu32 " g1_pending_link_teardowns=%" PRIu32 " g1_cancel_calls=%" PRIu32 " g1_cancel_rc=%" PRId32 " g1_sdk_connect_pending=%u g1_last_disconnect_reason=%" PRId32 " g1_last_disconnect_at_us=%" PRIu64
    " g1_discovery_diagnostic_revision=1 g1_adv_callbacks=%" PRIu32 " g1_adv_incomplete=%" PRIu32 " g1_adv_long=%" PRIu32 " g1_adv_nonrandom=%" PRIu32 " g1_discovery_checked=%" PRIu32 " g1_group_records=%" PRIu32 " g1_sdk_scan_active=%u g1_last_adv_at_us=%" PRIu64 " g1_last_group_id=%016" PRIx64 " g1_last_key_epoch=%" PRIu32 " g1_last_group_at_us=%" PRIu64
    " root_boot=%016" PRIx64 " root_identity=%016" PRIx64 " source_epoch=%" PRIu32 " publication=%" PRIu32 " service_until_us=%" PRIu64 " peer_mtu_min=%u"
    " precision_interval_units=%u precision_hz=%u schedule_descriptor=%016" PRIx64
    " link_diagnostics_version=2 peer_losses=%" PRIu32 " setup_retries=%" PRIu32 " last_api=%u last_api_rc=%" PRId32 " last_api_peer=%u last_api_at_us=%" PRIu64 " link_mask=%u gatt_mask=%u"
    " first_error_api=%u first_error_rc=%" PRId32 " first_error_at_us=%" PRIu64 " scan_retry_deadline_us=%" PRIu64 " adv_retry_deadline_us=%" PRIu64
    " rx=%" PRIu32 " tx=%" PRIu32 " authenticated=%" PRIu32 " hellos=%" PRIu32 " rejected=%" PRIu32 " drops=%" PRIu32 " discoveries=%" PRIu32 " pa_reports=%" PRIu32 " p1_authenticated=%" PRIu32 " p1_refused=%" PRIu32 " api_errors=%" PRIu32
    " generation=%" PRIu32 " request_id=%016" PRIx64 " admitted_us=%" PRIu64 " deadline_us=%" PRIu64 " started_us=%" PRIu64 " completed_us=%" PRIu64 " close_deadline_us=%" PRIu64 " worker_max_us=%" PRIu64 " deadline_exceeded=%u stop_generation=%" PRIu32 " stop_completed=%" PRIu32
    " client_generation=%" PRIu32 " client_request_id=%016" PRIx64 " client_pending=%u client_running=%u client_stopping=%u client_admitted_us=%" PRIu64 " client_start_deadline_us=%" PRIu64 " client_started_us=%" PRIu64 " client_stop_requested_us=%" PRIu64 " client_stop_deadline_us=%" PRIu64 " client_completed_us=%" PRIu64 " client_stop_generation=%" PRIu32 " client_stop_completed=%" PRIu32 " client_deadline_exceeded=%u"
    " rx_shadow_version=1 rx_installed=%u rx_armed=%u rx_fault=%" PRIu32 " rx_calls=%" PRIu32 " rx_candidates=%" PRIu32 " rx_matched=%" PRIu32 " rx_missed=%" PRIu32 " rx_ambiguous=%" PRIu32 " rx_overflow=%" PRIu32 " rx_epoch=%" PRIu32 " rx_peak=%" PRIu32 " rx_hook_max_cycles=%" PRIu32
    " rx_aux_calls=%" PRIu32 " rx_aux_in_rx=%" PRIu32 " rx_aux_armed=%" PRIu32 " rx_reason=%" PRIu32 " rx_first=%" PRIu32 " rx_index=%" PRIu32 " rx_control=%" PRIu32 " rx_status=%" PRIu32 " rx_header=%" PRIu32 " rx_offset=%" PRIu32
    " host_stack_min_bytes=%" PRIu32 " host_stack_configured_bytes=%" PRIu32
    " discipline_accepted=%" PRIu32 " discipline_refused=%" PRIu32 " rms_ns=%" PRIu32 " trim_mppb=%" PRId32 " hold_p99_ms=%" PRIu32 " hold_p99_samples=%" PRIu32
    " g1_passive_revision=1 anchor_deadline_us=%" PRIu64 " anchor_guard_us=%" PRIu64 " refresh_needed=%u refresh_urgent=%u refresh_attempts=%" PRIu32
    " window_start_us=%" PRIu64 " window_closed_us=%" PRIu64 " window_max_owned_us=%" PRIu64 " windows=%" PRIu32 " window_misses=%" PRIu32 " quiet_faults=%" PRIu32 " GR_authenticated=%" PRIu32 " GR_refused=%" PRIu32
    " freshness=P1_UNKNOWN event_capture=SHADOW_ONLY precision=UNAVAILABLE PPS_UTC=UNKNOWN RF_quiet=UNKNOWN WiFi=OFF PTS=OFF\n",
    V12_R2_PROFILE,V12_R2_ENROLLMENT_SHA,unsigned(mesh.self),unsigned(mesh.mode),unsigned(mesh.requested),unsigned(mesh.scan),unsigned(mesh.advertising),unsigned(mesh.sync_pending),unsigned(mesh.synced),unsigned(mesh.connecting),mesh.connections,unsigned(mesh.owner_busy),unsigned(mesh.off_ack),unsigned(mesh.fault),unsigned(mesh.active_used),
    unsigned(mesh.ready),unsigned(mesh.coordinator),unsigned(mesh.root),unsigned(mesh.standby),unsigned(mesh.members),unsigned(mesh.role),unsigned(mesh.serving),unsigned(mesh.following),unsigned(mesh.source),unsigned(mesh.clock_valid),mesh.follower_utc_us,
    unsigned(mesh.boot_client),unsigned(mesh.boot_client_attempted),unsigned(mesh.boot_client_cancelled),unsigned(mesh.group_member),mesh.group_id,mesh.key_epoch,mesh.client_identity,mesh.joined_peer,mesh.joined_boot,mesh.join_attempts,mesh.join_accepts,mesh.join_rejected,mesh.join_busy,unsigned(mesh.client_capabilities),unsigned(mesh.client_control),mesh.g1_pending_disconnects,mesh.g1_pending_link_teardowns,mesh.g1_cancel_calls,mesh.g1_cancel_rc,unsigned(mesh.g1_sdk_connect_pending),mesh.g1_last_disconnect_reason,mesh.g1_last_disconnect_at_us,mesh.g1_adv_callbacks,mesh.g1_adv_incomplete,mesh.g1_adv_long,mesh.g1_adv_nonrandom,mesh.g1_discovery_checked,mesh.g1_group_records,unsigned(mesh.g1_sdk_scan_active),mesh.g1_last_adv_at_us,mesh.g1_last_group_id,mesh.g1_last_key_epoch,mesh.g1_last_group_at_us,mesh.root_boot,mesh.root_identity,mesh.source_epoch,mesh.publication,mesh.service_until_us,unsigned(mesh.peer_mtu_min),
    unsigned(mesh.precision_interval_units),unsigned(mesh.precision_hz),mesh.schedule_descriptor,
    mesh.peer_losses,mesh.setup_retries,unsigned(mesh.last_api),mesh.last_api_rc,unsigned(mesh.last_api_peer),mesh.last_api_at_us,unsigned(mesh.link_mask),unsigned(mesh.gatt_mask),unsigned(mesh.first_error_api),mesh.first_error_rc,mesh.first_error_at_us,mesh.scan_retry_deadline_us,mesh.adv_retry_deadline_us,
    mesh.rx,mesh.tx,mesh.authenticated,mesh.hellos,mesh.rejected,mesh.drops,mesh.discoveries,mesh.pa_reports,mesh.p1_authenticated,mesh.p1_refused,mesh.api_errors,
    mesh.lease.generation,mesh.lease.request_id,mesh.lease.admitted_us,mesh.lease.deadline_us,mesh.lease.started_us,mesh.lease.completed_us,mesh.close_deadline_us,mesh.worker_max_us,unsigned(mesh.lease.deadline_exceeded),mesh.lease.stop_generation,mesh.lease.stop_completed,
    mesh.client.generation,mesh.client.request_id,unsigned(mesh.client.pending),unsigned(mesh.client.running),unsigned(mesh.client.stopping),mesh.client.admitted_us,mesh.client.start_deadline_us,mesh.client.started_us,mesh.client.stop_requested_us,mesh.client.stop_deadline_us,mesh.client.completed_us,mesh.client.stop_generation,mesh.client.stop_completed,unsigned(mesh.client.deadline_exceeded),
    unsigned(mesh.rx_capture.installed),unsigned(mesh.rx_capture.armed),mesh.rx_capture.fault,mesh.rx_capture.calls,mesh.rx_capture.candidates,mesh.rx_capture.matched,mesh.rx_capture.missed,mesh.rx_capture.ambiguous,mesh.rx_capture.overflow,mesh.rx_capture.epoch,mesh.rx_capture.peak,mesh.rx_capture.hook_max_cycles,
    mesh.rx_capture.aux_calls,mesh.rx_capture.aux_in_rx,mesh.rx_capture.aux_armed,mesh.rx_capture.reason,mesh.rx_capture.first,mesh.rx_capture.index,
    mesh.rx_capture.control,mesh.rx_capture.status,mesh.rx_capture.header,mesh.rx_capture.offset,
    mesh.host_stack_min_bytes,mesh.host_stack_configured_bytes,
    mesh.discipline_accepted,mesh.discipline_refused,mesh.rms_ns,mesh.trim_mppb,mesh.hold_ms,mesh.hold_samples,mesh.g1_anchor_deadline_us,mesh.g1_anchor_guard_us,unsigned(mesh.g1_refresh_needed),unsigned(mesh.g1_refresh_urgent),mesh.g1_refresh_attempts,mesh.g1_window_start_us,mesh.g1_window_closed_us,mesh.g1_window_max_owned_us,mesh.g1_windows,mesh.g1_window_misses,mesh.g1_quiet_faults,mesh.g1_relay_authenticated,mesh.g1_relay_refused);
#endif
#endif
#if defined(V12_R2_ENABLED) && V12_R2_CONFIG == 13
  response.format("W12_V12_STATUS factory=%s session=%016" PRIx64 " source=%s build=%s monotonic_us=%" PRIu64
    " lifecycle=%u requested=%u scan=%u pending=%u sync=%u host_busy=%u command_pending=%u off_ack=%u host_ready=%u GPS_inputs=%u queue_drops=%" PRIu32 " oversize=%" PRIu32 " api_errors=%" PRIu32 " lease_faults=%" PRIu32
    " rx_generation=%" PRIu32 " rx_id=%016" PRIx64 " rx_admitted_us=%" PRIu64 " rx_deadline_us=%" PRIu64 " rx_started_us=%" PRIu64 " rx_completed_us=%" PRIu64
    " rx_stop_generation=%" PRIu32 " rx_stop_completed=%" PRIu32 " rx_deadline_exceeded=%u"
    " heap_free=%u main_stack_free_words=%u ui_page=%u ui_ready=%u ui_valid=%u ui_utc=%" PRIu32 " ui_state=%s ui_follow=%s"
    " ui_hold_percentile=%u ui_hold_ms=%" PRIu32 " ui_hold_samples=%" PRIu32 " ui_rms_ns=%" PRIu32
    " authority=NONE precision=UNAVAILABLE WiFi=OFF PTS=OFF\n",
    factory_text,session,V12_SOURCE_REVISION,V12_BUILD_ID,begin,unsigned(s.client.state),unsigned(s.radio_requested),unsigned(s.client.scan),unsigned(s.client.pending),unsigned(s.client.synced),unsigned(s.host_work_busy),unsigned(s.command_pending),unsigned(s.off_acknowledged),unsigned(s.host_ready),unsigned(gps_ready),s.queue_drops,s.oversize,s.api_errors,s.client.faults,
    s.lease.generation,s.lease.request_id,s.lease.admitted_us,s.lease.deadline_us,s.lease.started_us,s.lease.completed_us,s.lease.stop_generation,s.lease.stop_completed,unsigned(s.lease.deadline_exceeded),
    unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),unsigned(uxTaskGetStackHighWaterMark(nullptr)),unsigned(page),unsigned(ui_ready),unsigned(ui_valid),ui_utc,ui_state,ui_follow,ui_hold_percentile,ui_hold_ms,ui_hold_samples,ui_rms_ns);
#else
  response.format("W12_V12_STATUS factory=%s session=%016" PRIx64 " source=%s build=%s monotonic_us=%" PRIu64 " mode=%u lifecycle=%u"
    " requested=%u scan=%u pending=%u sync=%u host_busy=%u command_pending=%u off_ack=%u cycle=%" PRIu32 " callbacks=%" PRIu32
    " incomplete=%" PRIu32 " oversize=%" PRIu32 " late=%" PRIu32 " queue_drops=%" PRIu32
    " queue_peak=%" PRIu32 " api_errors=%" PRIu32 " api_max_us=%" PRIu64
    " lease_faults=%" PRIu32 " host_ready=%u GPS_inputs=%u GPS_coarse=%u GPS_PPS=%" PRIu32
    " heap_free=%u heap_min=%u main_stack_free_words=%u console_bytes=%" PRIu64
    " console_work_us=%" PRIu64 " console_max_us=%" PRIu32 " commands_rejected=%" PRIu32
    " rx_generation=%" PRIu32 " rx_id=%016" PRIx64 " rx_admitted_us=%" PRIu64 " rx_deadline_us=%" PRIu64
    " rx_started_us=%" PRIu64 " rx_completed_us=%" PRIu64 " rx_stop_generation=%" PRIu32 " rx_stop_completed=%" PRIu32 " rx_deadline_exceeded=%u"
    " timestamp=TASK_DIAGNOSTIC physical_capture=UNSUPPORTED event_counter=UNSUPPORTED"
    " payload_binding=UNSUPPORTED phase=UNSUPPORTED RF_listening=UNKNOWN RF_quiet=UNKNOWN"
    " authority=NONE precision=UNAVAILABLE LoRa_transport=SEPARATE WiFi=OFF PTS=OFF"
    " ui_page=%u ui_ready=%u ui_valid=%u ui_utc=%" PRIu32 " ui_state=%s ui_follow=%s"
    " ui_hold_percentile=%u ui_hold_ms=%" PRIu32 " ui_hold_samples=%" PRIu32 " ui_rms_ns=%" PRIu32 "\n",
    factory_text,session,V12_SOURCE_REVISION,V12_BUILD_ID,begin,unsigned(s.client.mode),unsigned(s.client.state),
    unsigned(s.radio_requested),unsigned(s.client.scan),unsigned(s.client.pending),unsigned(s.client.synced),unsigned(s.host_work_busy),unsigned(s.command_pending),unsigned(s.off_acknowledged),
    s.client.cycle,s.reports,s.incomplete,s.oversize,s.late,s.queue_drops,s.queue_peak,s.api_errors,s.max_api_us,
    s.client.faults,unsigned(s.host_ready),unsigned(gps_ready),unsigned(gps.valid),physical_pps,
    unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),unsigned(heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL)),
    unsigned(uxTaskGetStackHighWaterMark(nullptr)),console_bytes,console_work,console_max_us,commands_rejected,s.lease.generation,s.lease.request_id,s.lease.admitted_us,s.lease.deadline_us,
    s.lease.started_us,s.lease.completed_us,s.lease.stop_generation,s.lease.stop_completed,unsigned(s.lease.deadline_exceeded),
    unsigned(page),unsigned(ui_ready),unsigned(ui_valid),ui_utc,ui_state,ui_follow,ui_hold_percentile,ui_hold_ms,ui_hold_samples,ui_rms_ns);
#endif
  const uint64_t work=micros()-begin;console_work+=work;
  if(work>console_max_us)console_max_us=uint32_t(work);
  // These peripherals are absent/disabled in this target. Compact literal
  // rows reserve the display row within the unchanged shared whole-frame cap.
  response.format("W12_V12_GPS inputs=0 coarse=0 PPS=0 GPS=SHADOW_ONLY\n");
  response.format("W12_V12_LORA_STATUS enabled=%u initialized=%u failed=%u requested=%u worker_busy=%u off_ack=%u errors=%" PRIu32 " generation=%" PRIu32 " acknowledged_generation=%" PRIu32 " off_proof=%u cleanup_fault=%u TX=OFF\n",
    unsigned(lora.enabled),unsigned(lora.initialized),unsigned(lora.failed),unsigned(lora.requested),unsigned(lora.worker_busy),unsigned(lora.off_acknowledged),lora.radio_errors,lora.request_generation,lora.off_ack_generation,n30_lora_off_proof(),unsigned(n30_lora_cleanup_fault()));
  const auto public_status=v12::public_observer_status();const auto& p=public_status.records;
#if defined(V12_R2_ENABLED) && V12_R2_CONFIG == 13
  response.format("W12_V12_PUBLIC malformed=%" PRIu32 " invalid_signature=%" PRIu32 " authenticated=%" PRIu32 " queue_drops=%" PRIu32
    " usable_precision=0 trust_provisioned=0 delivered_output=UNAVAILABLE\n",
    p.malformed,p.invalid_signature,p.authenticated,public_status.drops);
#else
  response.format("W12_V12_PUBLIC malformed=%" PRIu32 " no_trusted_key=%" PRIu32 " invalid_signature=%" PRIu32
    " authenticated=%" PRIu32 " cold_freshness_unknown=%" PRIu32 " missing_parent=%" PRIu32
    " timing_no_capture=%" PRIu32 " work_max_us=%" PRIu64 " queue_drops=%" PRIu32 " queue_peak=%" PRIu32
    " usable_precision=0 trust_provisioned=0 delivered_output=UNAVAILABLE\n",
    p.malformed,p.no_trusted_key,p.invalid_signature,p.authenticated,p.freshness_unknown,p.missing_parent,p.timing_no_capture,
    public_status.work_max_us,public_status.drops,public_status.peak);
#endif
  response.format("W12_V12_CONSOLE dropped=%" PRIu32 " truncated=%" PRIu32 " isr_refused=%" PRIu32
    " peak=%" PRIu32 " transmitted_bytes=%" PRIu64 " write_errors=%" PRIu32
    " enqueue_work_us=%" PRIu64 " enqueue_max_us=%" PRIu32 " TX_timeout_ticks=0"
    " suppressed_no_capture=%" PRIu64 " expired=%" PRIu32 " frame_drops=%" PRIu32 " capture_id=%016" PRIx64
    " capture_active=%u capture_deadline_us=%" PRIu64 " log_sequence=%" PRIu64 " counter_exhausted=%u"
    " observer_effect=UNMEASURED coverage=%s\n",log.dropped,log.truncated,log.isr_refused,log.peak,
    log.transmitted,log.write_errors,log.enqueue_work_us,log.enqueue_max_us,log.suppressed_no_capture,log.expired,log.frame_drops,
    log.capture_id,unsigned(log.capture_active),log.capture_deadline_us,log.log_sequence,unsigned(log.counter_exhausted),
    (log.dropped||log.truncated||log.isr_refused)?"HISTORICAL_INCOMPLETE":"TASK_QUEUE_ONLY");
#if defined(V12_R2_ENABLED) && V12_R2_CONFIG == 13
  response.format("W12_V12_DIRECT stage=%u incarnation=%" PRIu32 " handle=%u encrypted=%u confirmed=%u"
    " api_errors=%" PRIu32 " crypto_errors=%" PRIu32 " queue_drops=%" PRIu32 " GM_eligible=0 authority=NONE\n",
    unsigned(direct.stage),direct.incarnation,unsigned(direct.handle),unsigned(direct.encrypted),unsigned(direct.confirmed),direct.api_errors,direct.crypto_errors,direct.queue_drops);
#else
  response.format("W12_V12_DIRECT stage=%u role=%u incarnation=%" PRIu32 " handle=%u mtu=%u credentials=%u"
    " encrypted=%u confirmed=%u refusals=%" PRIu32 " api_errors=%" PRIu32 " queue_drops=%" PRIu32
    " queue_peak=%" PRIu32 " crypto_errors=%" PRIu32 " crypto_max_us=%" PRIu64 " control_refused=%" PRIu32
    " grants_verified=%" PRIu32 " grant_freshness_unknown=%" PRIu32
    " GM_eligible=0 timing_key_registration=UNAVAILABLE source=UNKNOWN authority=NONE\n",
    unsigned(direct.stage),unsigned(direct.role),direct.incarnation,unsigned(direct.handle),unsigned(direct.mtu),unsigned(direct.credentials),
    unsigned(direct.encrypted),unsigned(direct.confirmed),direct.refusals,direct.api_errors,direct.queue_drops,direct.queue_peak,
    direct.crypto_errors,direct.crypto_max_us,direct.control_refused,direct.grant_verified,direct.grant_freshness_unknown);
#endif
#if defined(V12_R2_ENABLED) && V12_R2_CONFIG == 13
  response.format("W12_V12_DIAGNOSTIC_TX requested=%u periodic=%u discovery=%u fault=%u api_errors=%" PRIu32
    " pending=%u owner_busy=%u off_ack=%u generation=%" PRIu32 " request_id=%016" PRIx64
    " admitted_us=%" PRIu64 " deadline_us=%" PRIu64 " started_us=%" PRIu64 " completed_us=%" PRIu64
    " stop_generation=%" PRIu32 " stop_completed=%" PRIu32 " deadline_exceeded=%u"
    " selected_tx_power_dbm=%d selected_power_available=%u RF=UNQUALIFIED authority=NONE\n",
    unsigned(tx.requested),unsigned(tx.periodic),unsigned(tx.discovery),unsigned(tx.fault),tx.api_errors,unsigned(tx.lease.pending),unsigned(tx.owner_busy),unsigned(tx.off_acknowledged),tx.lease.generation,tx.lease.request_id,
    tx.lease.admitted_us,tx.lease.deadline_us,tx.lease.started_us,tx.lease.completed_us,tx.lease.stop_generation,tx.lease.stop_completed,unsigned(tx.lease.deadline_exceeded),int(tx.selected_tx_power),unsigned(tx.selected_power_available));
#else
  response.format("W12_V12_DIAGNOSTIC_TX requested=%u periodic=%u discovery=%u fault=%u bytes=%u"
    " api_errors=%" PRIu32 " completed=%" PRIu32 " PA_us=31250 discovery_us=31250+advDelay"
    " run=%" PRIu32 " pending=%u owner_busy=%u off_ack=%u generation=%" PRIu32 " request_id=%016" PRIx64
    " admitted_us=%" PRIu64 " deadline_us=%" PRIu64 " started_us=%" PRIu64 " completed_us=%" PRIu64
    " stop_generation=%" PRIu32 " stop_completed=%" PRIu32 " deadline_exceeded=%u"
    " requested_tx_power_dbm=0 selected_tx_power_dbm=%d selected_power_available=%u public_address_available=%u public_address_le=%02x%02x%02x%02x%02x%02x"
    " primary_phy=1 secondary_phy=1 sid=0 PA_interval=25 discovery_interval=50"
    " completion_reason_available=%u completion_reason=%d reported_completed_events=%u completed_events_available=%u"
    " controller_reports=NOT_RF_EMISSION"
    " diagnostic_kinds=F0/F1 single_PDU=UNPROVEN phase=UNSUPPORTED physical_capture=UNAVAILABLE authority=NONE\n",
    unsigned(tx.requested),unsigned(tx.periodic),unsigned(tx.discovery),unsigned(tx.fault),unsigned(tx.bytes),tx.api_errors,tx.completed,tx.run,unsigned(tx.lease.pending),unsigned(tx.owner_busy),unsigned(tx.off_acknowledged),
    tx.lease.generation,tx.lease.request_id,tx.lease.admitted_us,tx.lease.deadline_us,tx.lease.started_us,tx.lease.completed_us,
    tx.lease.stop_generation,tx.lease.stop_completed,unsigned(tx.lease.deadline_exceeded),
    int(tx.selected_tx_power),unsigned(tx.selected_power_available),unsigned(tx.public_address_available),tx.public_address_le[0],tx.public_address_le[1],tx.public_address_le[2],tx.public_address_le[3],tx.public_address_le[4],tx.public_address_le[5],
    unsigned(tx.completion_reason_available),tx.completion_reason,unsigned(tx.reported_completed_events),unsigned(tx.completed_events_available));
#endif
  response.format("W12_V12_COMMAND nonce=%016" PRIx64 " action=%s accepted=%u reason=%s admitted_us=%" PRIu64
    " update_stage=%u update_deadline_us=%" PRIu64 " update_completed_us=%" PRIu64
    " application_drained=%u wd=%u/%08" PRIx32 "/%" PRIu64 "/%" PRIu64 "/%08" PRIx32 "/%" PRIu32
    "/%016" PRIx64 "/%" PRIu64 "/%u/%" PRId32 " wdpin=%016" PRIx64 "/%u/%u wdtest=%u"
#if defined(V12_R2_ENABLED) && V12_R2_CONFIG == 13
    " um=%u/%u/%u uii=%u/%u/%u"
#endif
    " physical_quiet=UNKNOWN NVS=PRESERVED\n",
    last_command.nonce,last_command.action,unsigned(last_command.accepted),last_command.reason,last_command.admitted_us,
    unsigned(update_gate.stage),update_gate.deadline,update_completed_us,unsigned(update_gate.stage==v12::UpdateStage::Ready),
    unsigned(wd.enabled),wd.mask,wd.since_us,wd.elapsed_us,wd.previous_mask,wd.restarts,wd.previous_boot,
    wd.previous_elapsed_us,unsigned(wd.previous_api),wd.previous_rc,wd.parent,unsigned(wd.parent_relay),unsigned(wd.parent_pending),unsigned(wd.test)
#if defined(V12_R2_ENABLED) && V12_R2_CONFIG == 13
    ,unsigned(mesh.rc7_relay_only),unsigned(mesh.rc7_relay_only_requested),unsigned(mesh.rc7_upstream_mode_pending),unsigned(ui_subus),unsigned(ui_gps_present),unsigned(ui_gps_lamps)
#endif
    );
  if(compact_control)watch::display_control(response);else n30_display_status(response);
  v12::frame_submit(response);
}
void respond_status(uint64_t nonce,uint64_t begin){if(snapshot_diagnostic_response||pps_diagnostic_response||shadow_diagnostic_response||imu_diagnostic_response||dual_diagnostic_response||rc9_diagnostic_response||lora_diagnostic_response||timing_diagnostic_response||fine_diagnostic_response||window_diagnostic_response)lora_status_frame(nonce,begin);else status(nonce,begin);}
[[gnu::noinline]] void ui(){
  if(!ui_ready||!ui_input)return;
  const auto s=v12::transport_status();const auto gps=gnss_pps::shadow_view(ticks());
  auto& state=ui_input->state;new(&state) DisplayState;state.page=page;state.unit_label=v12::native_device_binding()->label;
  state.role="V12 UNQUAL";state.basic_profile=true;state.ble_rx_enabled=s.radio_requested;
  state.scan=s.client.scan;state.basic_callbacks=s.reports;state.basic_queue_drops=s.queue_drops;
#ifdef V12_R2_ENABLED
  auto& mesh=ui_input->mesh;new(&mesh) v12::R2Status(v12::r2_status());
  state.ble_rx_enabled=mesh.requested;state.scan=mesh.scan;state.basic_callbacks=mesh.rx+mesh.pa_reports;state.basic_queue_drops=mesh.drops;
#endif
  state.basic_malformed=s.incomplete+s.oversize;state.no_stamp=s.reports;
  state.gps_inputs=gps_ready;state.gps_valid=gps.valid;state.gps_qualified=false;
  state.gps_pps_age_ms=gps.pps_age_ticks==UINT64_MAX?UINT32_MAX:uint32_t(gps.pps_age_ticks/20000);
  state.gps_rmc_age_ms=gps.rmc_age_ticks==UINT64_MAX?UINT32_MAX:uint32_t(gps.rmc_age_ticks/20000);
  state.gps_raw_rms_ns=gps.raw_rms_ns;state.gps_mapped_rms_ns=gps.mapped_rms_ns;
  state.gps_map_enclosure_ns=gps.map_bracket_ns;
  // C3 corner lamps: top physical PPS, middle checksum-valid GPS packets,
  // bottom fresh RMC fix. BLE clock quality and GNSS shadow stay separate.
  const auto indicator_tick=ticks();
  const auto activity=gnss_pps::activity(indicator_tick);
  state.pps_blink=gps_ready&&activity.pps20&&indicator_tick>=activity.pps20&&indicator_tick-activity.pps20<14000000;
  state.d1_rx=gps_ready&&activity.packet20&&indicator_tick>=activity.packet20&&indicator_tick-activity.packet20<14000000;
  state.d2_rx=gps_ready&&activity.fix;
  ui_gps_lamps=uint8_t((state.pps_blink?1:0)|(state.d1_rx?2:0)|(state.d2_rx?4:0));
#ifdef V12_GPS_SHADOW_OBSERVER
  const auto comparison=gps_comparison.view();state.gps_compare=true;state.gps_compare_samples=comparison.samples;
  state.gps_compare_mean_ns=comparison.mean_ns;state.gps_compare_rms_ns=comparison.rms_ns;state.gps_compare_max_ns=comparison.max_ns;
  state.gps_compare_fresh=comparison.reason==v12::G1GpsShadow::Ok&&comparison.last20&&indicator_tick>=comparison.last20&&indicator_tick-comparison.last20<40000000;
#endif
  // The local coarse GPS display never becomes V12 precision/source authority.
  if(gps.valid){state.valid=true;state.utc=uint32_t(gps.ns/1000000000LL);
    state.timing_source=DisplayState::Gps;state.gps_source=true;}
#ifdef V12_R2_ENABLED
  dashboard.apply(state,mesh);
#if V12_R2_CONFIG == 13
  const auto now_us=micros();
  const auto until_us=std::min(mesh.g1_anchor_deadline_us,mesh.g1_corrected_until_us);
  const auto until20=until_us>now_us&&until_us-now_us<(UINT64_MAX-indicator_tick)/20?
    indicator_tick+(until_us-now_us)*20:indicator_tick;
  indicator_model.quality(mesh.g1_relative_quality,mesh.g1_clock_model,state.r2_relative_lock,until20);
  const auto radio=v12::r2_activity();
  const auto lamps=indicator_model.update(indicator_tick,radio.rx,radio.tx,
    radio.requested&&!radio.fault&&!radio.mode_pending,radio.tx_armed,
    activity.packet20,activity.pps20,activity.fix);
  state.pps_blink=lamps.pps;state.d1_rx=lamps.rx;state.d2_rx=lamps.tx;
  state.r2_relative_lock=state.r2_relative_lock&&lamps.subus;
  if(!state.r2_relative_lock&&!std::strcmp(state.role,"LOCK_EST"))state.role="FOLLOW";
  ui_subus=lamps.subus;ui_gps_present=false;
  ui_gps_lamps=0;
#endif
#endif
  std::snprintf(ui_follow,sizeof ui_follow,"%s",state.followed_clock);
  for(auto& ch:ui_follow)if(ch==' ')ch='_'; // Console V3 fields remain single tokens; the OLED keeps spaces.
  ui_state=state.role;ui_utc=state.utc;ui_valid=state.valid;
  ui_hold_percentile=state.hold_percentile;ui_hold_ms=state.hold_1us_ms;ui_hold_samples=state.hold_trials;
  ui_rms_ns=state.rms_ns;
#if defined(V12_R2_ENABLED) && V12_R2_CONFIG == 13
  if(v12::log_status().capture_active){
    const auto begin=micros();
    const int n=v12::g1_emit_ui_budget([](const char* format,auto... args){return std::printf(format,args...);},
      mesh,begin,state.role,state.rms_ns,state.hold_1us_ms,state.r2_relative_lock,dashboard.settlement_pending(),state.r2_lock_seconds);
    if(n>0)console_bytes+=unsigned(n);
    const auto work=micros()-begin;console_work+=work;if(work>console_max_us)console_max_us=uint32_t(work);
  }
#endif
  n30_display_publish(mesh,state,micros(),ble_ui_off);
}
void stop_all(){
  watch::radio_watchdog_ble_enabled(false);
  if(update_gate.latched()||power_off.requested())watch::radio_journal_stop();
  watchshadow::stop();
  ble_ui_off=true;
  (void)v12::transport_watch_ble_request(false,micros());
  lora_app_wanted=false;
  // The host still reads the production clock while draining its RX hook.
  // WINDOW stop also stops that clock, so defer both until consumers close.
  fine_stop_pending=n30_fine_backend_selected();
  if(!fine_stop_pending){n30_window_stop();n30_fine_stop();}
  n30_timing_stop();
  v12::fault_watchdog_sync_progress(false,0);
#ifdef V12_R2_ENABLED
  v12::r2_stop();
#endif
  v12::transport_watch_ble_stop_aux();v12::lora_request(false,0);}
#ifdef V12_R2_ENABLED
// Keep the whole status snapshot out of command's frame. A read-only status
// response calls status() from this parser and must not stack both snapshots.
[[gnu::noinline]] bool r2_command_off_ack(){return v12::r2_status().off_ack;}
#endif
[[gnu::noinline]] void command(const char* text){
  // Unbound OFF is a safety-only stop request. It carries no completed/fresh
  // receipt and cannot admit or prolong any RF/capture operation.
  if(!std::strcmp(text,"v12 off")){stop_all();v12::capture_stop();return;}
  char nonce_text[17]{},ticket_text[17]{},mac[18]{},boot_text[17]{};char extra=0;uint64_t nonce=0,permit=0,boot=0;
  const uint64_t admitted=micros();
  if(N30_COMMAND_SCAN(text,"v12 control %16s %c",nonce_text,&extra)==1&&v12::hex_id(nonce_text,nonce)&&nonce!=last_nonce){
    compact_control=true;last_nonce=nonce;last_command={nonce,admitted,true,"CONTROL_STATUS","READ_ONLY"};status(nonce,admitted);return;
  }
  if(N30_COMMAND_SCAN(text,"v12 status %16s %c",nonce_text,&extra)==1&&v12::hex_id(nonce_text,nonce)&&nonce!=last_nonce){
    compact_control=false;last_nonce=nonce;last_command={nonce,admitted,true,"STATUS","READ_ONLY"};respond_status(nonce,admitted);return;
  }
  int at=0;
  if(N30_COMMAND_SCAN(text,"v12 do %16s %16s %17s %16s %n",ticket_text,nonce_text,mac,boot_text,&at)!=4||at<=0||
      !v12::hex_id(nonce_text,nonce))return;
  compact_control=true;
  last_command={nonce,admitted,false,"REFUSE","TICKET_OR_BOOT_BINDING"};
  const bool authorized=identity&&!std::strcmp(mac,factory_text)&&v12::hex_id(boot_text,boot)&&boot==session&&
    nonce!=last_nonce&&v12::hex_id(ticket_text,permit)&&ticket.consume(permit,admitted);
  if(!authorized){if(commands_rejected!=UINT32_MAX)++commands_rejected;respond_status(nonce,admitted);return;}
  last_nonce=nonce;const char* action=text+at;uint32_t duration=0;char mode[12]{};
  if(!std::strcmp(action,"off")){stop_all();v12::capture_stop();last_command={nonce,admitted,true,"OFF","STOP_REQUEST_ONLY"};}
  else if(!std::strcmp(action,"prepare_update")){
    const bool ok=update_gate.begin(admitted);if(ok){stop_all();v12::capture_stop();n30_display_request_poweroff();}
    last_command={nonce,admitted,ok,"PREPARE_UPDATE",ok?"ORIGINAL_2S_DRAIN":"LATCHED_OR_EXHAUSTED"};
  }else if(!std::strcmp(action,"bootrom")){
    const bool ok=bootrom.request(nonce,admitted,update_gate.stage==v12::UpdateStage::Ready&&n30_display_power_ready());
    last_command={nonce,admitted,ok,"BOOTROM",ok?"ACK_THEN_ROM":"PREPARE_UPDATE_READY_REQUIRED"};
  }else if(update_gate.latched()){last_command.reason="UPDATE_GATE_LATCHED";}
  // Presentation owns no BLE resource. Retain ticket/boot/maintenance guards,
  // then admit it before the shared radio-ownership fence.
  else if(!std::strcmp(action,"ui sleep")){
    const bool ok=!power_off.requested()&&watch::display_sleep_request();last_command={nonce,admitted,ok,"UI_SLEEP",ok?"DISPLAY_OWNER_QUEUED":"DISPLAY_UNAVAILABLE"};
  }
  else if(!std::strcmp(action,"ui face 0")||!std::strcmp(action,"ui face 1")||!std::strcmp(action,"ui face 2")||!std::strcmp(action,"ui face 3")){
    const bool ok=!update_gate.latched()&&!power_off.requested()&&watch::display_select_face(unsigned(action[8]-'0'));
    last_command={nonce,admitted,ok,"UI_FACE",ok?"DISPLAY_OWNER_QUEUED":"DISPLAY_UNAVAILABLE"};
  }
  else if(!std::strcmp(action,"ui page 0")||!std::strcmp(action,"ui page 1")||!std::strcmp(action,"ui page 2")||!std::strcmp(action,"ui page 3")||!std::strcmp(action,"ui page 4")||!std::strcmp(action,"ui page 5")||!std::strcmp(action,"ui page 6")){
    const bool ok=n30_display_page(action[8]-'0');last_command={nonce,admitted,ok,"UI_PAGE",ok?"DISPLAY_ONLY":"INVALID_PAGE"};
  }
  else if(!std::strcmp(action,"ui radio ble")||!std::strcmp(action,"ui radio lora")){
    const bool ok=n30_display_radio_toggle(!std::strcmp(action,"ui radio ble")?0:1);
    last_command={nonce,admitted,ok,"UI_RADIO",ok?"QUEUED_OWNER_ACTION":"BUSY_OR_MAINTENANCE"};
  }
  else if(!std::strcmp(action,"imu restart")){const bool ok=n30_display_imu_restart();last_command={nonce,admitted,ok,"IMU_RESTART",ok?"QUEUED_UI_OWNER":"BUSY_OR_MAINTENANCE"};}
  else if(!std::strcmp(action,"clock read")){snapshot_diagnostic_response=true;last_command={nonce,admitted,true,"CLOCK_READ","READ_ONLY_GNSS_FREE_SNAPSHOT"};}
  else if(!std::strncmp(action,"pps read ",9)){uint64_t cursor=0;const char* p=action+9;bool ok=*p!=0;unsigned digits=0;for(;*p&&ok;++p){ok=*p>='0'&&*p<='9'&&++digits<=10;if(ok){cursor=cursor*10+unsigned(*p-'0');ok=cursor<=UINT32_MAX;}}if(ok){pps_after=uint32_t(cursor);pps_diagnostic_response=true;}last_command={nonce,admitted,ok,"PPS_READ",ok?"READ_ONLY_CRC_SNAPSHOT":"INVALID_CURSOR"};}
  else if(!std::strcmp(action,"shadow diag")){shadow_diagnostic_response=true;last_command={nonce,admitted,true,"SHADOW_DIAG","READ_ONLY_CRC_SNAPSHOT"};}
  else if(!std::strcmp(action,"imu diag")){imu_diagnostic_response=true;last_command={nonce,admitted,true,"IMU_DIAG","READ_ONLY_CRC_SNAPSHOT"};}
  else if(!std::strcmp(action,"lora diag")){lora_diagnostic_response=true;last_command={nonce,admitted,true,"LORA_DIAG","READ_ONLY_CRC_SNAPSHOT"};}
  else if(!std::strcmp(action,"lora hold60")){const bool ok=n30_lora_hold60(nonce);last_command={nonce,admitted,ok,"LORA_HOLD60",ok?"REQUESTED":"DISABLED_FAULT_OR_RESOURCE"};}
  else if(!std::strcmp(action,"rc9 diag")){rc9_diagnostic_response=true;last_command={nonce,admitted,true,"RC9_DIAG","READ_ONLY_CRC_SNAPSHOT"};}
  else if(!std::strncmp(action,"window ",7)){
    const auto request=n30::window::parse(action);window_diagnostic_response=true;window_edge_response=window_late_response=false;window_after=0;
    last_command={nonce,admitted,false,"WINDOW","INVALID_BOUNDS_OR_SYNTAX"};
    if(request.command==n30::window::Command::Start){const bool ok=n30_window_start(nonce,fine_factory,admitted,request.duration,request.count);last_command={nonce,admitted,ok,"WINDOW_START",ok?"FINITE_RW_PACKET_OBSERVER":"ACTIVE_BINDING_OR_LATCH_REFUSED"};}
    else if(request.command==n30::window::Command::Stop){const bool ok=!n30_fine_backend_selected()&&watchshadow::control().off;if(ok)n30_window_stop();last_command={nonce,admitted,ok,"WINDOW_STOP",ok?"OBSERVER_RELEASE_ONLY":"PRODUCTION_OWNER_MAINTENANCE_ONLY"};}
    else if(request.command==n30::window::Command::Packet){last_command={nonce,admitted,true,"WINDOW_PACKET","NONCONSUMING_CRC_METADATA"};}
    else if(request.command==n30::window::Command::Edges){window_edge_response=true;window_after=request.cursor;last_command={nonce,admitted,true,"WINDOW_EDGES","NONCONSUMING_CRC_CURSOR"};}
    else if(request.command==n30::window::Command::Late){window_late_response=true;window_after=request.cursor;last_command={nonce,admitted,true,"WINDOW_LATE","NONCONSUMING_STICKY_INVALIDATION"};}
    else if(request.command==n30::window::Command::Ack){const bool ok=n30_window_ack(request.cursor);last_command={nonce,admitted,ok,"WINDOW_ACK",ok?"SAME_COUNTER_REARM_OR_STOP":"NO_FROZEN_SLOT_OR_LEASE"};}
  }
  else if(!std::strncmp(action,"fine ",5)){
    uint32_t spacing=0,edges=0;bool synthetic=false;
    if(!std::strncmp(action,"fine probe ",11)&&std::strlen(action)<80){
      const char* p=action+11;
      if(n30::timing::number(p,spacing)&&*p==' '){++p;synthetic=n30::timing::number(p,edges)&&!*p&&spacing>=50&&spacing<=1000&&edges>=4&&edges<=24&&edges%4==0;}
    }
    char translated[80]{};const auto length=std::snprintf(translated,sizeof translated,"timing %s",action+5);
    const auto request=length>=0&&unsigned(length)<sizeof translated?n30::timing::parse(translated):n30::timing::Request{};fine_diagnostic_response=true;
    last_command={nonce,admitted,false,"FINE","INVALID_BOUNDS_OR_SYNTAX"};
    if(synthetic){
      const bool ok=n30_fine_probe(nonce,fine_factory,admitted,spacing,edges);fine_after=0;
      last_command={nonce,admitted,ok,"FINE_PROBE",ok?"FINITE_SYNTHETIC_GPIO_ONLY":"BINDING_RESOURCE_OR_LATCH_REFUSED"};
    }else if(request.command==n30::timing::Command::Stop){
      const bool ok=!n30_fine_backend_selected()&&watchshadow::control().off;if(ok)n30_fine_stop();fine_after=0;last_command={nonce,admitted,ok,"FINE_STOP",ok?"RAW_OBSERVER_ONLY":"PRODUCTION_OWNER_MAINTENANCE_ONLY"};
    }else if(request.command==n30::timing::Command::Read){
      fine_after=request.after;last_command={nonce,admitted,true,"FINE_READ","NONCONSUMING_CRC_CURSOR"};
    }else if(request.command==n30::timing::Command::Start){
      const bool ok=n30_fine_start(nonce,fine_factory,admitted,request.duration,request.every);fine_after=0;
      last_command={nonce,admitted,ok,"FINE_START",ok?"FINITE_RAW_OBSERVER":"BINDING_RESOURCE_OR_LATCH_REFUSED"};
    }
  }
  else if(!std::strncmp(action,"dual ",5)){
    dual_diagnostic_response=true;uint32_t after=0,parent=0;
    const bool ok=n30::dual_cursors(action,after,parent);
    if(ok){dual_after=after;dual_parent_after=parent;}
    last_command={nonce,admitted,ok,"DUAL_READ",ok?"NONCONSUMING_STATE_AND_PARENT_HISTORY":"INVALID_CURSOR_SYNTAX"};
  }
  else if(!std::strncmp(action,"timing ",7)){
    const auto request=n30::timing::parse(action);timing_diagnostic_response=true;
    last_command={nonce,admitted,false,"TIMING","INVALID_BOUNDS_OR_SYNTAX"};
    if(request.command==n30::timing::Command::Stop){
      n30_timing_stop();timing_after=0;last_command={nonce,admitted,true,"TIMING_STOP","OBSERVER_ONLY"};
    }else if(request.command==n30::timing::Command::Read){
      timing_after=request.after;last_command={nonce,admitted,true,"TIMING_READ","NONCONSUMING_CRC_CURSOR"};
    }else if(request.command==n30::timing::Command::Start){
      const bool ok=n30_timing_start(nonce,admitted,request.duration,request.every);timing_after=0;
      last_command={nonce,admitted,ok,"TIMING_START",ok?"FINITE_VOLATILE_OBSERVER":"ACTIVE_OR_INVALID_BOUNDS"};
    }
  }
  else if(!std::strcmp(action,"lora auto")||!std::strcmp(action,"lora on")||!std::strcmp(action,"lora off")){
    const auto mode=!std::strcmp(action,"lora on")?n30::LoRaMode::KeepOn:!std::strcmp(action,"lora off")?n30::LoRaMode::KeepOff:n30::LoRaMode::Auto;
    const bool ok=n30_lora_mode(mode);last_command={nonce,admitted,ok,"LORA_MODE",ok?"VOLATILE_RX_ONLY":"DISABLED_FAULT_OR_RESOURCE"};
  }
#ifdef V12_R2_RC7_TX_ESTIMATE_LAB
  else if(!std::strcmp(action,"watchdog-test")){
    const bool ok=v12::fault_watchdog_test();if(ok)stop_all();
    last_command={nonce,admitted,ok,"WATCHDOG_TEST",ok?"SYNTHETIC_FAULT_ORIGINAL_DRAIN_120S_RESTART":"WATCHDOG_NOT_HEALTHY_OR_ALREADY_TESTED"};
  }
#endif
#ifdef V12_R2_ENABLED
  else if(!std::strcmp(action,"r2 client")){
    const auto ls=v12::lora_status();const bool ok=!ls.enabled&&!ls.requested&&!ls.worker_busy&&ls.off_acknowledged&&!ls.failed&&v12::r2_client_start(nonce);
    if(ok){ble_ui_off=false;lora_app_wanted=true;watch::radio_watchdog_ble_enabled(true);}
    last_command={nonce,admitted,ok,"R2_CLIENT",ok?"PERSISTENT_COARSE_CLIENT_BOUNDED_START_STOP":"R2_RESOURCE_PROFILE_OR_BOOT_SCOPE"};
  }
#if V12_R2_CONFIG == 13
  else if(!std::strcmp(action,"upstream auto")||!std::strcmp(action,"upstream relay")){
    const bool ok=v12::r2_set_relay_only(!std::strcmp(action,"upstream relay"));
    last_command={nonce,admitted,ok,"UPSTREAM_MODE",ok?"AUTOMATIC_PARENT_ORIGINAL_2S_REBIND":"MODE_RESOURCE_OR_PENDING"};
  }
  else if(!std::strncmp(action,"rc9-parent ",11)){
    uint64_t target=0;const char* value=action+11;
    const bool parsed=!std::strcmp(value,"auto")||(std::strlen(value)==16&&v12::hex_id(value,target));
    const bool ok=parsed&&v12::r2_rc9_parent(target);
    last_command={nonce,admitted,ok,"RC9_PARENT",ok?"VOLATILE_RC9_PARENT_ORIGINAL_2S_REBIND":"RC9_PARENT_RESOURCE_OR_PENDING"};
  }
  else if(!std::strcmp(action,"rc-parent release")){
    const bool ok=v12::r2_watch_release_parent();
    last_command={nonce,admitted,ok,"RC_PARENT_RELEASE",ok?"HOST_CHECK_ACTIVE_RELAY_TO_AUTO":"RELEASE_RESOURCE_OR_POLICY"};
  }
  else if(!std::strncmp(action,"rc-parent ",10)||!std::strncmp(action,"gm-parent ",10)){
    uint64_t target=0;const char* value=action+10;
    const bool parsed=!std::strcmp(value,"auto")||(std::strlen(value)==16&&v12::hex_id(value,target));
    const bool relay=action[0]=='r';
    const bool ok=parsed&&(relay?v12::r2_rc_parent(target):v12::r2_gm_parent(target));
    last_command={nonce,admitted,ok,relay?"RC_PARENT":"GM_PARENT",ok?"VOLATILE_PARENT_ORIGINAL_2S_REBIND":"PARENT_KIND_PROFILE_RESOURCE_OR_PENDING"};
  }
  else if(!std::strcmp(action,"r2 client 50")||!std::strcmp(action,"r2 client 100")){
    const auto ls=v12::lora_status();const auto percent=!std::strcmp(action,"r2 client 50")?50:100;
    const bool ok=!ls.enabled&&!ls.requested&&!ls.worker_busy&&ls.off_acknowledged&&!ls.failed&&v12::r2_client_start_profile(nonce,percent);
    if(ok){ble_ui_off=false;lora_app_wanted=true;watch::radio_watchdog_ble_enabled(true);}
    last_command={nonce,admitted,ok,"R2_CLIENT_PROFILE",ok?"EXACT_OFF_NEW_GENERATION_PROFILE":"R2_RESOURCE_PROFILE_OR_BOOT_SCOPE"};
  }
#endif
  else if(N30_COMMAND_SCAN(action,"r2 %11s %" SCNu32 " %c",mode,&duration,&extra)==2){
    const auto chosen=!std::strcmp(mode,"passive")?v12::R2Mode::Passive:!std::strcmp(mode,"active")?v12::R2Mode::Active:v12::R2Mode::Off;
    const auto ls=v12::lora_status();const bool ok=!ls.enabled&&!ls.requested&&!ls.worker_busy&&ls.off_acknowledged&&!ls.failed&&v12::r2_request(chosen,duration,nonce);last_command={nonce,admitted,ok,"R2",ok?"FINITE_R2_ORIGINAL_LEASE":"R2_RESOURCE_PROFILE_OR_BOUND"};
  }else if(!r2_command_off_ack()&&std::strncmp(action,"capture ",8)){last_command.reason="R2_OWNS_BLE";}
#endif
  else if(!std::strcmp(action,"capture stop")){
    v12::capture_stop();last_command={nonce,admitted,true,"CAPTURE_STOP","OBSERVER_ONLY_SERVICE_UNCHANGED"};
  }
  else if(!std::strncmp(action,"capture tx ",11)){
    const char* value=action+11;const bool bounded=n30::timing::number(value,duration)&&!*value&&duration>=1000&&duration<=10000;
    const bool ok=bounded&&v12::n30_capture_tx_begin(nonce,duration);
    last_command={nonce,admitted,ok,"CAPTURE_TX",ok?"FINITE_TX_CRC_OBSERVER_LEASE":"BUSY_OR_BOUND"};
  }
  else if(N30_COMMAND_SCAN(action,"capture rolling %" SCNu32 " %c",&duration,&extra)==1){
    const bool ok=v12::capture_rolling_begin(nonce,duration);last_command={nonce,admitted,ok,"CAPTURE_ROLLING",ok?"BOUNDED_OBSERVER_ORIGINAL_DEADLINE":"BUSY_OR_BOUND"};
  }
  else if(N30_COMMAND_SCAN(action,"capture %" SCNu32 " %c",&duration,&extra)==1){
    const bool ok=v12::capture_begin(nonce,duration);last_command={nonce,admitted,ok,"CAPTURE",ok?"FINITE_OBSERVER_LEASE":"BUSY_OR_BOUND"};
  }else{last_command.reason="UNKNOWN_OR_UNAVAILABLE_PROTOCOL";}
  if(!last_command.accepted&&commands_rejected!=UINT32_MAX)++commands_rejected;
  respond_status(nonce,admitted);snapshot_diagnostic_response=false;pps_diagnostic_response=false;shadow_diagnostic_response=imu_diagnostic_response=dual_diagnostic_response=rc9_diagnostic_response=lora_diagnostic_response=timing_diagnostic_response=fine_diagnostic_response=window_diagnostic_response=false;
}
[[gnu::noinline]] void input(){
  static char line[192]{};static unsigned used=0;static bool discard=false;
  static uint32_t generation=0;const auto next_generation=v12::log_usb_generation();
  if(next_generation!=generation){generation=next_generation;used=0;discard=true;}
  if(!watch::energy::usb()){used=0;discard=true;return;}
  uint8_t bytes[64];const int n=n30_console::read(bytes,sizeof(bytes));
  for(int i=0;i<n;++i){const char c=char(bytes[i]);
    if(c=='\r')continue;
    if(c=='\n'){if(!discard&&used){line[used]=0;command(line);}used=0;discard=false;continue;}
    if(discard)continue;
    if(c<32||c>126||used==sizeof(line)-1){discard=true;used=0;continue;}
    line[used++]=c;
  }
}
#if defined(V12_R2_ENABLED) && V12_R2_CONFIG == 13
// Large snapshots live only across their own bounded operation. They must
// not reserve the main loop's frame across parser, console, UI and fit work.
[[gnu::noinline]] void g1_task_diagnostics(uint64_t now){
    if(!watch::energy::usb())return;
    if(now>=last_g1_diagnostic+10000000){const auto begin=micros();last_g1_diagnostic=now;const auto mesh=v12::r2_status();char line[v12::G1DiagnosticLineBytes];
      const auto log=v12::log_status();
      if(log.capture_active){
        if(g1_parent_history_capture!=log.capture_id){g1_parent_history_capture=log.capture_id;g1_parent_history_sequence=0;}
        for(unsigned i=0;i<2;i++){
          v12::G1ParentEvent event{};if(!v12::r2_parent_next(g1_parent_history_sequence,event))break;
          const auto lost=event.sequence-g1_parent_history_sequence-1;
          const int n=v12::g1_render_parent(line,sizeof line,event,lost);
          if(n>0&&unsigned(n)<sizeof line){const int printed=std::printf("%s",line);if(printed>0)console_bytes+=unsigned(printed);}
          g1_parent_history_sequence=event.sequence;
        }
        const auto hci=v12::g1_hci_status();std::printf("W12_G1_HCI_COUNTS at_us=%" PRIu64 " command=%" PRIu32 " ACK=%" PRIu32 " sync=%" PRIu32 " dropped=%" PRIu32 " max_us=%" PRIu32 " pending=0x%04x since_us=%" PRIu64 "\n",now,hci.commands,hci.acks,hci.sync_events,hci.dropped,hci.max_us,unsigned(hci.pending_opcode),hci.pending_at_us);
        const int printed=std::printf("W12_G1_RECORDS at_us=%" PRIu64 " AD_total=%" PRIu32 " AD_sampled=%" PRIu32 " AD_aggregated=%" PRIu32 " AD_policy=ONE_PER_PEER_PER_SECOND PA_capture_policy=UNTHROTTLED\n",now,g1_record_budget.discovery_total,g1_record_budget.discovery_sampled,g1_record_budget.discovery_aggregated);if(printed>0)console_bytes+=unsigned(printed);
        for(unsigned i=0;i<3;i++){const int n=v12::g1_render_summary(line,sizeof line,mesh,now,i);if(n>0&&unsigned(n)<sizeof line){const int printed=std::printf("%s",line);if(printed>0)console_bytes+=unsigned(printed);}}
        {const int n=v12::g1_render_admission(line,sizeof line,mesh,now);if(n>0&&unsigned(n)<sizeof line){const int printed=std::printf("%s",line);if(printed>0)console_bytes+=unsigned(printed);}}
        static uint32_t loss_generation=0;static uint64_t loss_capture=0;
        if(mesh.g1_receive_loss.frozen&&(loss_generation!=mesh.g1_receive_loss.generation||loss_capture!=log.capture_id)){
          for(unsigned i=0;i<mesh.g1_receive_loss.count;i++){const int n=v12::g1_render_loss(line,sizeof line,mesh.g1_receive_loss,i);if(n>0&&unsigned(n)<sizeof line){const int printed=std::printf("%s",line);if(printed>0)console_bytes+=unsigned(printed);}}
          loss_generation=mesh.g1_receive_loss.generation;loss_capture=log.capture_id;
        }
        {const int n=v12::g1_render_recovery(line,sizeof line,mesh);if(n>0&&unsigned(n)<sizeof line){const int printed=std::printf("%s",line);if(printed>0)console_bytes+=unsigned(printed);}}
        {const int n=v12::g1_render_clock(line,sizeof line,mesh,now);if(n>0&&unsigned(n)<sizeof line){const int printed=std::printf("%s",line);if(printed>0)console_bytes+=unsigned(printed);}}
        {const int n=v12::g1_render_fit(line,sizeof line,mesh,now);if(n>0&&unsigned(n)<sizeof line){const int printed=std::printf("%s",line);if(printed>0)console_bytes+=unsigned(printed);}}
        for(unsigned i=0;i<8;i++){const unsigned index=(g1_diagnostic_peer+i)%8;const int n=v12::g1_render_peer(line,sizeof line,mesh.g1_diagnostics.peers[index]);
          if(n>0&&unsigned(n)<sizeof line){const int printed=std::printf("%s",line);if(printed>0)console_bytes+=unsigned(printed);g1_diagnostic_peer=(index+1)%8;break;}}
      }else{const int n=v12::g1_render_live(line,sizeof line,mesh,log,now,v12::g1_hci_status());if(n>0&&unsigned(n)<sizeof line){const int printed=v12::log_live(line);if(printed>0)console_bytes+=unsigned(printed);}
        // Schedule from after the logger's independent10s gate, avoiding the
        // few-microsecond ordering that otherwise skips a whole snapshot.
        last_g1_diagnostic=micros();}
      const auto work=micros()-begin;console_work+=work;if(work>console_max_us)console_max_us=uint32_t(work);}
}
#endif
[[gnu::noinline]] void poll_update_drain(uint64_t now){
  if(update_gate.stage!=v12::UpdateStage::Draining&&!fine_stop_pending)return;
  watch::MaintenanceProof proof;
  const auto power=v12::transport_watch_ble_status();
  proof.ble_off=v12::transport_watch_ble_off_proven();
  proof.ble_cleanup_fault=power.cleanup_error!=0;
  proof.lora_off=n30_lora_off_proof()==15;
  proof.lora_cleanup_fault=n30_lora_cleanup_fault();
  proof.journal_idle=watch::radio_journal_idle();
  // Retire the shared timing counter only after all radio consumers and the
  // flash journal have physically retired. Historical operating errors remain
  // visible but cannot impersonate an unclosed hardware owner.
  if(fine_stop_pending&&proof.consumers_closed()){
    n30_window_stop();n30_fine_stop();fine_stop_pending=!n30_fine_released();
  }
  proof.fine_off=n30_fine_released();proof.fine_cleanup_fault=n30_fine_cleanup_fault();
  if(update_gate.stage==v12::UpdateStage::Draining){
    proof.display_off=n30_display_power_ready()&&watchshadow::released();
    update_gate.poll(now,proof.services());
    if(update_gate.stage==v12::UpdateStage::Ready||update_gate.stage==v12::UpdateStage::Fault)update_completed_us=micros();
    if(power_off.requested()&&update_gate.stage==v12::UpdateStage::Fault)watch::button_power_stage(4,ESP_ERR_INVALID_STATE);
  }
}
[[gnu::noinline]] void poll_display_action(){
  if(n30_display_take_poweroff()){
    if(power_off.request(update_gate,micros())){watch::button_power_stage(2);stop_all();v12::capture_stop();n30_display_request_poweroff();}
    else {watch::button_power_stage(3,ESP_ERR_INVALID_STATE);n30_display_action_result(n30::Action::PowerOff,false);}
  }
  // Consume during maintenance too: no deferred radio action after update.
  if(n30_display_take_upstream_toggle(micros())){
    const auto radio=v12::r2_activity();n30_display_action_result(n30::Action::ToggleRelayOnly,!update_gate.latched()&&v12::r2_set_relay_only(!radio.relay_only));
  }
  if(n30_display_take_ble_toggle(micros())){
    bool accepted=false;
    if(!update_gate.latched()){
      if(!ble_ui_off)watch::radio_watchdog_ble_enabled(false);
      accepted=v12::transport_watch_ble_request(ble_ui_off,micros());
      if(accepted){ble_ui_off=!ble_ui_off;if(!ble_ui_off)lora_app_wanted=true;}
      watch::radio_watchdog_ble_enabled(!ble_ui_off);
    }
    n30_display_action_result(n30::Action::ToggleBle,accepted);
  }
  if(n30_display_take_lora_toggle(micros())){
    n30_lora_view lora;n30_lora_snapshot(lora);
    n30_display_action_result(n30::Action::ToggleLoRa,!update_gate.latched()&&n30_lora_mode(lora.mode!=uint8_t(n30::LoRaMode::KeepOff)?n30::LoRaMode::KeepOff:n30::LoRaMode::KeepOn));
  }
}
[[gnu::noinline]] void clock_fault_progress(bool& update_ui, bool& ble_retired){
  static_assert(V12_NO_TIME_SYNC_US==n30::NoTimeRestartUs);
  const auto rx=v12::transport_status();const auto tx=v12::diagnostic_tx_status();
  const auto direct=v12::direct_status();const auto lora=v12::lora_status();
  uint32_t mask=0;uint8_t api=0;int32_t rc=0;uint64_t parent=0;bool relay=false,applied=true;
  // Unadmitted legacy SDK-reset markers retain their diagnostic meaning;
  // admitted owner faults and the active field clock feed supervision.
  if(rx.client.state==v12::Lifecycle::Fault&&rx.lease.generation)mask|=v12::FaultRx;
  if(tx.fault&&tx.lease.generation)mask|=v12::FaultTx;
  if(direct.stage==v12::DirectStage::Fault&&direct.incarnation)mask|=v12::FaultDirect;
  if(lora.failed&&lora.request_generation)mask|=v12::FaultLoRa;
  if(update_gate.stage==v12::UpdateStage::Fault)mask|=v12::FaultUpdate;
#ifdef V12_R2_ENABLED
  const auto mesh=v12::r2_status();const auto source_now=micros();
  const auto power_status=v12::transport_watch_ble_status();
  ble_retired=ble_ui_off&&power_status.off_ack();
  update_ui=update_ui||dashboard.needs_authority_update(mesh);
  const bool power_fault=watch::power_fault_active(power_status);
  if(power_fault)mask|=v12::FaultR2;
  const auto ble_refusal=ble_ui_off?uint32_t(n30::BleDisabled):n30::ble_lock_refusal(mesh,source_now);
  n30_display_observe_source(mesh,source_now,ble_refusal);
  n30_lora_control(ble_refusal==0,source_now,lora_app_wanted&&!update_gate.latched()&&!power_off.requested(),ble_ui_off);
  n30_lora_view lora_time;n30_lora_snapshot(lora_time);
  const auto rc9_time=v12::r2_rc9_status();
  static n30::NoTimeRetention no_time_retention;
  const auto watchdog_now=micros();
  v12::fault_watchdog_sync_progress(no_time_retention.expected(!ble_ui_off&&mesh.requested&&!update_gate.latched(),mesh.tz_received!=0,lora_time,watchdog_now),n30::synchronized_until(mesh,lora_time,watchdog_now,rc9_time));
  if(mesh.fault||mesh.client.deadline_exceeded||mesh.rx_capture.fault)mask|=v12::FaultR2;
  api=uint8_t(mesh.first_error_api);rc=mesh.first_error_rc;
  parent=mesh.rc_parent.target;relay=mesh.rc_parent.relay;
  applied=mesh.rc_parent.state==0||mesh.rc_parent.state==3;
  const auto wd=v12::fault_watchdog_status();
  if(wd.parent_pending&&mesh.rc_parent.state==3&&mesh.rc_parent.target==wd.parent&&mesh.rc_parent.relay==wd.parent_relay)
    v12::fault_watchdog_parent_restored();
  else if(wd.parent_pending&&!update_gate.latched()&&mesh.client.running&&!mesh.rc_parent.pending()&&!mesh.fault)
    (void)(wd.parent_relay?v12::r2_rc_parent(wd.parent):v12::r2_gm_parent(wd.parent));
#endif
  // Independent radio timers never consume retained display time as health.
  // No packet/source is not itself a radio fault and cannot trigger a reset.
  static watch::RadioFaultTimer timers[2];static bool fault_seen[2]{};
  static uint32_t episode_seen[2]{},rearmed_seen=0,refused_seen=0;static int32_t error_seen[2]{};
  static uint8_t recovery_event_seen[2]{},refusal_reason_seen=0;
  const auto recovery=v12::r2_watch_radio_recovery_status();
  const auto cause=v12::r2_watch_radio_fault_status();
  const bool faults[2]={bool(mask&(v12::FaultR2|v12::FaultRx)),lora_time.fault||lora.failed};
  const bool enabled[2]={!ble_ui_off,lora_app_wanted&&lora_time.mode!=uint8_t(n30::LoRaMode::KeepOff)};
  watch::RadioFaultContext context;
  context.lora_edge_us=lora_time.edge_us;context.lora_errors=lora.radio_errors;
  context.lora_stage=lora_time.stage;
  context.recovery_attempts=recovery.attempts;context.recovery_refusals=recovery.refused;
  context.power_generation=power_status.generation;context.ble_resources=power_status.resource_mask;
  context.ble_stage=power_status.stage;context.sdk_operation=power_status.sdk_operation;
  context.power_rc=power_status.cleanup_error?power_status.cleanup_error:power_status.last_error;
  const auto log=v12::log_status();
  context.usb_write_errors=log.write_errors;context.usb_frame_drops=log.frame_drops;
  context.flags=unsigned(watch::energy::usb())|(unsigned(power_status.requested)<<1)|
     (unsigned(lora_time.requested)<<2)|(unsigned(lora_time.active)<<3)|
     (unsigned(lora_time.fault)<<4)|(unsigned(lora_time.time_valid)<<5)|(unsigned(rx.host_ready)<<6);
  for(unsigned i=0;i<2;++i){
    watch::RadioFaultRecord f;f.radio=uint8_t(i);f.at_us=watchdog_now;f.context=context;
    if(i==0){f.mask=mask&(v12::FaultR2|v12::FaultRx);f.api=cause.api;f.rc=cause.rc;f.site=cause.site;
      f.reason=cause.reason;f.episode=cause.episode;f.capture_epoch=cause.capture_epoch;f.callback_epoch=cause.callback_epoch;
      f.handle=cause.handle;f.interval=cause.interval;f.expected_sid=cause.expected_sid;f.observed_sid=cause.observed_sid;f.address_match=cause.address_match;
      f.requested_parent=cause.requested_parent;f.boot_first_api=api;f.boot_first_rc=rc;f.boot_first_at=mesh.first_error_at_us;f.stage=uint8_t(mesh.rc_parent.state);
      f.parent=cause.parent;f.root=mesh.root_identity;f.relay=cause.relay;f.generation=mesh.client.generation;f.capture_fault=mesh.rx_capture.fault;
      f.owner_flags=unsigned(mesh.client.deadline_exceeded)|(unsigned(mesh.off_ack)<<1)|(unsigned(mesh.owner_busy)<<2)|(unsigned(mesh.client.stopping)<<3)|(unsigned(recovery.unretired_periodic)<<4)|(unsigned(ble_ui_off)<<5)|(unsigned(mesh.fault)<<6);
      f.orphan_handle=recovery.unretired_handle;f.orphan_epoch=recovery.unretired_callback_epoch;f.orphan_at=recovery.unretired_at_us;
      f.stop_us=mesh.client.stop_requested_us;f.deadline_us=mesh.client.stop_deadline_us;f.completed_us=mesh.client.completed_us;
      f.error_at_us=cause.at_us;f.last_api=uint8_t(mesh.last_api);f.last_rc=mesh.last_api_rc;f.last_error_at_us=mesh.last_api_at_us;
      // A capture/client-only fault need not have raised the G1 latch. Do not
      // mislabel its cause with a capsule retained from an earlier episode.
      if(!mesh.fault&&faults[i]&&!power_fault){
        f.reason=v12::WatchFaultUnknown;f.episode=0;f.api=0;f.rc=0;f.site=0;f.error_at_us=0;
        f.parent=mesh.joined_peer;f.requested_parent=parent;f.relay=mesh.rc7_bound;
        f.capture_epoch=mesh.rx_capture.epoch;f.callback_epoch=0;f.handle=UINT16_MAX;
        f.interval=0;f.expected_sid=0;f.observed_sid=0;f.address_match=0;
      }
      if(power_fault)watch::power_fault_record(f,power_status);
      f.recovery_reason=recovery.reason;watch::radio_watchdog_sample(f);}
    else {f.reason=1;f.mask=v12::FaultLoRa;f.rc=lora_time.error;f.site=lora_time.current_reason;f.stage=lora_time.stage;
      f.api=lora_time.opcode;f.parent=lora_time.parent;f.root=lora_time.root;f.generation=lora_time.request_generation;f.owner_flags=unsigned(lora_time.off_acknowledged)|(unsigned(lora_time.spi_retired)<<1)|(unsigned(lora_time.capture_released)<<2)|(unsigned(lora_time.reset_asserted)<<3)|(unsigned(n30_lora_cleanup_fault())<<4);f.error_at_us=lora_time.current_us;f.last_rc=lora_time.current_rc;}
    const auto episode=f.episode?f.episode:f.generation;
    if(faults[i]&&(!fault_seen[i]||episode_seen[i]!=episode||error_seen[i]!=f.rc)){
      f.event=watch::FaultObserved;watch::radio_journal_record(f);
      episode_seen[i]=episode;error_seen[i]=f.rc;recovery_event_seen[i]=0;
      if(i==0)refusal_reason_seen=0;
    }
    if(i==0&&(recovery.recovered!=rearmed_seen||recovery.refused!=refused_seen)){
      // Repeated identical refusals must not overwrite the fault episode.
      if(recovery.recovered!=rearmed_seen){f.event=6;watch::radio_journal_record(f);}
      else if(refusal_reason_seen!=recovery.reason){f.event=7;watch::radio_journal_record(f);}
      refusal_reason_seen=recovery.reason;
      rearmed_seen=recovery.recovered;refused_seen=recovery.refused;
    }
    if(!faults[i]&&fault_seen[i]){f.event=watch::FaultCleared;watch::radio_journal_record(f);}
    fault_seen[i]=faults[i];
    // SyncTerminate site 4 is set only after the primary SDK owner proved closure.
    const bool proven_closed=i==0&&mesh.fault&&!power_fault&&!mesh.rx_capture.fault&&
      !mesh.client.deadline_exceeded&&!mesh.client.stopping&&!recovery.unretired_periodic&&
      cause.reason==v12::WatchFaultApi&&cause.api==uint8_t(v12::R2Api::SyncTerminate)&&cause.site==4;
    if(timers[i].observe(watchdog_now,faults[i],enabled[i]&&!update_gate.latched()&&!power_off.requested(),proven_closed)){
      const bool queued=i==0?(power_fault?v12::transport_watch_ble_recover():v12::r2_watch_radio_recover()):n30_lora_fault_recover();
      f.event=queued?2:3;
      // Repeated identical refusals stay in RAM; persist changes, not a write every 90 seconds.
      if(recovery_event_seen[i]!=f.event){watch::radio_journal_record(f);recovery_event_seen[i]=f.event;}
    }
  }
  v12::fault_watchdog_main_progress(mask,api,rc,parent,relay,applied);
}
} // namespace
extern "C" bool IRAM_ATTR n30_lora_reference_read(uint64_t* count){
  // The LoRa DIO1 map needs short brackets and never reads the BLE model.
  // Its original counter remains running even when BLE selects MCPWM1.
  return count&&clock_timer&&gptimer_get_raw_count(clock_timer,count)==ESP_OK;
}
extern "C" bool n30_lora_reference_bracket(mcpwm_cap_channel_handle_t channel,uint64_t* before,uint64_t* after){
  return n30_lora_counter_bracket(clock_timer,channel,before,after)==ESP_OK;
}
extern "C" int n30_lora_reference_current(mcpwm_cap_channel_handle_t channel,uint32_t* raw,uint64_t* sampled_us){
  return n30_lora_counter_current(channel,raw,sampled_us);
}
extern "C" bool IRAM_ATTR clock_reference_read(uint64_t* count){
  if(n30_fine_backend_selected())return n30_fine_backend_current(count);
  return n30_lora_reference_read(count);
}
extern "C" w12_ble_time_t r_rwip_time_get();
extern "C" bool IRAM_ATTR clock_reference_bt_bracket(uint64_t* before,uint64_t* after,adv_rx::BleTime* time){
  if(!v12::transport_watch_ble_clock_begin())return false;
  struct Reader {~Reader(){v12::transport_watch_ble_clock_end();}} reader;
  if(n30_fine_backend_selected()){
    if(!before||!after||!time||xPortGetCoreID()!=CONFIG_BT_CTRL_PINNED_TO_CORE)return false;
    const auto saved=portSET_INTERRUPT_MASK_FROM_ISR();
    const bool a=clock_reference_read(before);const auto observed=r_rwip_time_get();const bool b=clock_reference_read(after);
    portCLEAR_INTERRUPT_MASK_FROM_ISR(saved);
    if(!a||!b||*after<*before)return false;
    time->half_slots=observed.half_slots;time->half_us=observed.half_us;return true;
  }
  w12_ble_time_t observed{};
  if(!time||w12_s3_ble_time_bracket(clock_timer,before,after,&observed)!=ESP_OK)return false;
  time->half_slots=observed.half_slots;time->half_us=observed.half_us;return true;
}
extern "C" void app_main(){
  uint8_t factory[6]{};esp_read_mac(factory,ESP_MAC_EFUSE_FACTORY);
  std::snprintf(factory_text,sizeof(factory_text),"%02x:%02x:%02x:%02x:%02x:%02x",
    factory[0],factory[1],factory[2],factory[3],factory[4],factory[5]);
  const auto device=v12::native_device_binding();
  identity=device&&!std::memcmp(factory,device->factory,6);esp_fill_random(&session,sizeof(session));
  std::printf("W12_V12_BOOT unit=%s factory=%s identity=%u session=%016" PRIx64
    " source=%s build=%s profile=V12_NATIVE_CONSOLE_R3 controller=PINNED_5_5_5"
    " RF=OFF legacy_PA_us=31250 root_bytes=158 relay_bytes=182 discovery_grant_bytes=190"
    " max_data=191 max_GMs=4 activities=6 syncs=2 adv_sets=2 mtu=247"
    " precision=UNAVAILABLE GM=DISABLED LoRa=OFF WiFi=OFF PTS=OFF\n",
    V12_UNIT,factory_text,unsigned(identity),session,V12_SOURCE_REVISION,V12_BUILD_ID);
  std::printf("TWATCH_TARGET version=" PTOB_TWATCH_VERSION " profile=RC GPS=SHADOW_FACE_AUTO flash_mb=16 console=USB_JTAG hardware=UNVALIDATED\n");
  if(!identity||!session){std::printf("W12_V12_FATAL reason=FACTORY_OR_BOOT_BINDING peripherals=UNTOUCHED\n");return;}
  if(!watch::energy::init()){std::printf("W12_V12_FATAL reason=CPU_POWER_POLICY\n");return;}
  for(const auto byte:factory)fine_factory=(fine_factory<<8)|byte;
  auto* input_memory=heap_caps_malloc(sizeof(UiPublishInput),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
  if(!input_memory){std::printf("W12_V12_FATAL reason=PRESENTATION_PSRAM\n");return;}
  ui_input=new(input_memory) UiPublishInput;
  n30_timing_init();
  watch::holdover_init();
  n30_window_init(clock_reference_read);
  watchshadow::init(session,fine_factory,clock_reference_read);
  watchdual::init(session,clock_reference_read);
  if(!v12::fault_watchdog_start(factory,session)){std::printf("W12_V12_FATAL reason=FAULT_SUPERVISOR\n");return;}
  watch::radio_journal_ready(watchboard::settings_init());
  gptimer_config_t timer{};timer.clk_src=GPTIMER_CLK_SRC_XTAL;
  timer.direction=GPTIMER_COUNT_UP;timer.resolution_hz=20000000;
  if(gptimer_new_timer(&timer,&clock_timer)!=ESP_OK||gptimer_enable(clock_timer)!=ESP_OK||gptimer_start(clock_timer)!=ESP_OK){
    v12::fault_watchdog_fatal();std::printf("W12_V12_FATAL reason=XTAL_TIMER\n");return;}
  if(n30_fine_backend_selected()&&!n30_fine_backend_start(session,fine_factory,micros())){
    v12::fault_watchdog_fatal();std::printf("W12_V12_FATAL reason=FINE_COUNTER_DOMAIN\n");return;}
  if(!n30_console::init()){v12::fault_watchdog_fatal();std::printf("W12_V12_FATAL reason=CONSOLE_DRIVER\n");return;}
  if(!v12::log_start()){v12::fault_watchdog_fatal();std::printf("W12_V12_FATAL reason=CONSOLE_WORKER\n");return;}
  gpio_config_t button{};button.pin_bit_mask=1;button.mode=GPIO_MODE_INPUT;button.pull_up_en=GPIO_PULLUP_ENABLE;
  if(gpio_config(&button)!=ESP_OK){v12::fault_watchdog_fatal();std::printf("W12_V12_FATAL reason=BUTTON\n");return;}
  if(n30::power_wake_init()!=ESP_OK){v12::fault_watchdog_fatal();std::printf("W12_V12_FATAL reason=POWER_WAKE\n");return;}
  v12::log_usb_power(watch::energy::usb()); // PMU known, before slow UI/IMU startup.
  // The N30 display worker is the sole button interpreter.
  gps_ready=gnss_pps::init(clock_timer,pps);
#ifdef V12_R2_ENABLED
  if(!v12::r2_init(session,factory)){v12::fault_watchdog_fatal();std::printf("W12_V12_FATAL reason=R2_ENROLLMENT\n");return;}
  gnss_pps::set_nmea_consumer([](const uint8_t* bytes,unsigned n){v12::r2_nmea(bytes,n,micros());});
#ifdef V12_R2_FIELD_CLIENT
#if V12_R2_CONFIG == 13
  std::printf("W12_R2_BOOT profile=%s enrollment_sha=%s self=3 freshness=CLIENT_CAUSAL client_capabilities=0 client_control=0 RF=AUTO_CLIENT_AFTER_HOST_SYNC active=PERSISTENT_WITH_VERIFIED_SDK_RESET_RECOVERY precision=UNAVAILABLE\n",V12_R2_PROFILE,V12_R2_ENROLLMENT_SHA);
#else
  std::printf("W12_R2_BOOT profile=%s enrollment_sha=%s self=3 roster=4 RF=AUTO_CLIENT_AFTER_HOST_SYNC active=PERSISTENT_ONCE_PER_BOOT precision=UNAVAILABLE\n",V12_R2_PROFILE,V12_R2_ENROLLMENT_SHA);
#endif
#else
  std::printf("W12_R2_BOOT profile=%s enrollment_sha=%s self=3 roster=4 RF=OFF active=FINITE_ONCE_PER_BOOT precision=UNAVAILABLE\n",V12_R2_PROFILE,V12_R2_ENROLLMENT_SHA);
#endif
#endif
  v12::diagnostic_tx_identity(factory,session);
  const uint8_t wire_id=device->wire_id;
  if(!v12::lora_start_worker()||!v12::direct_init(factory,wire_id)||!v12::public_observer_init()||!v12::transport_init()){
    v12::fault_watchdog_fatal();std::printf("W12_V12_FATAL reason=UI_OR_NATIVE_HOST_INIT RF=OFF\n");return;}
  // Start the BLE owner and its clock acquisition before OLED reset/I2C waits.
  // The splash lives only in the independent low-priority display worker.
  ui_ready=display_init();
  if(!ui_ready){v12::fault_watchdog_fatal();std::printf("W12_V12_FATAL reason=UI_INIT\n");return;}
  while(true){
    v12::transport_watch_ble_poll();
    // Independent of output and the NimBLE task: expiry remains visible even
    // when that owner is yielding inside an HCI enable/stop. This observer only
    // latches/queues cleanup; it cannot certify physical quiet or retry RF.
    v12::transport_observe_lease(micros());v12::diagnostic_tx_observe_lease(micros());
#ifdef V12_R2_ENABLED
    v12::r2_observe(micros());
#endif
    #if !defined(V12_GPS_SHADOW_OBSERVER) && !PTOB_GNSS_DISABLED
#ifdef PTOB_G1_PPS_DIAGNOSTIC
    observe_production_pps_diagnostic();
#endif
    gnss_pps::poll(ticks());
    #endif
    watchdual::poll(micros());
    watchshadow::poll(micros());
    input();
    // Physical display-worker action; the main owner calls the unchanged W12
    // mode API, which fences the old source and retains its original2s drain.
    poll_display_action();
#ifdef V12_GPS_SHADOW_OBSERVER
    observe_gps_actuator();
#endif
#ifdef V12_GPS_SHADOW_OBSERVER
    gnss_pps::poll(ticks());
    const bool capturing=v12::log_status().capture_active;
    if(capturing&&!shadow_capture){
      shadow_dump=0;const auto summary=gps_comparison.view();
      std::printf("W12_GPS_PPS_SESSION session=%" PRIu32 " root=%016" PRIx64 " root_boot=%016" PRIx64 " source=%" PRIu32 " train=%" PRIu32 " GPS_epoch=%" PRIu32
        " samples=%" PRIu32 " mean_ns=%" PRId32 " rms_ns=%" PRIu32 " jitter_ns=%" PRIu32 " max_ns=%" PRIu32 " last20=%" PRIu64
        " edges=%" PRIu32 " missing=%" PRIu32 " invalid_reference=%" PRIu32 " overwritten=%" PRIu32 " duplicates=%" PRIu32 " reason=%u coverage=AGGREGATE_AND_LAST16_RAM_ONLY calibration=UNQUALIFIED absolute_UTC=UNKNOWN\n",
        summary.session,summary.root,summary.boot,summary.source,summary.train,summary.gps_epoch,summary.samples,summary.mean_ns,summary.rms_ns,summary.jitter_ns,summary.max_ns,summary.last20,
        summary.edges,summary.missing,summary.invalid_reference,summary.overwritten,summary.duplicates,unsigned(summary.reason));
    }
    if(capturing&&shadow_dump<v12::G1GpsShadow::Tail){v12::G1GpsShadow::Record row;
      if(gps_comparison.read(shadow_dump,row)){std::printf("W12_GPS_PPS_SAVED number=%" PRIu32 " edge20=%" PRIu64 " phase_ns=%" PRId32 " model_age_us=%" PRIu32 " session=%" PRIu32 " reason=%u reference=%u following=%u permission=%u enclosure_ns=%" PRIu32 " coverage=RETAINED_LAST16_RAM_ONLY\n",row.number,row.edge20,row.phase_ns,row.age_us,row.session,unsigned(row.reason),unsigned(row.reference),unsigned(row.following),unsigned(row.permission),row.enclosure_ns);++shadow_dump;}else shadow_dump=v12::G1GpsShadow::Tail;}
    shadow_capture=capturing;
#endif
    v12::Report row;for(unsigned budget=0;budget<8&&v12::transport_pop(row);++budget){
      n30_window_report(row);
      if(!row.refusal&&(row.kind==1||row.kind==3))v12::public_observer_enqueue(row.bytes,row.length);
      if(!watch::energy::usb())continue; // Keep observers; skip unused USB text/hex work.
      const uint64_t begin=micros();
#if defined(V12_R2_ENABLED) && V12_R2_CONFIG == 13
      if(row.kind==5&&(!v12::log_status().capture_active||!g1_record_budget.emit(row)))continue;
      char diagnostic[v12::G1DiagnosticLineBytes];int rendered=0;
      if(row.kind==21&&row.length==4){
        const auto sequence=uint32_t(v12::g1_diag_le(row.bytes,4));v12::G1ParentEvent event{};
        if(v12::r2_parent_event(sequence,event))rendered=v12::g1_render_parent(diagnostic,sizeof diagnostic,event);
        else rendered=std::snprintf(diagnostic,sizeof diagnostic,"W12_G1_PARENT_MISSING seq=%" PRIu32 " reason=RAM_HISTORY_OVERRUN\n",sequence);
      }else if(row.kind==22)rendered=v12::g1_render_relay_owner(diagnostic,sizeof diagnostic,row);
      else if(row.kind==23)rendered=v12::g1_render_tx_estimate(diagnostic,sizeof diagnostic,row);
      else if(row.kind==24)rendered=v12::g1_render_tx_path(diagnostic,sizeof diagnostic,row);
      else rendered=row.kind==8?v12::g1_render_link(diagnostic,sizeof diagnostic,row):v12::g1_render_scope(diagnostic,sizeof diagnostic,row);
      if(rendered>0&&unsigned(rendered)<sizeof diagnostic){const int n=std::printf("%s",diagnostic);if(n>0)console_bytes+=unsigned(n);const auto work=micros()-begin;console_work+=work;if(work>console_max_us)console_max_us=uint32_t(work);continue;}
#endif
      char hex[2*v12::MaxData+1];const char digits[]="0123456789abcdef";
      for(unsigned i=0;i<row.length;++i){hex[2*i]=digits[row.bytes[i]>>4];hex[2*i+1]=digits[row.bytes[i]&15];}
      hex[2*row.length]=0;
      const int printed=std::printf("W12_V12_CALLBACK callback_us=%" PRIu64 " kind=%u cycle=%" PRIu32
        " handle=%u sid=%u address_type=%u address_le=%02x%02x%02x%02x%02x%02x status=%u rssi=%d actual_bytes=%u retained_bytes=%u refusal=%u"
        " metadata_version=1 metadata_mask=%u props=%u legacy_event_type=%u primary_phy=%u secondary_phy=%u advertised_tx_power_dbm=%d PA_interval=%u"
        " hex=%s physical_tick=UNAVAILABLE"
        " event_counter=UNAVAILABLE selected_generation=UNAVAILABLE authority=NONE\n",
        row.callback_us,unsigned(row.kind),row.cycle,unsigned(row.handle),unsigned(row.sid),unsigned(row.address_type),row.address_le[0],row.address_le[1],row.address_le[2],row.address_le[3],row.address_le[4],row.address_le[5],unsigned(row.status),int(row.rssi),unsigned(row.actual_length),unsigned(row.length),unsigned(row.refusal),
        unsigned(row.metadata_mask),unsigned(row.discovery_props),unsigned(row.legacy_event_type),unsigned(row.primary_phy),unsigned(row.secondary_phy),int(row.advertised_tx_power),unsigned(row.periodic_interval),hex);
      if(printed>0)console_bytes+=unsigned(printed);
      if(row.kind==6){const auto& c=row.rx_stamp;
        std::printf("W12_R2_RX_SHADOW callback_us=%" PRIu64 " handle=%u actual=%u descriptor_tick20=%" PRIu64 " available20=%" PRIu64
          " epoch=%" PRIu32 " sequence=%" PRIu32 " coarse=%" PRIu32 " fine=%u raw_metadata=%u activity=%u map_enclosure_ns=%" PRIu32
          " raw_tick20=%" PRIu64 " refinement_ns=%d refinement_applied=%u event_candidate=%u channel_candidate=%u association_observed=%u event_valid=%u channel_valid=%u edge_calibrated=%u rx_reference_version=1 controller_phy=%u controller_extra_us=%u reference_valid=%u reference_applied=%u output_correction_ns=0 precision=UNAVAILABLE qualified_BLE_training=NONE functional_match=WORKER_ONLY\n",
          row.callback_us,unsigned(row.handle),unsigned(c.actual),c.tick20,c.available20,c.epoch,c.sequence,c.coarse,unsigned(c.fine),unsigned(c.raw_metadata),unsigned(c.activity),c.map_enclosure_ns,
          uint64_t(int64_t(c.raw_tick20())-(c.refinement_applied?c.refinement_ticks:0)),int(c.refinement_ticks)*50,unsigned(c.refinement_applied),unsigned(c.event),unsigned(c.channel),unsigned(c.association_observed),unsigned(c.event_valid),unsigned(c.channel_valid),unsigned(c.edge_calibrated),unsigned(c.phy),unsigned(c.radio_extra_us),unsigned(c.radio_reference_valid),unsigned(c.radio_reference_applied));}
      const uint64_t work=micros()-begin;console_work+=work;if(work>console_max_us)console_max_us=uint32_t(work);
    }
#if defined(V12_R2_ENABLED) && V12_R2_CONFIG == 13
    v12::G1HciTrace hci_row;
    for(unsigned budget=0;budget<8&&v12::g1_hci_pop(hci_row);++budget){
      if(!v12::log_status().capture_active)continue;
      const auto begin=micros();const int n=std::printf("W12_G1_HCI at_us=%" PRIu64 " seq=%" PRIu32 " kind=%u opcode=0x%04x result=%" PRId32 " event=0x%02x duration_us=%" PRIu32 " reference=HCI_API_ONLY\n",
        hci_row.at_us,hci_row.sequence,unsigned(hci_row.kind),unsigned(hci_row.opcode),hci_row.result,unsigned(hci_row.event),hci_row.duration_us);
      if(n>0){console_bytes+=unsigned(n);}
      const auto work=micros()-begin;console_work+=work;if(work>console_max_us)console_max_us=uint32_t(work);
    }
#endif
    const uint64_t now=micros();
#if defined(V12_R2_ENABLED) && V12_R2_CONFIG == 13
    g1_task_diagnostics(now);
#endif
    poll_update_drain(now);
    if(bootrom.nonce&&bootrom.poll(micros(),update_gate.stage==v12::UpdateStage::Ready&&n30_display_power_ready(),v12::watch_completed_frame(),n30_console::drained()==ESP_OK)){
      REG_WRITE(RTC_CNTL_OPTION1_REG,RTC_CNTL_FORCE_DOWNLOAD_BOOT);
      esp_restart();
    }
    if(power_off.ready(update_gate.stage,gpio_get_level(GPIO_NUM_0)==0,now)){
      watch::button_power_stage(5);
      const int rc=n30::power_off();update_gate.stage=v12::UpdateStage::Fault;
      watch::button_power_stage(6,rc);
      v12::fault_watchdog_fatal();std::printf("W12_V12_FATAL reason=POWER_OFF rc=%d\n",rc);
    }
    bool update_ui=now-last_ui>=125000;
    bool ble_retired=false;
    clock_fault_progress(update_ui,ble_retired);
    if(update_ui&&!power_off.requested()){last_ui=now;ui();}
#if defined(V12_R2_ENABLED) && V12_R2_CONFIG == 13
    if(ui_ready&&!power_off.requested()&&now-last_indicator_us>=20000){
      last_indicator_us=now;
      if(!n30_display_minimal()){
        const auto now20=ticks();const auto gps=gnss_pps::activity(now20);
        const auto radio=v12::r2_activity();
        const auto lamps=indicator_model.update(now20,radio.rx,radio.tx,
          radio.requested&&!radio.fault&&!radio.mode_pending,radio.tx_armed,gps.packet20,gps.pps20,gps.fix);
        if(ui_subus&&!lamps.subus)last_ui=0; // Withdraw the header on the next main pass, too.
        ui_subus=lamps.subus;ui_gps_present=false;
        ui_gps_lamps=0;
        // N30 has no physical GNSS/PPS lamps; its RF page uses semantic counters.
      }
    }
#endif
    n30_display_trace_poll();
    n30_window_poll();
    // The LoRa IRQ wakes its own owner. Keep BLE, maintenance and power-off
    // transitions at their original cadence. The counter keeps running.
    const bool idle=ble_retired&&!update_gate.latched()&&!power_off.requested();
    vTaskDelay(pdMS_TO_TICKS(idle?20:1));
  }
}
