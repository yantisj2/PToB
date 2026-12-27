#ifdef PTOB_ESP_P1
#include "qualification_time.hpp"
static ptob::QualificationTime ble_gate;
#endif
#include "native_transport.hpp"
#include "native_device_binding.hpp"
#include "capture_contract.hpp"
#include "bounded_log.hpp"
#ifdef PTOB_W12_SHADOW_HOLDOVER
#include "driver/temperature_sensor.h"
#endif
#include "public_observer.hpp"
#include "native_lora.hpp"
#ifdef PTOB_W12_LORA_RX
#include "w12_lora.hpp"
#ifdef R2_LORA_LR62
#include "lora_signal.hpp"
#endif
#include "dual_timing.hpp"
#include "w12_lora_config.h"
#endif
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
#include "power_off.hpp"
#include "display_second_deadline.hpp"
#ifdef PTOB_RC9
#include "rc9_time.hpp"
#endif
#include "fault_watchdog.hpp"
#ifdef PTOB_W12_SYNC_WATCHDOG
#include "sync_watchdog.hpp"
#endif
#include "driver/gptimer.h"
#include "s3_clock_reference.h"
#ifdef PTOB_W12_FINE_CLOCK
#include "w12_fine_clock.hpp"
extern "C" bool clock_reference_read(uint64_t*);
#endif
#include "driver/gpio.h"
#include "driver/usb_serial_jtag.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "esp_heap_caps.h"
#include "esp_attr.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "gnss_pps.hpp"
#include "w12_device_profile.hpp"
#include "display.hpp"
#if defined(PTOB_HV4) && HV4_BATTERY
#include "battery.hpp"
#endif
#include "w12_button.hpp"
#ifdef PTOB_W12_PORTRAIT
#ifdef PTOB_HV4
#include "menu.hpp"
#else
#include "portrait_menu.hpp"
#endif
#include "portrait_saver.hpp"
#include "portrait_hold.hpp"
#endif
#ifdef PTOB_HV4_PRIMARY
#include "esp_attr.h"
#include "esp_partition.h"
#include "esp_system.h"
#include "journal.hpp"
#include "clock_pair.hpp"
#endif
#include <cstdio>
#include <cstring>
#include <cinttypes>
// ESP-IDF Xtensa reports high-water marks in bytes. Keep the historical
// main_stack_free_words console key compatible; its value is bytes here.
static_assert(sizeof(StackType_t)==1,"W12 main stack watermark unit changed");
namespace {
gptimer_handle_t clock_timer=nullptr;
uint64_t session=0,last_ui=0,console_bytes=0,console_work=0;
w12::DisplaySecondDeadline ui_deadline;
static uint32_t ui_lora_utc=0;static unsigned ui_lora_phase=0;
uint64_t ui_sampled_us=0,ui_utc_us=0,ui_drawn_us=0;uint32_t ui_paint_us=0;
uint32_t console_max_us=0,commands_rejected=0,physical_pps=0;
char factory_text[18]{};
uint8_t page=display_pages::Front;
#ifdef PTOB_W12_PORTRAIT
#ifdef PTOB_HV4
hv4::Menu menu;
bool wake_tap=false;
#else
w12::PortraitMenu menu;
#endif
w12::PortraitSaver saver;
w12::PortraitHold portrait_hold;
void saver_loss(){
 if(saver.active()){page=display_pages::Front;last_ui=0;}
 saver.reset();
}
#ifdef PTOB_HV4_GM
bool shown_gm=true;
#elif defined(PTOB_HV4)
constexpr bool shown_gm=false;
#endif
bool ble_parked=false,shown_ble=false,shown_lora=false,shown_relay=false;
int8_t die_c=INT8_MIN;
#if defined(PTOB_W12_LORA_RX) && PTOB_W12_LORA_ENABLED
constexpr bool portrait_lora=true;
#else
constexpr bool portrait_lora=false;
#endif
#endif
bool identity=false,gps_ready=false,ui_ready=false;
#ifdef V12_R2_ENABLED
v12::R2Dashboard dashboard;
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
w12::PowerOff power_off;
ptob::SourceAbsencePolicy no_time_retention;
v12::ConsoleTicket ticket;
v12::ConsoleFrame response;
uint64_t last_nonce=0,update_completed_us=0;
struct CommandResult {uint64_t nonce=0,admitted_us=0;bool accepted=false;const char* action="STATUS";const char* reason="READ_ONLY";} last_command;
uint64_t ticks(){uint64_t t=0;
#ifdef PTOB_W12_FINE_CLOCK
  return w12_fine_current(&t)?t:0;
#else
  return clock_timer&&gptimer_get_raw_count(clock_timer,&t)==ESP_OK?t:0;
#endif
}
uint64_t micros(){const int64_t t=esp_timer_get_time();return t>0?uint64_t(t):0;}
#ifdef PTOB_G1_PPS_DIAGNOSTIC
v12::G1PpsDiagnostic production_pps_diagnostic;
#ifdef PTOB_HV4
hv4::Tails hv4_tails;
#endif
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
#ifdef PTOB_HV4
  hv4_tails.edge(score.row.session,score.map.scope,edge.tick,
                 score.row.reason==v12::G1GpsShadow::Ok,score.row.phase_ns);
#endif
#ifdef PTOB_W12_LORA_RX
  w12::dual_timing_pps(edge,score,ref.epoch,ref.second);
#else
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
    " relative_phase_ns=%" PRId32 " receiver_phase_ns=%" PRId32 " output_phase_ns=%" PRId32 " output_correction_ns=%" PRId32 " receive_correction_ns=%" PRId32 " raw_relative_phase_ns=%" PRId32
    " GPS_epoch=%" PRIu32 " rmc20=%" PRIu64 " rmc_second=%" PRIu32
    " clock=PRODUCTION_G1_ACTUATOR association=EMPIRICAL_UNCALIBRATED RF_bound=UNKNOWN UTC_bound=UNKNOWN BLE_training=NONE\n",
    edge.number,edge.tick,edge.raw_extended,edge.map_bracket_ns,unsigned(score.map_valid),unsigned(r.reason),unsigned(r.reference),
    unsigned(r.following),unsigned(r.permission),r.session,m.root,m.boot,m.source,m.train,m.scope,m.clock.tick,m.lo,m.active,m.until,m.permission,
    m.clock.epoch,m.clock.phase,rate_mppb,unsigned(rate_known),m.clock.utc_offset,
    r.phase_ns,receiver_phase,output_phase,m.clock.output_correction_ns,m.clock.receiver_phase_ns,v12::G1PpsDiagnostic::phase(score.relative_ns-m.clock.receiver_phase_ns),ref.epoch,ref.rmc20,ref.second);
#endif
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
#if !defined(PTOB_W12_LORA_RX) || !defined(PTOB_G1_PPS_DIAGNOSTIC)
  const auto followed=v12::r2_status();const auto comparison=v12::r2_shadow_pps(followed,edge.tick,ticks(),edge.mapped);
  std::printf("W12_R2_PPS_SHADOW number=%" PRIu32 " mapped20=%" PRIu64 " model_available20=%" PRIu64
    " root_identity=%016" PRIx64 " root_boot=%016" PRIx64 " source_epoch=%" PRIu32 " publication=%" PRIu32
    " BLE_prediction_valid=%u modulo_error_ns=%" PRId64 " association=UNKNOWN bias=UNKNOWN absolute_UTC=UNQUALIFIED BLE_training=NONE GNSS_aided_this_boot=%u\n",
    edge.number,edge.tick,followed.model_available20,followed.root_identity,followed.root_boot,followed.source_epoch,followed.publication,unsigned(comparison.valid),comparison.modulo_ns,unsigned(gnss_pps::ble_aided()));
  v12::r2_pps(edge.tick,ticks(),micros(),edge.mapped);
#endif
#ifdef PTOB_G1_PPS_DIAGNOSTIC
  score_production_pps_diagnostic(edge);
#endif
#endif
  if(physical_pps!=UINT32_MAX)++physical_pps;
#if !defined(PTOB_W12_LORA_RX) || !defined(PTOB_G1_PPS_DIAGNOSTIC)
  std::printf("W12_V12_PPS number=%" PRIu32 " physical_raw80=%" PRIu32 " raw_extended80=%" PRIu64
    " mapped20=%" PRIu64 " map_available20=%" PRIu64 " enclosure_ns=%" PRIu32
    " mapped=%u physical_bias=UNKNOWN independent_output=UNAVAILABLE BLE_training=NONE\n",
    edge.number,edge.capture,edge.raw_extended,edge.tick,edge.anchor_available,edge.map_bracket_ns,unsigned(edge.mapped));
#endif
}
#if defined(PTOB_RC9) || defined(PTOB_W12_LORA_RX)
[[gnu::noinline]] void diagnostic_header(uint64_t nonce,uint64_t begin){
 const auto next=ticket.issue(begin);
 v12::frame_begin(response,nonce,next,begin,factory_text,session,V12_SOURCE_REVISION,V12_BUILD_ID);
}
[[gnu::noinline]] void diagnostic_mesh_prefix(const v12::R2Status& mesh,bool locked){
 response.format("W12_R2_STATUS profile=%s enrollment_sha=%s self=3 client_capabilities=0 client_control=0 source=0 serving=0 group_id=%016" PRIx64 " key_epoch=%" PRIu32 " client_identity=%016" PRIx64 " fault=%u rc7_flags=%" PRIu32 " ble_lock=%u service_until=%" PRIu64 " corrected_until=%" PRIu64 " anchor_until=%" PRIu64,V12_R2_PROFILE,V12_R2_ENROLLMENT_SHA,mesh.group_id,mesh.key_epoch,mesh.client_identity,unsigned(mesh.fault),mesh.rc7_server_flags,unsigned(locked),mesh.service_until_us,mesh.g1_corrected_until_us,mesh.g1_anchor_deadline_us);
}
[[gnu::noinline]] void diagnostic_device(){
 response.format("\nW12_V12_STATUS factory=%s source=%s build=%s session=%016" PRIx64 " GPS_inputs=%u",factory_text,V12_SOURCE_REVISION,V12_BUILD_ID,session,unsigned(gps_ready));
}
[[gnu::noinline]] void ui_clock_frame(const v12::R2Status& mesh){
#ifndef R2_TZ_WIRE
 (void)mesh;
#endif
#ifdef PTOB_W12_PORTRAIT
#ifdef R2_TZ_WIRE
 response.format("W12_UI_CLOCK display_tz_id=%u display_tz_offset=%d ",unsigned(mesh.portrait_zone.id),int(mesh.portrait_zone.offset_min));
#else
 response.format("W12_UI_CLOCK ");
#endif
 response.format("lamp_mask=%d hold_view=%u ",display_packet_lamp_mask(),
                 unsigned(portrait_hold.visible?2:portrait_hold.active?1:0));
#else
 response.format("W12_UI_CLOCK ");
#endif
#ifdef R2_TZ_WIRE
 response.format("page=%u valid=%u UTC=%" PRIu32 " sampled_us=%" PRIu64 " UTC_us=%" PRIu64 " drawn_us=%" PRIu64 " paint_us=%" PRIu32 " next_us=%" PRIu64 " phase=UTC_SECOND lui=%u/%u tz_id=%u tz_offset=%d tz_until=%" PRIu64 " tz_rx=%u tz_conflicts=%u\n",unsigned(page),unsigned(ui_valid),ui_utc,ui_sampled_us,ui_utc_us,ui_drawn_us,ui_paint_us,ui_deadline.deadline(),ui_lora_phase,unsigned(ui_lora_utc),unsigned(mesh.tz.id),int(mesh.tz.offset_min),mesh.tz_until_us,unsigned(mesh.tz_received),unsigned(mesh.tz_conflicts));
#else
 response.format("page=%u valid=%u UTC=%" PRIu32 " sampled_us=%" PRIu64 " UTC_us=%" PRIu64 " drawn_us=%" PRIu64 " paint_us=%" PRIu32 " next_us=%" PRIu64 " phase=UTC_SECOND lui=%u/%u\n",unsigned(page),unsigned(ui_valid),ui_utc,ui_sampled_us,ui_utc_us,ui_drawn_us,ui_paint_us,ui_deadline.deadline(),ui_lora_phase,unsigned(ui_lora_utc));
#endif
}
[[gnu::noinline]] void diagnostic_finish(const v12::R2Status& mesh){
 ui_clock_frame(mesh);
 response.format("W12_V12_COMMAND nonce=%016" PRIx64 " action=%s accepted=%u reason=%s admitted_us=%" PRIu64 " NVS=PRESERVED\n",last_command.nonce,last_command.action,unsigned(last_command.accepted),last_command.reason,last_command.admitted_us);
 v12::frame_submit_rc9(response);
}
#endif
#ifdef PTOB_RC9
[[gnu::noinline]] void rc9_status_frame(uint64_t nonce,uint64_t begin){
 diagnostic_header(nonce,begin);
 const auto mesh=v12::r2_status();const auto r=v12::r2_rc9_status();w12_lora_view l;w12_lora_snapshot(l);
 diagnostic_mesh_prefix(mesh,w12::ble_locked(mesh,micros()));
 diagnostic_device();
 response.format("\nW12_RC9_STATUS sampled_us=%" PRIu64 " UTC_us=%" PRIu64 " until_us=%" PRIu64 " valid=%u following=%u fault=%u\n",r.sampled_us,r.utc_us,r.until_us,unsigned(r.valid),unsigned(r.following),unsigned(r.fault));
 response.format("W12_RC9_ORIGIN server=%016" PRIx64 " server_boot=%016" PRIx64 " root=%016" PRIx64 " root_boot=%016" PRIx64 " source_epoch=%" PRIu32 " emitter=%016" PRIx64 " emitter_boot=%016" PRIx64 "\n",r.server,r.server_boot,r.root,r.root_boot,r.source_epoch,r.emitter,r.emitter_boot);
 response.format("W12_RC9_QUALITY assurance=%u authority=%u metadata_known=%u upstream_link_rms_ns=%" PRIu32 " bound=UNKNOWN\n",unsigned(r.assurance),unsigned(r.authority),unsigned(r.metadata_known),r.rms_ns);
 response.format("W12_RC9_COUNTERS sequence=%" PRIu32 " accepted=%" PRIu32 " rejected=%" PRIu32 "\n",r.sequence,r.accepted,r.rejected);
 response.format("W12_RC9_LEASE until_us=%" PRIu64 " clients=%u serving=%u service_flags=%u radio_hold_ms=%" PRIu32 "\n",r.client_until_us,unsigned(r.clients),unsigned(r.serving),unsigned(r.service_flags),l.rc9_hold_remaining_ms);
 response.format("W12_RC9_CONTRACT wire=1 source=RC8 hops=1 precision=UNKNOWN BLE_training=NONE GM=NONE LoRa_TX=OFF lora_active=%u lora_accepted=%" PRIu32 " lora_rms_ns=%" PRIu32 "\n",unsigned(l.active),l.accepted,l.link_rms_ns);
 diagnostic_finish(mesh);
}
#endif
#ifdef PTOB_W12_LORA_RX
[[gnu::noinline]] void lora_status_frame(uint64_t nonce,uint64_t begin){
 diagnostic_header(nonce,begin);
 const auto mesh=v12::r2_status();const auto source_now=micros();const auto refusal=w12::ble_lock_refusal(mesh,source_now);
 v12::G1ParentEvent parent{},next_parent{};uint32_t parent_cursor=0;
 for(unsigned n=0;n<8&&v12::r2_parent_next(parent_cursor,next_parent);++n){parent=next_parent;parent_cursor=parent.sequence;}
 diagnostic_mesh_prefix(mesh,refusal==0);
 response.format(" dual_schema=3 ble_refusal=%" PRIu32 " ble_why=%s parent_seq=%" PRIu32 " parent_at_us=%" PRIu64 " parent_reason=%u parent_why=%s parent_peer=%016" PRIx64 " parent_root=%016" PRIx64 " parent_boot=%016" PRIx64 " parent_epoch=%" PRIu32 " parent_train=%" PRIu32 " parent_depth=%u parent_ring=8 parent_view=RING8 observer_limit_us=250000 authority=BLE_ONLY",refusal,w12::ble_lock_reason(refusal),parent.sequence,parent.at,unsigned(parent.reason),parent.sequence?v12::g1_parent_reason(parent.reason):"NONE",parent.to.peer,parent.to.root,parent.to.boot,parent.to.source,parent.to.train,unsigned(parent.to.depth));
 w12::dual_timing_diag(response,ticks());
#ifdef PTOB_ESP_P1
 response.format(" gate_us=%" PRIu64 " gate_down=%" PRIu64 " gate_gap=%" PRIu64 " gate_losses=%" PRIu32 " gate_open=%u",
   ble_gate.at,ble_gate.down,ble_gate.max_gap,ble_gate.losses,unsigned(ble_gate.qualified));
#endif
 const auto wd=v12::fault_watchdog_status();const auto absence=no_time_retention.view();
 response.format(" wd_sampled_us=%" PRIu64 " wd_main_at_us=%" PRIu64 " wd_host_at_us=%" PRIu64 " wd_host_expected=%u wd_sync_expected=%u wd_sync_until_us=%" PRIu64 " wd_last_sync_us=%" PRIu64 " wd_fault_since_us=%" PRIu64 " wd_fault_elapsed_us=%" PRIu64 " wd_no_time_since_us=%" PRIu64 " wd_no_time_elapsed_us=%" PRIu64 " wd_no_time_limit_us=720000000 wd_minimum_us=5000000 wd_stall_us=5000000 wd_mask=%" PRIu32 " wd_first_mask=%" PRIu32 " wd_previous_mask=%" PRIu32 " wd_restarts=%" PRIu32 " wd_previous_boot=%016" PRIx64 " wd_previous_elapsed_us=%" PRIu64 " wd_previous_api=%u wd_previous_rc=%" PRId32 " absence_learned=%u absence_rx_healthy=%u absence_expected=%u ble_recoveries=%" PRIu32 "",wd.sampled_us,wd.main_at_us,wd.host_at_us,unsigned(wd.host_expected),unsigned(wd.sync_expected),wd.sync_until_us,wd.last_sync_us,wd.fault_since_us,wd.fault_elapsed_us,wd.no_time_since_us,wd.no_time_elapsed_us,wd.mask,wd.first_mask,wd.previous_mask,wd.restarts,wd.previous_boot,wd.previous_elapsed_us,unsigned(wd.previous_api),wd.previous_rc,unsigned(absence.learned),unsigned(absence.healthy_rx),unsigned(absence.expected),mesh.w12_ble_recoveries);
 response.format(" ble_root=%016" PRIx64 " ble_boot=%016" PRIx64 " ble_epoch=%" PRIu32 " ble_publication=%" PRIu32 " ble_origin=%" PRIu64 " ble_quality_scope=%" PRIu32,mesh.root_identity,mesh.root_boot,mesh.source_epoch,mesh.publication,mesh.g1_clock_origin,mesh.g1_relative_quality.scope_generation);
 uint32_t returned=0,read_lost=0;parent_cursor=0;const auto oldest=parent.sequence>8?parent.sequence-7:1;uint32_t expected=oldest;
 for(;returned<8&&v12::r2_parent_next(parent_cursor,next_parent)&&next_parent.sequence<=parent.sequence;++returned){
  if(next_parent.sequence>expected)read_lost+=next_parent.sequence-expected;
  expected=next_parent.sequence==UINT32_MAX?UINT32_MAX:next_parent.sequence+1;parent_cursor=next_parent.sequence;
  const auto& a=next_parent.from;const auto& b=next_parent.to;
  response.format(" parent%u=%" PRIu32 "/%" PRIu64 "/%u/%016" PRIx64 "/%016" PRIx64 "/%016" PRIx64 "/%" PRIu32 "/%" PRIu32 "/%u/%016" PRIx64 "/%016" PRIx64 "/%016" PRIx64 "/%" PRIu32 "/%" PRIu32 "/%u",unsigned(returned),next_parent.sequence,next_parent.at,unsigned(next_parent.reason),a.peer,a.root,a.boot,a.source,a.train,unsigned(a.depth),b.peer,b.root,b.boot,b.source,b.train,unsigned(b.depth));
 }
 if(parent.sequence>parent_cursor)read_lost+=parent.sequence-(parent_cursor?parent_cursor:oldest-1);
 const auto count=returned;
 static constexpr char empty_scope[]="0000000000000000/0000000000000000/0000000000000000/0/0/0";
 for(;returned<8;++returned)response.format(" parent%u=0/0/0/%s/%s",unsigned(returned),empty_scope,empty_scope);
 response.format(" parent_returned=%" PRIu32 " parent_overwritten=%" PRIu32 " parent_read_lost=%" PRIu32 " parent_encoding=SEQ_AT_REASON_FROM6_TO6_V1",count,parent.sequence>8?parent.sequence-8:0,read_lost);
 diagnostic_device();
 response.format(" heap_free=%u heap_largest=%u\n",unsigned(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),unsigned(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)));
 w12_lora_diagnostics(response);
 diagnostic_finish(mesh);
}
#endif

[[gnu::noinline]] void status(uint64_t nonce,uint64_t begin){
  const uint64_t next=ticket.issue(begin);
  v12::frame_begin(response,nonce,next,begin,factory_text,session,V12_SOURCE_REVISION,V12_BUILD_ID);const auto s=v12::transport_status();
  const auto gps=gnss_pps::shadow_view(ticks());
  const auto log=v12::log_status();
  const auto lora=v12::lora_status();
  const auto direct=v12::direct_status();
  const auto tx=v12::diagnostic_tx_status();
  const auto wd=v12::fault_watchdog_status();
#ifdef V12_R2_ENABLED
  const auto mesh=v12::r2_status();
#if V12_R2_CONFIG == 13
  response.format(

    "W12_R2_STATUS profile=%s enrollment_sha=%s self=%u mode=%u requested=%u scan=%u advertising=%u sync_pending=%u synced=%u connecting=%u connections=%"
    PRIu32
    " owner_busy=%u off_ack=%u fault=%u coordinator=%u root=%u standby=%u members=%u role=%u serving=%u following=%u source=%u boot_client=%u boot_client_attempted=%u boot_client_cancelled=%u group_member=%u group_id=%016"
    PRIx64 " key_epoch=%" PRIu32 " client_identity=%016" PRIx64 " joined_peer=%016" PRIx64 " joined_boot=%016" PRIx64 " join_attempts=%" PRIu32
    " join_accepts=%" PRIu32 " join_rejected=%" PRIu32 " join_busy=%" PRIu32
    " client_capabilities=%u client_control=%u g1_connection_owner_revision=3 g1_pending_disconnects=%" PRIu32 " g1_pending_link_teardowns=%" PRIu32
    " g1_cancel_calls=%" PRIu32 " g1_cancel_rc=%" PRId32 " g1_sdk_connect_pending=%u g1_last_disconnect_reason=%" PRId32 " g1_last_disconnect_at_us=%"
    PRIu64 " g1_discovery_diagnostic_revision=1 g1_adv_callbacks=%" PRIu32
#ifndef PTOB_W12_LORA_RX
    " g1_adv_incomplete=%" PRIu32 " g1_adv_long=%" PRIu32 " g1_adv_nonrandom=%" PRIu32 " g1_discovery_checked=%" PRIu32 " g1_group_records=%" PRIu32 " g1_last_adv_at_us=%" PRIu64 " g1_last_group_at_us=%" PRIu64
#endif
    " g1_sdk_scan_active=%u g1_last_group_id=%016" PRIx64 " g1_last_key_epoch=%" PRIu32 " root_boot=%016" PRIx64 " root_identity=%016" PRIx64 " source_epoch=%"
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
    " listening_percent=%u g1_rearm=%" PRIu32 " g1_join=%" PRIu32 "/%" PRIu32 " cal=%d/%u rxcal=%d pcfg=%08" PRIx32
#ifdef V12_R2_RC7_TX_ESTIMATE_LAB
    " rs7=%08" PRIx32 "/%08" PRIx32 "/%08" PRIx32 " rcq=%" PRIu32 "/%" PRIu32 "/%" PRIu32 "/%u"
#endif
    " path7=%s sel7=%u/%d/%d/%u"
    " event_capture=SHADOW_ONLY precision=UNAVAILABLE RF_quiet=UNKNOWN WiFi=OFF PTS=OFF\n",
    V12_R2_PROFILE,V12_R2_ENROLLMENT_SHA,unsigned(mesh.self),unsigned(mesh.mode),unsigned(mesh.requested),unsigned(mesh.scan),unsigned(mesh.advertising),unsigned(mesh.sync_pending),unsigned(mesh.synced),unsigned(mesh.connecting),mesh.connections,unsigned(mesh.owner_busy),
    unsigned(mesh.off_ack),unsigned(mesh.fault),unsigned(mesh.coordinator),unsigned(mesh.root),unsigned(mesh.standby),unsigned(mesh.members),unsigned(mesh.role),unsigned(mesh.serving),unsigned(mesh.following),unsigned(mesh.source),unsigned(mesh.boot_client),unsigned(mesh.boot_client_attempted),
    unsigned(mesh.boot_client_cancelled),unsigned(mesh.group_member),mesh.group_id,mesh.key_epoch,mesh.client_identity,mesh.joined_peer,mesh.joined_boot,mesh.join_attempts,mesh.join_accepts,mesh.join_rejected,mesh.join_busy,unsigned(mesh.client_capabilities),
    unsigned(mesh.client_control),mesh.g1_pending_disconnects,mesh.g1_pending_link_teardowns,mesh.g1_cancel_calls,mesh.g1_cancel_rc,unsigned(mesh.g1_sdk_connect_pending),mesh.g1_last_disconnect_reason,mesh.g1_last_disconnect_at_us,mesh.g1_adv_callbacks,
#ifndef PTOB_W12_LORA_RX
    mesh.g1_adv_incomplete,mesh.g1_adv_long,mesh.g1_adv_nonrandom,mesh.g1_discovery_checked,mesh.g1_group_records,mesh.g1_last_adv_at_us,mesh.g1_last_group_at_us,
#endif
    unsigned(mesh.g1_sdk_scan_active),mesh.g1_last_group_id,mesh.g1_last_key_epoch,mesh.root_boot,mesh.root_identity,mesh.source_epoch,mesh.publication,mesh.service_until_us,
    unsigned(mesh.peer_mtu_min),unsigned(mesh.precision_interval_units),unsigned(mesh.precision_hz),mesh.schedule_descriptor,mesh.peer_losses,mesh.setup_retries,unsigned(mesh.last_api),mesh.last_api_rc,unsigned(mesh.last_api_peer),mesh.last_api_at_us,unsigned(mesh.link_mask),unsigned(mesh.gatt_mask),
    unsigned(mesh.first_error_api),mesh.first_error_rc,mesh.first_error_at_us,mesh.scan_retry_deadline_us,mesh.adv_retry_deadline_us,mesh.drops,mesh.discoveries,mesh.pa_reports,mesh.p1_authenticated,mesh.p1_refused,mesh.api_errors,unsigned(mesh.lease.deadline_exceeded),
    mesh.lease.stop_generation,mesh.lease.stop_completed,mesh.client.generation,mesh.client.request_id,unsigned(mesh.client.pending),unsigned(mesh.client.running),unsigned(mesh.client.stopping),mesh.client.admitted_us,mesh.client.start_deadline_us,mesh.client.started_us,mesh.client.stop_requested_us,mesh.client.stop_deadline_us,
    mesh.client.completed_us,mesh.client.stop_generation,mesh.client.stop_completed,unsigned(mesh.client.deadline_exceeded),unsigned(mesh.rx_capture.installed),unsigned(mesh.rx_capture.armed),mesh.rx_capture.fault,mesh.rx_capture.calls,mesh.rx_capture.candidates,mesh.rx_capture.matched,mesh.rx_capture.missed,mesh.rx_capture.ambiguous,
    mesh.rx_capture.overflow,mesh.rx_capture.epoch,mesh.rx_capture.peak,mesh.rx_capture.hook_max_cycles,mesh.host_stack_min_bytes,mesh.host_stack_configured_bytes,mesh.discipline_accepted,mesh.discipline_refused,mesh.rms_ns,mesh.hold_ms,mesh.hold_samples,mesh.g1_anchor_deadline_us,
    mesh.g1_anchor_guard_us,unsigned(mesh.g1_refresh_needed),unsigned(mesh.g1_refresh_urgent),mesh.g1_refresh_attempts,mesh.g1_window_start_us,mesh.g1_window_closed_us,mesh.g1_window_max_owned_us,mesh.g1_windows,mesh.g1_window_misses,mesh.g1_quiet_faults,mesh.g1_relay_authenticated,mesh.g1_relay_refused,unsigned(mesh.rc7_exclude_direct_gm),unsigned(mesh.rc7_bound),unsigned(mesh.rc7_depth),mesh.rc7_capabilities,mesh.rc7_requests,mesh.rc7_responses,mesh.rc7_pending,mesh.rc7_lease_until_us,mesh.rc7_renew_at_us,unsigned(mesh.rc7_delivery),mesh.rc_parent.target,mesh.rc_parent.generation,unsigned(mesh.rc_parent.state),mesh.rc_parent.deadline_us,mesh.rc_parent.completed_us,unsigned(mesh.rc_parent.relay),unsigned(mesh.g1_listening_percent),mesh.g1_recovery.rearms,mesh.rx,mesh.tx,int(mesh.g1_clock_model.output_correction_ns),unsigned(mesh.g1_clock_model.output_correction_ns!=0),int(mesh.g1_clock_model.receiver_phase_ns),uint32_t(v12::rc7_provisional_config().id>>32)
#ifdef V12_R2_RC7_TX_ESTIMATE_LAB
    ,mesh.rc7_server_flags,mesh.rc7_server_publication,mesh.rc7_server_admissions,mesh.rc7_admission_overlaps,mesh.rc7_quarantine_active,mesh.rc7_quarantine_timeouts,unsigned(mesh.g1_first_fault_site)
#endif
    ,mesh.rc7_path_hex,unsigned(mesh.g1_parent_entries),int(mesh.g1_parent_score),int(mesh.g1_parent_best),unsigned(mesh.g1_parent_reason)
    );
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
    " authority=NONE precision=UNAVAILABLE WiFi=OFF PTS=OFF"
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
  const auto gps_activity=gnss_pps::activity(ticks());
#ifdef V12_GPS_SHADOW_OBSERVER
  const auto sh=gps_comparison.view();
  response.format("W12_V12_GPS inputs=%u coarse=%u PPS=%" PRIu32 " rx=%" PRIu32 " gps_fix=%u ui_lamps=%u aid=%u sh_n=%" PRIu32
    " sh_session=%" PRIu32 " sh_mean_ns=%" PRId32 " sh_rms_ns=%" PRIu32 " sh_max_ns=%" PRIu32 " sh_reason=%u sh_edges=%" PRIu32 " sh_over=%" PRIu32 " precision=UNAVAILABLE\n",
    unsigned(gps_ready),unsigned(gps.valid),physical_pps,gps_activity.packets,unsigned(gps_activity.fix),unsigned(ui_gps_lamps),gnss_pps::aid_state(),sh.samples,sh.session,sh.mean_ns,sh.rms_ns,sh.max_ns,unsigned(sh.reason),sh.edges,sh.overwritten);
#else
#ifdef PTOB_HV4_GM
  const auto gm=hv4::gm::status();
  response.format("W12_V12_GPS profile=%s pending=%u menu=%u hold_pct=%u button=%u min_hop=%u status_q=%" PRIu32 " status_err=%" PRIu32 " gm_tx=%s hot=%u backup_hot=%u pubs=%u joins=%u why=%u leader=%016" PRIx64 " leader_boot=%016" PRIx64
      " dwell_s=%" PRIu32 " eligible=%u blockers=%u accepted=%" PRIu32 " failed=%u ",
      mesh.gm_enabled?"GM":"RC",unsigned(mesh.gm_changing),unsigned(menu.item),unsigned(menu.progress),
      unsigned(gpio_get_level(GPIO_NUM_0)==0),unsigned(mesh.hv4_min_hop),mesh.gm_queued,mesh.gm_errors,
      gm.serving?"EST":"OFF",unsigned(gm.armed),unsigned(gm.fallback),unsigned(gm.sent),unsigned(gm.clients),unsigned(gm.reason),
      gm.leader,gm.boot,gm.dwell,unsigned(gm.eligible),unsigned(gm.blockers),gm.accepted,unsigned(gm.failed));
#ifdef PTOB_HV4_PRIMARY
  response.format("nominee=%016" PRIx64 " pref_s=%u peer_age_ms=%u peer_prio=%u peer_flags=%u gm_zone_min=%d ",
      gm.nominee,unsigned(gm.preference_s),unsigned(gm.status_age_ms),unsigned(gm.priority),unsigned(gm.flags),int(gm.zone_minutes));
#endif
#else
  response.format("W12_V12_GPS ");
#endif
  response.format("inputs=%u coarse=%u PPS=%" PRIu32 " utc_ns=%" PRId64
    " pps_age_ticks=%" PRIu64 " rmc_age_ticks=%" PRIu64 " enclosure_ns=%" PRIu32
    " rx=%" PRIu32 " gps_fix=%u ui_lamps=%u aid=%u precision=UNAVAILABLE\n",
    unsigned(gps_ready),unsigned(gps.valid),physical_pps,gps.ns,gps.pps_age_ticks,gps.rmc_age_ticks,gps.map_bracket_ns,gps_activity.packets,unsigned(gps_activity.fix),unsigned(ui_gps_lamps),gnss_pps::aid_state());
#endif
#if defined(V12_R2_ENABLED) && V12_R2_CONFIG == 13
#ifdef PTOB_W12_LORA_RX
  w12_lora_view lv;w12_lora_snapshot(lv);
  response.format("W12_V12_LORA_STATUS enabled=%u initialized=%u failed=%u requested=%u worker_busy=%u off_ack=%u generation=%" PRIu32 " acknowledged_generation=%" PRIu32 " errors=%" PRIu32 " mode=%u state=%u rx=%" PRIu32 " accepted=%" PRIu32 " crc=%" PRIu32 " invalid=%" PRIu32 " error=%" PRId32 " stack=%" PRIu32 " rms_ns=%" PRIu32 " utc_us=%" PRIu64 " until_us=%" PRIu64 " auto=%u/%" PRIu32 " TX=OFF RF=UNQUALIFIED\n",
   unsigned(lora.enabled),unsigned(lora.initialized),unsigned(lora.failed),unsigned(lora.requested),unsigned(lora.worker_busy),unsigned(lora.off_acknowledged),lora.request_generation,lora.off_ack_generation,lora.radio_errors,unsigned(lv.mode),unsigned(lv.state),lv.rx_done,lv.accepted,lv.crc_bad,lv.invalid_capture,lv.error,lv.stack_unused,lv.link_rms_ns,lv.utc_us,lv.until_us,unsigned(lv.ble_locked),lv.transition_remaining_ms);
#else
  response.format("W12_V12_LORA_STATUS enabled=%u initialized=%u failed=%u requested=%u worker_busy=%u off_ack=%u"
    " generation=%" PRIu32 " acknowledged_generation=%" PRIu32 " errors=%" PRIu32 " TX=OFF RF=UNQUALIFIED\n",
    unsigned(lora.enabled),unsigned(lora.initialized),unsigned(lora.failed),unsigned(lora.requested),unsigned(lora.worker_busy),unsigned(lora.off_acknowledged),lora.request_generation,lora.off_ack_generation,lora.radio_errors);
#endif
#else
  response.format("W12_V12_LORA_STATUS enabled=%u initialized=%u failed=%u packets=%" PRIu32
    " requested=%u worker_busy=%u off_ack=%u generation=%" PRIu32 " acknowledged_generation=%" PRIu32 " crc=%" PRIu32 " malformed=%" PRIu32 " errors=%" PRIu32 " status=%d work_max_us=%" PRIu64
    " busy_timeout_ms=5 SPI=SPI2 DMA=AUTO RX_only=1 TX=OFF physical_timestamp=UNAVAILABLE authority=NONE BLE_update=0\n",
    unsigned(lora.enabled),unsigned(lora.initialized),unsigned(lora.failed),lora.packets,unsigned(lora.requested),unsigned(lora.worker_busy),unsigned(lora.off_acknowledged),lora.request_generation,lora.off_ack_generation,lora.crc_errors,
    lora.malformed,lora.radio_errors,int(lora.status),lora.work_max_us);
#endif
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
  v12::frame_submit(response);
}
[[gnu::noinline]] void ui(){
  if(!ui_ready)return;
  const auto s=v12::transport_status();const auto gps=gnss_pps::shadow_view(ticks());
  uint64_t selected_utc=0,selected_at=micros();
  DisplayState state;state.page=page;state.unit_label=v12::native_device_binding()->label;
  state.role="V12 UNQUAL";state.basic_profile=true;state.ble_rx_enabled=s.radio_requested;
  state.scan=s.client.scan;state.basic_callbacks=s.reports;state.basic_queue_drops=s.queue_drops;
#ifdef V12_R2_ENABLED
  const auto mesh=v12::r2_status();const auto mesh_at=micros();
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
  if(gps.valid){selected_utc=uint64_t(gps.ns/1000);state.valid=true;state.utc=uint32_t(gps.ns/1000000000LL);
    state.timing_source=DisplayState::Gps;state.gps_source=true;}
#ifdef V12_R2_ENABLED
  dashboard.apply(state,mesh);selected_utc=mesh.follower_utc_us;selected_at=mesh_at;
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
  ui_subus=lamps.subus;ui_gps_present=lamps.gps;
  ui_gps_lamps=uint8_t(lamps.pps)|(uint8_t(lamps.rx)<<1)|(uint8_t(lamps.tx)<<2);
#endif
#endif
#ifdef PTOB_W12_DUAL_UI
  state.lora_sampled_us=micros();
  state.precision_fine=
#ifdef PTOB_W12_FINE_CLOCK
   true;
#else
   false;
#endif
  state.precision_live=w12::synchronized_until(mesh,micros())!=0;
#ifdef PTOB_W12_PORTRAIT
#ifdef PTOB_HV4
#include "dashboard.inc"
#endif
  state.temperature_c=die_c;
#ifdef PTOB_HV4_GM
  shown_gm=mesh.gm_enabled;
#endif
  state.menu_item=menu.item;state.menu_progress=menu.progress;state.menu_feedback=menu.feedback;
  state.lora_supported=portrait_lora;
  shown_ble=state.ble_rx_enabled;shown_relay=state.r2_relay_only;
  state.ble_model_live=state.precision_live&&mesh.portrait_status_at&&now_us>=mesh.portrait_status_at&&
      now_us-mesh.portrait_status_at<w12::SyncSnapshotMaxUs;
  state.ble_model_utc=uint32_t(mesh.follower_utc_us/1000000);
  state.ble_model_rms=state.ble_model_live&&mesh.g1_corrected_until_us>now_us?state.rms_ns:UINT32_MAX;
  state.cadence_hz=uint8_t(std::min<unsigned>(mesh.precision_hz,255));
  state.packet_mask=radio.packet_mask;
  if(mesh.portrait_status_at&&now_us>=mesh.portrait_status_at&&now_us-mesh.portrait_status_at<w12::SyncSnapshotMaxUs){
   state.clients=mesh.portrait_clients;
   if(!mesh.fault&&!mesh.rc_parent.pending()&&now_us>=mesh.portrait_signal_at&&now_us-mesh.portrait_signal_at<2000000)
    state.signal_bars=mesh.portrait_bars;
  }
  if(mesh.g1_retained_estimate&&mesh.g1_estimate_observed_us&&mesh_at>=mesh.g1_estimate_observed_us)
   state.portrait_hold_s=uint32_t((mesh_at-mesh.g1_estimate_observed_us)/1000000);
#endif
  if(state.precision_live){state.precision_rate_ppb=int32_t(std::llround(mesh.g1_clock_model.rate));}
#ifdef PTOB_W12_LORA_RX
  w12_lora_view lv;w12_lora_snapshot(lv);uint64_t lora_utc=0;
  state.lora_mode=lv.mode;
#ifdef R2_LORA_DUAL_PROFILE
  state.lora_mr=lv.mr;state.lora_sr=lv.sr;state.lora_hf=lv.hf;
#endif
#ifdef PTOB_W12_PORTRAIT
  shown_lora=state.lora_requested=lv.mode!=uint8_t(w12::LoRaMode::KeepOff);
#endif
  const auto lora_now=micros();
  state.lora_time_valid=w12::lora_time(lv,lora_now,lora_utc);
  state.lora_ui_phase=w12::lora_ui_phase(lv,PTOB_W12_LORA_ENABLED!=0,lora_now,state.lora_time_valid,mesh.fault);
  state.lora_time_valid=state.lora_ui_phase==w12::LoRaUiPhase::Live;
#if defined(PTOB_HV4) && W12_GNSS_VERIFIED_INPUTS
  if(state.lora_time_valid&&panel.pps&&panel.fix)
    panel.lora_phase=w12::hv4_lora_phase(lv,indicator_tick,local.generation);
#endif
  state.lora_sampled_us=lora_now;state.lora_utc_us=state.lora_ui_phase==w12::LoRaUiPhase::Live?lora_utc:0;state.lora_emitter=lv.metadata_known?v12::R2Dashboard::name(lv.emitter):"NONE";
  state.lora_pair_age_ms=lv.age_ms;state.lora_meta_age_ms=lv.snapshot_age_ms;state.lora_fit_span_ms=lv.fit_span_ms;state.lora_rx_done=lv.rx_done;state.lora_link_rms_ns=lv.link_rms_ns;state.lora_link_samples=lv.link_samples;state.lora_crc=lv.crc_bad;
  const auto common_tick=ticks();
  const auto& common=w12::dual_timing_segment(common_tick);
  const auto common_ns=common.at(common_tick);
  const bool ble_hold=w12::dual_timing_ble_hold(common_tick);
  if(common_ns){
   const auto mode=common.mode_at(common_tick);
   selected_utc=common_ns/1000;selected_at=micros();
   state.valid=true;state.utc=uint32_t(common_ns/1000000000);state.gps_source=false;
   state.precision_lora=mode==w12::ClockMode::LoRa;
   state.precision_live=mode!=w12::ClockMode::Hold;
   state.precision_rate_ppb=common.rate;
   state.timing_source=state.precision_lora?DisplayState::Lora:mode==w12::ClockMode::Ble?DisplayState::Ble:DisplayState::NoSource;
#if defined(PTOB_W12_PORTRAIT) && !defined(PTOB_HV4)
   if(mode==w12::ClockMode::Ble&&ptob_ble::display_current(mesh,lora_now)){
    state.ble_model_live=true;
    state.ble_model_rms=state.rms_ns;
    if(!w12::ble_locked(mesh,lora_now))state.r2_relative_lock=false;
   }
#endif
   if(ble_hold){
    state.role="FOLLOW";state.r2_relative_lock=false;state.hold_1us_ms=0;state.r2_lock_seconds=0;
   }else if(mode!=w12::ClockMode::Ble){
    state.role=state.precision_lora?"LORA":"HOLD";state.r2_connection=state.role;
    state.followed_clock=state.precision_lora?state.lora_emitter:"NONE";
    state.r2_root_clock=state.precision_lora?v12::R2Dashboard::name(lv.root):"NONE";
    state.r2_relative_lock=false;state.rms_ns=state.precision_lora&&lv.link_samples>=4?lv.link_rms_ns:UINT32_MAX;
    state.hold_1us_ms=0;
   }
  }
#ifdef R2_LORA_DUAL_PROFILE
  // Early presentation never enters the common clock, watchdog or relay.
  if(!common_ns&&lv.requested&&lv.active&&!lv.fault&&lv.metadata_known&&lv.time_valid&&
     lv.watch_us&&lv.predictions&&lv.prediction_rms<10000&&lv.age_ms<lv.gap_ms&&
     lora_now>=lv.watch_at&&lora_now-lv.watch_at<250000){
   selected_utc=lv.watch_us+(lora_now-lv.watch_at);selected_at=lora_now;
   state.utc=uint32_t(selected_utc/1000000);state.valid=true;state.gps_source=false;
   state.precision_lora=state.lora_early=true;state.precision_live=false;
   state.r2_relative_lock=false;state.rms_ns=lv.prediction_rms;
   state.role="ACQ";state.followed_clock=state.lora_emitter;
#ifndef PTOB_HV4
   state.timing_source=DisplayState::Lora;
#endif
  }
  if(state.precision_lora&&lv.age_ms>=lv.gap_ms)state.role="HOLD";
#ifdef R2_LORA_LR62
  // During training show RF reception even before a usable clock fit.
  if(state.precision_lora||!state.signal_bars)
   state.signal_bars=ptob::lora_bars(lv,lora_now);
#endif
#endif
#ifdef PTOB_RC9
  const auto rc9_clock=v12::r2_rc9_status();uint64_t rc9_utc=0;
  state.rc9_serving=rc9_clock.serving;state.rc9_clients=rc9_clock.clients;
  if(!ble_hold&&(!common_ns||common.mode_at(common_tick)==w12::ClockMode::Hold||mesh.rc_parent.target==rc9_clock.server)&&
     !w12::ble_locked(mesh,micros())&&w12::rc9_time(rc9_clock,micros(),rc9_utc)){
   selected_utc=rc9_utc;selected_at=micros();state.valid=true;state.utc=uint32_t(rc9_utc/1000000);
   state.timing_source=DisplayState::Rc9;state.role="RC9";state.followed_clock=v12::R2Dashboard::name(rc9_clock.server);
   state.r2_connection="RC9";state.r2_root_clock=v12::R2Dashboard::name(rc9_clock.root);
   state.r2_relative_lock=false;state.precision_lora=state.precision_live=false;state.rms_ns=UINT32_MAX;state.hold_1us_ms=0;
  }
#endif
#endif
#endif
#ifdef PTOB_W12_DUAL_UI
#ifdef PTOB_W12_PORTRAIT
  w12::PortraitSaver::Source saver_source{};
  if(!menu.busy()&&!update_gate.latched()&&state.valid
#ifdef PTOB_HV4_GM
     && !shown_gm
#endif
  ){
#ifdef PTOB_HV4
   const bool ble_face=state.r2_relative_lock&&w12::ble_locked(mesh,micros());
#else
   const bool ble_face=ptob_ble::display_current(mesh,micros());
#endif
   if(state.timing_source==DisplayState::Ble&&state.ble_model_live&&ble_face)
    saver_source={w12::PortraitSaver::Ble,mesh.joined_peer,mesh.joined_boot,mesh.root_identity,mesh.root_boot,
                 mesh.g1_relative_quality.scope_generation,mesh.source_epoch};
#ifdef PTOB_W12_LORA_RX
   if(state.timing_source==DisplayState::Lora&&state.lora_time_valid&&lv.model_valid)
    saver_source={w12::PortraitSaver::LoRa,lv.emitter,lv.emitter_boot,lv.root,lv.root_boot,lv.capture_epoch,lv.source_epoch};
#endif
  }
  const auto visual_now=micros();
  uint64_t elapsed=0;
#ifdef PTOB_W12_LORA_RX
  if(common_ns&&common.mode_at(common_tick)==w12::ClockMode::Hold){
   const auto start=common.until&&common_tick>=common.until?common.until:common.tick;
   if(common_tick>=start)elapsed=(common_tick-start)/20;
  }
#endif
  state.portrait_hold=state.valid&&!std::strcmp(state.role,"HOLD")&&!menu.busy()&&
    !update_gate.latched()&&!mesh.fault&&!mesh.rx_capture.fault&&!mesh.rc7_upstream_mode_pending&&
    !mesh.rc_parent.pending()&&(mesh.requested||state.lora_requested);
#ifdef PTOB_W12_LORA_RX
  if(saver.clock()==w12::PortraitSaver::LoRa&&(!lv.requested||lv.fault))state.portrait_hold=false;
#endif
#if defined(PTOB_W12_LORA_RX) && !defined(PTOB_HV4)
  // The local BLE estimate advances during a short interruption. Keep
  // the same face without claiming a live precision lock.
  if(ble_hold&&!menu.busy()&&!update_gate.latched())state.portrait_hold=true;
#endif
  portrait_hold.observe(visual_now,state.portrait_hold,elapsed);
  state.portrait_show_hold=portrait_hold.visible;
  if(state.portrait_hold)state.portrait_hold_s=uint32_t((visual_now-portrait_hold.since)/1000000);
  const bool was_saving=saver.active();
  state.saver_position=was_saving&&state.portrait_hold?saver.position():saver.frame(visual_now,saver_source);
  if(was_saving&&!saver.active())state.page=page=display_pages::Front;
#endif
  ui_lora_phase=unsigned(state.lora_ui_phase);ui_lora_utc=state.lora_ui_phase==w12::LoRaUiPhase::Live?uint32_t(state.lora_utc_us/1000000):0;
#endif
  ui_sampled_us=selected_at;ui_utc_us=state.valid?selected_utc:0;
  #ifdef PTOB_W12_DUAL_UI
  if(page==display_pages::LoraRx
#ifdef PTOB_W12_PORTRAIT
     &&!saver.active()
#endif
  )ui_deadline.painted(state.lora_sampled_us,state.lora_ui_phase==w12::LoRaUiPhase::Live,state.lora_utc_us);
  else
#endif
#ifdef PTOB_HV4_GM
  if(shown_gm&&page==display_pages::Front&&!hv4::mesh_face(state))
    ui_deadline.painted(now_us,panel.gps&&panel.fix&&panel.pps,panel.gps&&panel.fix&&panel.pps?uint64_t(local.ns/1000):0);
  else
#endif
  ui_deadline.painted(selected_at,state.valid,selected_utc);
  std::snprintf(ui_follow,sizeof ui_follow,"%s",state.followed_clock);
  for(auto& ch:ui_follow)if(ch==' ')ch='_'; // Console V3 fields remain single tokens; the OLED keeps spaces.
  ui_state=state.role;ui_utc=state.utc;ui_valid=state.valid;
  ui_hold_percentile=state.hold_percentile;ui_hold_ms=state.hold_1us_ms;ui_hold_samples=state.hold_trials;
#ifdef PTOB_W12_HOLDOVER_HORIZON
  if(state.shadow_holdover&&state.timing_source!=DisplayState::Lora){ui_hold_percentile=99;ui_hold_ms=state.horizon_ready?state.horizon_ms:0;ui_hold_samples=state.horizon_trials;}
#endif
  ui_rms_ns=state.rms_ns;
#ifdef PTOB_HV4_GM
  if(shown_gm&&(page==display_pages::Precision||(page==display_pages::Front&&!hv4::mesh_face(state))))
    ui_rms_ns=hv4::gm_rms(state);
  if(shown_gm&&page==display_pages::Front&&!hv4::mesh_face(state)){
    ui_valid=panel.gps&&panel.fix&&panel.pps;
    ui_utc=ui_valid?panel.gps:0;
    ui_utc_us=ui_valid?uint64_t(local.ns/1000):0;
    ui_state=panel.gm.failed?"FAULT":panel.gm.serving?"ACTIVE":panel.gm.armed?"HOT":
             panel.gm.eligible?"READY":panel.gm.observing?"DWELL":"COLD";
    std::snprintf(ui_follow,sizeof ui_follow,"%s",ui_valid?"GNSS":"NONE");
  }
#endif
#if defined(V12_R2_ENABLED) && V12_R2_CONFIG == 13
  if(v12::log_status().capture_active){
    const auto begin=micros();
    const int n=v12::g1_emit_ui_budget([](const char* format,auto... args){return std::printf(format,args...);},
      mesh,begin,state.role,state.rms_ns,state.hold_1us_ms,state.r2_relative_lock,dashboard.settlement_pending(),state.r2_lock_seconds);
    if(n>0)console_bytes+=unsigned(n);
    const auto work=micros()-begin;console_work+=work;if(work>console_max_us)console_max_us=uint32_t(work);
  }
#endif
  const auto paint_begin=micros();display_show(state);ui_drawn_us=micros();
  ui_paint_us=uint32_t(ui_drawn_us-paint_begin);
}
void stop_all(){
#ifdef PTOB_W12_PORTRAIT
 ble_parked=false;menu.cancel();saver_loss();
#endif
#ifdef PTOB_W12_SYNC_WATCHDOG
  v12::fault_watchdog_sync_progress(false,0);
#endif
#ifdef V12_R2_ENABLED
  v12::r2_stop();
#endif
  v12::transport_stop();v12::direct_stop();v12::diagnostic_tx_stop();v12::lora_request(false,0);}
#ifdef V12_R2_ENABLED
// Keep the whole status snapshot out of command's frame. A read-only status
// response calls status() from this parser and must not stack both snapshots.
[[gnu::noinline]] bool r2_command_off_ack(){return v12::r2_status().off_ack;}
#endif
#if defined(PTOB_HV4_GM) && defined(PTOB_ESP_P1) && defined(R2_LORA_DUAL_PROFILE)
// Same volatile BLE stop as the USER menu. Keep the passive receiver
// independent. A global OFF or maintenance request still stops both.
[[gnu::noinline]] bool park_rc_ble(){
  const auto mesh=v12::r2_status();
  if(mesh.gm_enabled||mesh.gm_changing||!mesh.requested||mesh.fault)return false;
  ble_parked=true;
  v12::r2_stop();
  return true;
}
#endif
#ifdef PTOB_HV4_PRIMARY
#include "diagnostics.inc"
#endif
[[gnu::noinline]] void command(const char* text){
  // Unbound OFF is a safety-only stop request. It carries no completed/fresh
  // receipt and cannot admit or prolong any RF/capture operation.
  if(!std::strcmp(text,"v12 off")){stop_all();v12::capture_stop();return;}
  char nonce_text[17]{},ticket_text[17]{},mac[18]{},boot_text[17]{};char extra=0;uint64_t nonce=0,permit=0,boot=0;
  const uint64_t admitted=micros();
#ifdef PTOB_HV4_PRIMARY
  if(::siscanf(text,"v12 txprobe %16s %c",nonce_text,&extra)==1 &&
     v12::hex_id(nonce_text,nonce) && nonce!=last_nonce){
    last_nonce=nonce;
    diagnostics::tx_report(nonce,admitted);
    return;
  }
  unsigned page_index=0;
  if(::siscanf(text,"v12 faults %16s %3u %c",nonce_text,&page_index,&extra)==2 && page_index<=136 &&
     v12::hex_id(nonce_text,nonce) && nonce!=last_nonce){
    last_nonce=nonce;
    diagnostics::report(nonce,admitted,page_index);
    return;
  }
#endif
  if(::siscanf(text,"v12 status %16s %c",nonce_text,&extra)==1&&v12::hex_id(nonce_text,nonce)&&nonce!=last_nonce){
    last_nonce=nonce;last_command={nonce,admitted,true,"STATUS","READ_ONLY"};status(nonce,admitted);return;
  }
  int at=0;
  if(::siscanf(text,"v12 do %16s %16s %17s %16s %n",ticket_text,nonce_text,mac,boot_text,&at)!=4||at<=0||
      !v12::hex_id(nonce_text,nonce))return;
  last_command={nonce,admitted,false,"REFUSE","TICKET_OR_BOOT_BINDING"};
  const bool authorized=identity&&!std::strcmp(mac,factory_text)&&v12::hex_id(boot_text,boot)&&boot==session&&
    nonce!=last_nonce&&v12::hex_id(ticket_text,permit)&&ticket.consume(permit,admitted);
  if(!authorized){if(commands_rejected!=UINT32_MAX)++commands_rejected;status(nonce,admitted);return;}
  last_nonce=nonce;const char* action=text+at;uint32_t duration=0;char mode[12]{};
  if(!std::strcmp(action,"off")){stop_all();v12::capture_stop();last_command={nonce,admitted,true,"OFF","STOP_REQUEST_ONLY"};}
  else if(!std::strcmp(action,"prepare_update")){
    const bool ok=update_gate.begin(admitted);if(ok){stop_all();v12::capture_stop();}
#ifdef PTOB_ESP_P1
    if(ok)ptob_setup_prepared();
#endif
    last_command={nonce,admitted,ok,"PREPARE_UPDATE",ok?"ORIGINAL_2S_DRAIN":"LATCHED_OR_EXHAUSTED"};
#ifdef PTOB_ESP_P1
  }else if(!std::strcmp(action,"enter_setup")){
    const bool ok=ptob_setup_request(nonce,admitted,update_gate.stage==v12::UpdateStage::Ready);
    last_command={nonce,admitted,ok,"ENTER_SETUP",ok?"P4_REBOOT":"PREPARE_UPDATE_READY_REQUIRED"};
#endif
  }else if(update_gate.latched()){last_command.reason="UPDATE_GATE_LATCHED";}
#if defined(PTOB_HV4_GM) && defined(PTOB_ESP_P1) && defined(R2_LORA_DUAL_PROFILE)
  else if(!std::strcmp(action,"ble park")){
    const bool ok=park_rc_ble();
    last_command={nonce,admitted,ok,"BLE_PARK",ok?"RC_STOP_REQUESTED":"RC_NOT_READY"};
  }
#endif
#ifdef PTOB_HV4_GM
  else if(!std::strcmp(action,"profile gm")||!std::strcmp(action,"profile rc")){
    const bool ok=v12::r2_gm_profile(!std::strcmp(action,"profile gm"));
    if(ok){menu.cancel();saver.reset();page=display_pages::Front;last_ui=0;}
    last_command={nonce,admitted,ok,"PROFILE",ok?"VOLATILE_REBIND":"PROFILE_BUSY"};
  }
#endif
#ifdef PTOB_W12_HOLDOVER_PRODUCTION
  else if(::siscanf(action,"holdover test %" SCNu32 " %c",&duration,&extra)==1){
    const bool ok=v12::r2_holdover_test(duration);last_command={nonce,admitted,ok,"HOLDOVER_TEST",ok?"QUEUED_FINITE_LOCAL_HOLD_BLE_WITNESS":"NOT_READY_OR_BOUND"};
  }
#endif
#ifdef PTOB_W12_DUAL_UI
  else if(::siscanf(action,"ui page %" SCNu32 " %c",&duration,&extra)==1){
#ifdef PTOB_HV4
   const bool ok=duration==display_pages::System||duration==display_pages::Gps||
       duration==display_pages::Front||duration==display_pages::Precision||
       (portrait_lora&&duration==display_pages::LoraRx)
#ifdef PTOB_HV4_GM
       ||(shown_gm&&duration==display_pages::Network)
#endif
       ;
#else
   const bool ok=duration==display_pages::Front||duration==display_pages::Precision||
#ifdef PTOB_W12_PORTRAIT
       (portrait_lora&&duration==display_pages::LoraRx)||
#else
       duration==display_pages::LoraRx||
#endif
       (gps_ready&&duration==display_pages::Gps);
#endif
   if(ok){
#ifdef PTOB_W12_PORTRAIT
    menu.cancel();saver.reset();
#endif
    page=uint8_t(duration);last_ui=0;}last_command={nonce,admitted,ok,"UI_PAGE",ok?"VOLATILE_PAGE":"UNSUPPORTED_PAGE"};
  }
#endif
#ifdef PTOB_W12_LORA_RX
#ifdef R2_LORA_DUAL_PROFILE
  else if(!std::strcmp(action,"lora scan lr")){
    const bool ok=w12_lora_profile(8,true);
    last_command={nonce,admitted,ok,"LORA_PROFILE",ok?"VOLATILE_RX_ONLY":"DRAIN_RX_OFF_FIRST"};
  }
  else if(!std::strcmp(action,"lora lr")||!std::strcmp(action,"lora mr")||!std::strcmp(action,"lora sr")||!std::strcmp(action,"lora hf")){
    const unsigned schedule=action[5]=='h'?11:action[5]=='s'?10:!std::strcmp(action,"lora mr")?9:8;
    const bool ok=w12_lora_profile(schedule);
    last_command={nonce,admitted,ok,"LORA_PROFILE",ok?"VOLATILE_RX_ONLY":"DRAIN_RX_OFF_FIRST"};
  }
#endif
  else if(!std::strcmp(action,"lora auto")||!std::strcmp(action,"lora on")||!std::strcmp(action,"lora off")){
   const bool ok=w12_lora_mode(!std::strcmp(action,"lora auto")?w12::LoRaMode::Auto:!std::strcmp(action,"lora on")?w12::LoRaMode::KeepOn:w12::LoRaMode::KeepOff);
   last_command={nonce,admitted,ok,"LORA_RX",ok?"VOLATILE_RX_MODE":"OWNER_UNAVAILABLE"};
  }
#endif
#ifdef V12_R2_RC7_TX_ESTIMATE_LAB
  else if(!std::strcmp(action,"watchdog-test")){
    const bool ok=v12::fault_watchdog_test();if(ok)stop_all();
    last_command={nonce,admitted,ok,"WATCHDOG_TEST",ok?"SYNTHETIC_FAULT_ORIGINAL_DRAIN_120S_RESTART":"WATCHDOG_NOT_HEALTHY_OR_ALREADY_TESTED"};
  }
#endif
#ifdef V12_R2_ENABLED
  else if(!std::strcmp(action,"r2 client")){
    const auto ls=v12::lora_status();const bool ok=!ls.enabled&&!ls.requested&&!ls.worker_busy&&ls.off_acknowledged&&!ls.failed&&v12::r2_client_start(nonce);
    last_command={nonce,admitted,ok,"R2_CLIENT",ok?"PERSISTENT_COARSE_CLIENT_BOUNDED_START_STOP":"R2_RESOURCE_PROFILE_OR_BOOT_SCOPE"};
  }
#if V12_R2_CONFIG == 13
  else if(!std::strcmp(action,"upstream auto")||!std::strcmp(action,"upstream relay")){
    const bool ok=v12::r2_set_relay_only(!std::strcmp(action,"upstream relay"));
    last_command={nonce,admitted,ok,"UPSTREAM_MODE",ok?"AUTOMATIC_PARENT_ORIGINAL_2S_REBIND":"MODE_RESOURCE_OR_PENDING"};
  }
#ifdef PTOB_W12_LORA_RX
  else if(!std::strcmp(action,"lora diag")){last_command={nonce,admitted,true,"LORA_DIAG","READ_ONLY_CRC_SNAPSHOT"};lora_status_frame(nonce,admitted);return;}
#endif
#ifdef PTOB_RC9
  else if(!std::strcmp(action,"rc9 diag")){
   last_command={nonce,admitted,true,"RC9_DIAG","READ_ONLY_CRC_SNAPSHOT"};rc9_status_frame(nonce,admitted);return;
  }
  else if(!std::strncmp(action,"rc9-parent ",11)){
   uint64_t target=0;const char* value=action+11;
   const bool parsed=!std::strcmp(value,"auto")||(std::strlen(value)==16&&v12::hex_id(value,target));
   const bool ok=parsed&&v12::r2_rc9_parent(target);
   last_command={nonce,admitted,ok,"RC9_PARENT",ok?"VOLATILE_PARENT_ORIGINAL_2S_REBIND":"PROFILE_RESOURCE_OR_PENDING"};
  }
#endif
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
    last_command={nonce,admitted,ok,"R2_CLIENT_PROFILE",ok?"EXACT_OFF_NEW_GENERATION_PROFILE":"R2_RESOURCE_PROFILE_OR_BOOT_SCOPE"};
  }
#endif
  else if(::siscanf(action,"r2 %11s %" SCNu32 " %c",mode,&duration,&extra)==2){
    const auto chosen=!std::strcmp(mode,"passive")?v12::R2Mode::Passive:!std::strcmp(mode,"active")?v12::R2Mode::Active:v12::R2Mode::Off;
    const auto ls=v12::lora_status();const bool ok=!ls.enabled&&!ls.requested&&!ls.worker_busy&&ls.off_acknowledged&&!ls.failed&&v12::r2_request(chosen,duration,nonce);last_command={nonce,admitted,ok,"R2",ok?"FINITE_R2_ORIGINAL_LEASE":"R2_RESOURCE_PROFILE_OR_BOUND"};
  }else if(!r2_command_off_ack()&&std::strncmp(action,"capture ",8)){last_command.reason="R2_OWNS_BLE";}
#endif
  else if(!std::strcmp(action,"capture stop")){
    v12::capture_stop();last_command={nonce,admitted,true,"CAPTURE_STOP","OBSERVER_ONLY_SERVICE_UNCHANGED"};
  }
  else if(::siscanf(action,"capture rolling %" SCNu32 " %c",&duration,&extra)==1){
    const bool ok=v12::capture_rolling_begin(nonce,duration);last_command={nonce,admitted,ok,"CAPTURE_ROLLING",ok?"BOUNDED_OBSERVER_ORIGINAL_DEADLINE":"BUSY_OR_BOUND"};
  }
  else if(::siscanf(action,"capture %" SCNu32 " %c",&duration,&extra)==1){
    const bool ok=v12::capture_begin(nonce,duration);last_command={nonce,admitted,ok,"CAPTURE",ok?"FINITE_OBSERVER_LEASE":"BUSY_OR_BOUND"};
  }else if(::siscanf(action,"tx %11s %" SCNu32 " %c",mode,&duration,&extra)==2){
    uint16_t bytes=!std::strcmp(mode,"root")?v12::RootBytes:!std::strcmp(mode,"relay")?v12::RelayBytes:0;
#ifdef V12_R2_TX_SHADOW
    if(!std::strcmp(mode,"rc7probe"))bytes=190;
#endif
    const bool ok=v12::diagnostic_tx_request(bytes,duration,nonce);last_command={nonce,admitted,ok,"TX",ok?"ORIGINAL_LEASE":"RESOURCE_OR_BOUND"};
  }else if(::siscanf(action,"rx %11s %" SCNu32 " %c",mode,&duration,&extra)==2){
    v12::Mode chosen=v12::Mode::Full;bool valid=true;
    if(!std::strcmp(mode,"full"))chosen=v12::Mode::Full;
    else if(!std::strcmp(mode,"half350"))chosen=v12::Mode::Half350;
    else if(!std::strcmp(mode,"half400"))chosen=v12::Mode::Half400;
    else if(!std::strcmp(mode,"half450"))chosen=v12::Mode::Half450;
    else if(!std::strcmp(mode,"coarse"))chosen=v12::Mode::Coarse;
    else valid=false;
    const bool ok=valid&&v12::transport_request(chosen,duration,nonce);last_command={nonce,admitted,ok,"RX",ok?"ORIGINAL_LEASE":"RESOURCE_OR_BOUND"};
  }else if(::siscanf(action,"lora_rx %" SCNu32 " %c",&duration,&extra)==1){
    const bool ok=!std::strcmp(V12_UNIT,"C1")&&v12::lora_request(true,duration);
    last_command={nonce,admitted,ok,"LORA_RX",ok?"SEPARATE_FUNCTIONAL_LEASE":"CAPABILITY_OR_BOUND"};
  }else{last_command.reason="UNKNOWN_OR_UNAVAILABLE_PROTOCOL";}
  if(!last_command.accepted&&commands_rejected!=UINT32_MAX)++commands_rejected;
  status(nonce,admitted);
}
[[gnu::noinline]] void input(){
  static char line[192]{};static unsigned used=0;static bool discard=false;
  uint8_t bytes[64];const int n=usb_serial_jtag_read_bytes(bytes,sizeof(bytes),0);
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
    if(now>=last_g1_diagnostic+10000000){const auto begin=micros();last_g1_diagnostic=now;const auto mesh=v12::r2_status();char line[v12::G1DiagnosticLineBytes];
      const auto log=v12::log_status();
      if(log.capture_active){
#ifdef PTOB_W12_FINE_CLOCK
        const auto fine=w12_fine_status();
        std::printf("W12_FINE_STATUS active=%u hz=80000000 RX_GPIO=16 callbacks=%" PRIu32 " claims=%" PRIu32 " direct_descriptor=%" PRIu32 " pending=%" PRIu32 " missing=%" PRIu32 " ambiguous=%" PRIu32 " unsupported=%" PRIu32 " error=%d RF=UNKNOWN UTC=UNKNOWN\n",
          unsigned(fine.active),fine.callbacks,fine.claims,fine.direct,fine.pending,fine.missing,fine.ambiguous,fine.unsupported,fine.error);
#endif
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
#ifdef PTOB_W12_SHADOW_HOLDOVER
        {const auto& q=mesh.g1_shadow;const int printed=std::printf("W12_SHADOW_STATUS at_us=%llu population=%lu n=%lu started=%lu completed=%lu missed=%lu aborted=%lu p95_ns=%llu p99_ns=%llu max_ns=%llu baseline_p95_ns=%llu baseline_p99_ns=%llu baseline_max_ns=%llu thermal=%u holding=%u horizon_ms=120000 age20=%llu safe20=%llu cross20=%llu base_cross20=%llu run_max_ns=%llu gaps=%lu max_gap20=%llu production=0\n",
          (unsigned long long)now,(unsigned long)q.generation,(unsigned long)q.samples,(unsigned long)q.started,(unsigned long)q.completed,(unsigned long)q.missed,(unsigned long)q.aborted,
          (unsigned long long)q.p95_ns,(unsigned long long)q.p99_ns,(unsigned long long)q.max_ns,
          (unsigned long long)q.baseline_p95_ns,(unsigned long long)q.baseline_p99_ns,(unsigned long long)q.baseline_max_ns,unsigned(q.thermal_ready),unsigned(q.holding),(unsigned long long)q.age20,(unsigned long long)q.safe20,(unsigned long long)q.cross20,
          (unsigned long long)q.baseline_cross20,(unsigned long long)q.run_max_ns,(unsigned long)q.gaps,(unsigned long long)q.max_gap20);
          if(printed>0)console_bytes+=unsigned(printed);}
#endif
#ifdef PTOB_W12_HOLDOVER_HORIZON
        {const auto& h=mesh.g1_horizon;const int n=std::printf("W12_HORIZON_STATUS at_us=%llu duration_ms=%lu probe_ms=%lu ready=%u lower_bound=%u n=%u bad=%u unknown=%u started=%lu completed=%lu aborted=%lu gaps=%lu last20=%llu policy=SAMPLED_PREFIX_Q99_1US_WITNESS_V2 temperature=0 production=0\n",
          (unsigned long long)now,(unsigned long)h.duration_ms,(unsigned long)h.probe_ms,unsigned(h.ready),unsigned(h.lower_bound),unsigned(h.trials),unsigned(h.bad),unsigned(h.unknown),
          (unsigned long)h.started,(unsigned long)h.completed,(unsigned long)h.aborted,(unsigned long)h.gaps,(unsigned long long)h.last20);if(n>0)console_bytes+=unsigned(n);}
#endif
#ifdef PTOB_W12_HOLDOVER_PRODUCTION
        {const auto edge=mesh.g1_relative_quality.evaluated20;const auto output=mesh.g1_clock_model.at(edge);
          const int printed=std::printf("W12_HOLDOVER_STATUS at_us=%llu model=1 selected=%u test_active=%u test=%lu start20=%llu until20=%llu sample20=%llu output_ns=%lld delivered_us=%llu following=%u production=1\n",
            (unsigned long long)now,unsigned(mesh.g1_holdover_selected),unsigned(mesh.g1_holdover_test),(unsigned long)mesh.g1_holdover_test_generation,
            (unsigned long long)mesh.g1_retained_clock.clock.thermal.start20,(unsigned long long)mesh.g1_holdover_test_until20,
            (unsigned long long)edge,(long long)output,(unsigned long long)mesh.follower_utc_us,unsigned(mesh.following));
          if(printed>0)console_bytes+=unsigned(printed);}
#endif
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
    if(update_gate.stage==v12::UpdateStage::Draining){
      const auto rx=v12::transport_status();const auto tx=v12::diagnostic_tx_status();
      const auto acl=v12::direct_status();const auto lora=v12::lora_status();
      v12::Services services;services.scan=rx.client.scan||rx.radio_requested;services.pending=rx.client.pending;
      services.host=rx.host_work_busy||rx.command_pending||!rx.off_acknowledged||tx.owner_busy||tx.lease.pending||!tx.off_acknowledged;services.sync=rx.client.synced;services.periodic=tx.periodic||tx.requested;services.discovery=tx.discovery;
      services.acl=acl.stage!=v12::DirectStage::Off;services.lora=lora.enabled||lora.requested||lora.worker_busy||!lora.off_acknowledged;
      services.fault=rx.client.state==v12::Lifecycle::Fault||tx.fault||acl.stage==v12::DirectStage::Fault||lora.failed;
#ifdef V12_R2_ENABLED
      const auto mesh=v12::r2_status();services.scan|=mesh.scan||mesh.requested;services.pending|=mesh.sync_pending||mesh.connecting;
      services.sync|=mesh.synced;services.discovery|=mesh.advertising;services.acl|=mesh.connections!=0;
      services.host|=mesh.owner_busy||!mesh.off_ack;services.fault|=mesh.fault;
#endif
#ifdef PTOB_W12_FINE_CLOCK
      bool closed=!services.scan&&!services.pending&&!services.sync&&!services.periodic&&!services.discovery&&!services.acl&&!services.lora&&!services.host;
#ifdef V12_R2_ENABLED
      closed=closed&&!mesh.rx_capture.installed&&!mesh.client.running&&!mesh.client.pending&&!mesh.client.stopping;
#endif
      if(closed&&!w12_fine_released())w12_fine_stop();
      services.host|=!w12_fine_released();services.fault|=w12_fine_fault();
#endif
      update_gate.poll(now,services);
      if(update_gate.stage==v12::UpdateStage::Ready||update_gate.stage==v12::UpdateStage::Fault)update_completed_us=micros();
    }

}
[[gnu::noinline]] void clock_fault_progress(){
  static_assert(V12_NO_TIME_SYNC_US==ptob::NoTimeRestartUs);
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
#ifdef PTOB_W12_FINE_CLOCK
  if(w12_fine_fault())mask|=v12::FaultR2;
#endif
#ifdef V12_R2_ENABLED
  const auto mesh=v12::r2_status();
#ifdef PTOB_W12_SYNC_WATCHDOG
  #ifdef PTOB_W12_LORA_RX
  bool lora_permit=mesh.requested;
#ifdef PTOB_W12_PORTRAIT
  lora_permit|=ble_parked;
#endif
#ifdef PTOB_RC9
  const auto rc9=v12::r2_rc9_status();
#endif
  const auto source_now=micros();const bool ble_ready=w12::ble_locked(mesh,source_now);
#ifdef PTOB_ESP_P1
  ble_gate.sample(source_now,ble_ready);
#endif
#ifdef PTOB_RC9
  uint64_t rc9_utc=0;
  const bool rc9_current=w12::rc9_time(rc9,source_now,rc9_utc);
  w12_lora_control(ble_ready,source_now,lora_permit&&!mesh.fault&&!update_gate.latched(),rc9.client_until_us,rc9_current?rc9.until_us:0);
#else
  w12_lora_control(ble_ready,source_now,lora_permit&&!mesh.fault&&!update_gate.latched());
#endif
  static uint64_t common_sample_us=0;
  const bool sample=source_now-common_sample_us>=20000;
  const auto before=sample?ticks():0;
  w12_lora_view lora_time;w12_lora_snapshot(lora_time);
  const auto selection_now=micros();uint64_t selection_utc=0;
  if(sample){
   common_sample_us=source_now;
   w12::dual_timing_update(mesh,lora_time,before,selection_now,w12::ble_locked(mesh,selection_now));
  }
  static auto displayed_phase=w12::LoRaUiPhase::Disabled;
  static auto common_mode=w12::ClockMode::Unsynced;
  const auto phase=w12::lora_ui_phase(lora_time,PTOB_W12_LORA_ENABLED!=0,selection_now,w12::lora_time(lora_time,selection_now,selection_utc),mesh.fault);
  const auto mode=w12::dual_timing_segment(before).mode_at(before);
#ifdef PTOB_W12_PORTRAIT
  static bool previously_ready=false;
#ifndef PTOB_HV4
  const bool face_ready=ptob_ble::display_current(mesh,selection_now);
#else
  const bool face_ready=ble_ready;
#endif
  const bool saver_ready=saver.clock()==w12::PortraitSaver::Ble?face_ready:
    saver.clock()==w12::PortraitSaver::LoRa&&phase==w12::LoRaUiPhase::Live&&lora_time.model_valid;
  if(previously_ready&&!saver_ready)last_ui=0;
  previously_ready=saver_ready;
#endif
  if(phase!=displayed_phase||(sample&&mode!=common_mode)){displayed_phase=phase;last_ui=0;}
  if(sample)common_mode=mode;
  auto sync_until=w12::synchronized_until(mesh,lora_time,micros());
#ifdef PTOB_HV4_GM
  const auto local_gm=hv4::gm::status();
  if(mesh.gm_enabled&&local_gm.observing)sync_until=std::max(sync_until,local_gm.expires);
#endif
#ifdef PTOB_RC9
  if(rc9_current)sync_until=std::max(sync_until,std::min(rc9.until_us,rc9.sampled_us+w12::SyncSnapshotMaxUs));
#endif
  v12::fault_watchdog_sync_progress(no_time_retention.observe(mesh.requested&&!update_gate.latched(),w12::ble_boot_learned(mesh)||lora_time.metadata||lora_time.metadata_known,w12::healthy_lora_receiver(lora_time,selection_now)),sync_until);
#else
#ifdef PTOB_W12_PORTRAIT
  // Match the activity-lamp poll cadence on BLE-only builds.
  static uint64_t next_lock_check=0;
  const auto check_now=micros();
  if(saver.clock()==w12::PortraitSaver::Ble&&check_now>=next_lock_check){
   next_lock_check=check_now+20000;
   static bool previously_locked=true;
   const bool locked=w12::ble_locked(mesh,check_now);
   if(previously_locked&&!locked)last_ui=0;
   previously_locked=locked;
  }
#endif
#ifdef PTOB_HV4_GM
  const auto gm=hv4::gm::status();
  const bool local_ready=mesh.gm_enabled&&gm.observing;
  v12::fault_watchdog_sync_progress(no_time_retention.observe(mesh.requested&&!update_gate.latched(),local_ready||w12::ble_boot_learned(mesh),false),
    std::max(w12::synchronized_until(mesh,micros()),local_ready?gm.expires:uint64_t(0)));
#else
  v12::fault_watchdog_sync_progress(no_time_retention.observe(mesh.requested&&!update_gate.latched(),w12::ble_boot_learned(mesh),false),w12::synchronized_until(mesh,micros()));
#endif
#endif
#endif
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
  v12::fault_watchdog_main_progress(mask,api,rc,parent,relay,applied);
}
#ifdef V12_R2_ENABLED
[[gnu::noinline]] bool r2_authority_update_needed(){return dashboard.needs_authority_update(v12::r2_status());}
#endif
#if defined(V12_R2_ENABLED) && V12_R2_CONFIG == 13 && !defined(V12_GPS_SHADOW_OBSERVER) && !defined(PTOB_HV4_GM)
[[gnu::noinline]] void aid_gnss_from_ble(){
  // Preserve the existing authenticated JOIN snapshot and aid gates. Do not
  // reserve this large snapshot across every other operation in app_main().
  const auto aid=v12::r2_status();
  if(!update_gate.latched() && aid.requested && !aid.fault && aid.following && aid.group_member)
    gnss_pps::aid_time({true,aid.follower_utc_us,aid.follower_snapshot_us,aid.follower_received_us,
      aid.service_until_us,aid.root_identity,aid.root_boot,uint32_t(aid.g1_anchor_guard_us),aid.source_epoch,aid.publication},micros());
}
#endif

}
extern "C" bool IRAM_ATTR clock_reference_read(uint64_t* count){
#ifdef PTOB_W12_FINE_CLOCK
  return w12_fine_current(count);
#else
  return count&&clock_timer&&gptimer_get_raw_count(clock_timer,count)==ESP_OK;
#endif
}
extern "C" w12_ble_time_t r_rwip_time_get();
#ifdef PTOB_W12_FINE_CLOCK
static bool IRAM_ATTR read_fine_ble_clock(uint32_t* slots,uint32_t* half_us){
  const auto observed=r_rwip_time_get();*slots=observed.half_slots;*half_us=observed.half_us;return true;
}
#endif
extern "C" bool IRAM_ATTR clock_reference_bt_bracket(uint64_t* before,uint64_t* after,adv_rx::BleTime* time){
#ifdef PTOB_W12_FINE_CLOCK
  if(!before||!after||!time||xPortGetCoreID()!=CONFIG_BT_CTRL_PINNED_TO_CORE)return false;
  return w12_fine_bt_bracket(before,after,&time->half_slots,&time->half_us,read_fine_ble_clock);
#else
  w12_ble_time_t observed{};
  if(!time||w12_s3_ble_time_bracket(clock_timer,before,after,&observed)!=ESP_OK)return false;
  time->half_slots=observed.half_slots;time->half_us=observed.half_us;return true;
#endif
}
#ifdef PTOB_W12_SHADOW_HOLDOVER
[[gnu::noinline]] void shadow_temperature_poll(){
  static temperature_sensor_handle_t sensor=nullptr;static bool attempted=false;static uint64_t next=0;
  const auto now=micros();if(now<next)return;next=now+1000000;
  if(!attempted){attempted=true;temperature_sensor_config_t config=TEMPERATURE_SENSOR_CONFIG_DEFAULT(-10,80);
    if(temperature_sensor_install(&config,&sensor)!=ESP_OK){sensor=nullptr;return;}
    if(temperature_sensor_enable(sensor)!=ESP_OK){temperature_sensor_uninstall(sensor);sensor=nullptr;return;}}
#ifdef PTOB_W12_PORTRAIT
  die_c=INT8_MIN;
#endif
  if(!sensor)return;
  float celsius=0;uint64_t tick=0;
  if(temperature_sensor_get_celsius(sensor,&celsius)==ESP_OK&&std::isfinite(celsius)&&clock_reference_read(&tick)){
#ifdef PTOB_W12_PORTRAIT
    if(celsius>=-99&&celsius<=125)die_c=int8_t(std::lround(celsius));
#endif
    v12::r2_shadow_temperature(tick,int32_t(std::llround(double(celsius)*1000)));
  }
}
#endif
// Share identical boot failure reporting without changing retirement or RTC writes.
[[gnu::noinline]] static void boot_fatal(const char* reason){
  v12::fault_watchdog_fatal();std::printf("W12_V12_FATAL reason=%s\n",reason);
}
#ifdef PTOB_W12_PORTRAIT
static void portrait_button(bool pressed,uint64_t now){
 if(pressed){
  const bool wake=saver.active();
  saver.reset();
#ifdef PTOB_HV4
  if(wake){wake_tap=true;page=display_pages::Front;last_ui=0;}
#else
  if(wake){menu.reset(true);last_ui=0;return;} // Consume the whole wake gesture, including a long hold.
#endif
 }
 const auto old_item=menu.item;const auto old_progress=menu.progress;
#ifdef PTOB_HV4
 const auto was_release=menu.release;
 const auto action=menu.update(pressed,now,portrait_lora,shown_gm,shown_ble);
 using Action=hv4::Menu::Action;
 if(was_release!=menu.release)last_ui=0;
 if(wake_tap&&!menu.busy()){
  wake_tap=false;
  if(action==Action::Page)return;
 }
 if(menu.item!=hv4::Menu::Closed)wake_tap=false;
#else
 const auto action=menu.update(pressed,now,portrait_lora);

 using Action=w12::PortraitMenu::Action;
#endif
 bool accepted=false;
 switch(action){
 case Action::None:break;
 case Action::Profile:
#ifdef PTOB_HV4_GM
  accepted=v12::r2_gm_profile(!shown_gm);
  menu.result(accepted);
  if(accepted){page=display_pages::Front;saver.reset();}
  else if(!shown_ble)menu.feedback="TURN BLE ON FIRST";
#endif
  break;
#ifdef PTOB_HV4
 case Action::Details:page=display_pages::LoraRx;break;
#endif
 case Action::Page:
#ifdef PTOB_HV4
  if(page==display_pages::Gps&&portrait_lora)page=display_pages::LoraRx;
  else if((page==display_pages::Gps||page==display_pages::LoraRx)&&shown_gm)page=display_pages::Network;
  else if(page==display_pages::Gps||page==display_pages::Network||page==display_pages::LoraRx){
   page=display_pages::Front;menu.open(now);
  }else page=display_pages::next(page);
#else
  if(page==display_pages::Front)page=display_pages::Precision;
  else if(page==display_pages::Precision&&portrait_lora)page=display_pages::LoraRx;
  else if(page!=display_pages::Gps&&gps_ready)page=display_pages::Gps;
  else page=display_pages::Front;
#endif
  break;
#ifdef PTOB_HV4
 case Action::Parent:accepted=v12::r2_min_hop(menu.item-hv4::Menu::Parent);break;
#else
 case Action::Parent:accepted=v12::r2_set_relay_only(!shown_relay);break;
#endif
 case Action::Ble:
  if(shown_ble){ble_parked=true;v12::r2_stop();accepted=true;}
  else if(v12::r2_client_start(now)){ble_parked=false;accepted=true;}
  break;
 case Action::LoRa:
#ifdef PTOB_W12_LORA_RX
  accepted=w12_lora_mode(shown_lora?w12::LoRaMode::KeepOff:w12::LoRaMode::KeepOn);
#endif
  break;
 case Action::Power:
  if(power_off.request(update_gate,now)){stop_all();v12::capture_stop();display_blank();}
#ifdef PTOB_HV4
  else menu.feedback="POWER OFF REFUSED";
#endif
  break;
 }
 if(action==Action::Parent||action==Action::Ble||action==Action::LoRa)menu.feedback=accepted?"REQUESTED":"REFUSED";
 if(action!=Action::None||old_item!=menu.item||old_progress!=menu.progress)last_ui=0;
}
#endif
extern "C" void app_main(){
#ifdef PTOB_ESP_P1
  usb_serial_jtag_driver_config_t console{};console.rx_buffer_size=512;console.tx_buffer_size=4096;
  if(usb_serial_jtag_driver_install(&console)!=ESP_OK){boot_fatal("USB_DRIVER");return;}
  if(!ptob_boot(V12_BUILD_ID))return;
#ifdef PTOB_MR_OBSERVER
  ble_parked=true;
#endif
#endif
  uint8_t factory[6]{};esp_read_mac(factory,ESP_MAC_EFUSE_FACTORY);
  std::snprintf(factory_text,sizeof(factory_text),"%02x:%02x:%02x:%02x:%02x:%02x",
    factory[0],factory[1],factory[2],factory[3],factory[4],factory[5]);
  const auto device=v12::native_device_binding();
  identity=device&&!std::memcmp(factory,device->factory,6);esp_fill_random(&session,sizeof(session));
#ifdef PTOB_HV4
  // A zero enrollment can never match a usable factory address. Keep the
  // entire application linked for offline image and memory checks.
  static const volatile bool offline=HV4_OFFLINE;
  identity=identity&&!offline;
#endif
  std::printf("W12_V12_BOOT unit=%s factory=%s identity=%u session=%016" PRIx64
    " source=%s build=%s\n",
    V12_UNIT,factory_text,unsigned(identity),session,V12_SOURCE_REVISION,V12_BUILD_ID);
  if(!identity||!session){std::printf("W12_V12_FATAL reason=BINDING peripherals=UNTOUCHED\n");return;}
  if(!v12::fault_watchdog_start(factory,session)){std::printf("W12_V12_FATAL reason=FAULT_SUPERVISOR\n");return;}
#ifdef PTOB_HV4_PRIMARY
  diagnostics::start();
#endif
  // This initial diagnostic candidate never initializes, migrates or writes
  // legacy NVS. Native credentials remain refused until that separate gate.
  gptimer_config_t timer{};timer.clk_src=GPTIMER_CLK_SRC_XTAL;
  timer.direction=GPTIMER_COUNT_UP;timer.resolution_hz=20000000;
  if(gptimer_new_timer(&timer,&clock_timer)!=ESP_OK||gptimer_enable(clock_timer)!=ESP_OK||gptimer_start(clock_timer)!=ESP_OK){
    boot_fatal("TIMER");return;}
#ifdef PTOB_W12_FINE_CLOCK
  uint64_t fine_factory=0;for(const auto b:factory)fine_factory=(fine_factory<<8)|b;
  if(!w12_fine_start(session,fine_factory,micros())){
    boot_fatal("FINE_COUNTER");return;}
#endif
#ifndef PTOB_ESP_P1
  usb_serial_jtag_driver_config_t console{};console.rx_buffer_size=512;console.tx_buffer_size=4096;
  if(usb_serial_jtag_driver_install(&console)!=ESP_OK){boot_fatal("USB_DRIVER");return;}
#endif
  if(!v12::log_start()){boot_fatal("LOG_WORKER");return;}
  gpio_config_t button{};button.pin_bit_mask=1;button.mode=GPIO_MODE_INPUT;button.pull_up_en=GPIO_PULLUP_ENABLE;
  if(gpio_config(&button)!=ESP_OK){boot_fatal("BUTTON");return;}
  if(w12::power_wake_init()!=ESP_OK){boot_fatal("POWER_WAKE");return;}
#ifdef PTOB_W12_PORTRAIT
  menu.reset(gpio_get_level(GPIO_NUM_0)==0);
#else
  w12::MainButton buttons(gpio_get_level(GPIO_NUM_0)==0);
#endif
  ui_ready=display_init();gps_ready=gnss_pps::init(clock_timer,pps);
#ifdef V12_R2_ENABLED
  if(!v12::r2_init(session,factory)){boot_fatal("ENROLLMENT");return;}
  gnss_pps::set_nmea_consumer([](const uint8_t* bytes,unsigned n){v12::r2_nmea(bytes,n,micros());});
#ifdef V12_R2_FIELD_CLIENT
#if V12_R2_CONFIG == 13
  // Current R2 policy and enrollment identity are in mandatory CRC status.
#else
  std::printf("W12_R2_BOOT profile=%s enrollment_sha=%s self=3 roster=4 RF=AUTO_CLIENT_AFTER_HOST_SYNC active=PERSISTENT_ONCE_PER_BOOT precision=UNAVAILABLE\n",V12_R2_PROFILE,V12_R2_ENROLLMENT_SHA);
#endif
#else
  std::printf("W12_R2_BOOT profile=%s enrollment_sha=%s self=3 roster=4 RF=OFF active=FINITE_ONCE_PER_BOOT precision=UNAVAILABLE\n",V12_R2_PROFILE,V12_R2_ENROLLMENT_SHA);
#endif
#endif
  v12::diagnostic_tx_identity(factory,session);
  const uint8_t wire_id=device->wire_id;
  if(!ui_ready||!v12::lora_start_worker()||!v12::direct_init(factory,wire_id)||!v12::public_observer_init()||!v12::transport_init()){
    boot_fatal("UI_OR_NATIVE_HOST_INIT RF=OFF");return;}
  v12::fault_watchdog_host_expected();
  while(true){
#ifdef PTOB_W12_SHADOW_HOLDOVER
    shadow_temperature_poll();
#endif
    // Independent of output and the NimBLE task: expiry remains visible even
    // when that owner is yielding inside an HCI enable/stop. This observer only
    // latches/queues cleanup; it cannot certify physical quiet or retry RF.
    v12::transport_observe_lease(micros());v12::diagnostic_tx_observe_lease(micros());
#ifdef V12_R2_ENABLED
    v12::r2_observe(micros());
#endif
    #ifndef V12_GPS_SHADOW_OBSERVER
#ifdef PTOB_G1_PPS_DIAGNOSTIC
    observe_production_pps_diagnostic();
#endif
    gnss_pps::poll(ticks());
#ifdef PTOB_HV4_GM
    static uint64_t next_sample;
    const auto sampled=micros();
    if(sampled>=next_sample){
      next_sample=sampled+50000;
#ifdef PTOB_HV4_PRIMARY
      const auto pair=hv4_fine_pair(diagnostics::pairs);
      const auto sample_tick=pair.tick;
      const auto associated=pair.at;
#else
      const auto sample_tick=ticks();
      const auto associated=sampled;
#endif
      const auto view=gnss_pps::shadow_view(sample_tick);
#ifdef PTOB_HV4_PRIMARY
      hv4::gm::model(gnss_pps::mapped_model(),sample_tick,view.ns);
#endif
      const auto ref=gnss_pps::reference();
      const bool ready=ref.fix&&ref.coherent>=3&&ref.epoch==view.generation&&
                       view.valid&&view.ns>0&&gnss_pps::source_models_ready();
      hv4::gm::Evidence evidence{};
#ifdef PTOB_HV4_PRIMARY
      evidence={ref.coherent,gnss_pps::source_rejected(),
          (!sample_tick?2048u:0u)|(!ref.fix?1u:0u)|(ref.coherent<3?2u:0u)|(ref.epoch!=view.generation?4u:0u)|
          (!view.valid||view.ns<=0?8u:0u)|(!gnss_pps::source_models_ready()?16u:0u),
          gnss_pps::source_break()};
#endif
      hv4::gm::sample(associated,ready?view.ns/1000:0,view.pps_age_ticks,view.rmc_age_ticks,view.generation,evidence);
#ifdef PTOB_HV4_PRIMARY
      diagnostics::checkpoint(sampled);
#endif
    }
#endif
    #endif
    input();
#ifdef V12_GPS_SHADOW_OBSERVER
    observe_gps_actuator();
#else
#if defined(V12_R2_ENABLED) && V12_R2_CONFIG == 13
#ifndef PTOB_HV4_GM
    aid_gnss_from_ble();
#endif
#endif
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
#ifdef PTOB_W12_PORTRAIT
    if(!update_gate.latched())portrait_button(gpio_get_level(GPIO_NUM_0)==0,micros());
#else
    const auto button_now=ticks();
    const auto action=buttons.update(gpio_get_level(GPIO_NUM_0)==0,button_now,page);
    if(action==w12::MainButton::Sleep&&power_off.request(update_gate,micros())){
      stop_all();v12::capture_stop();display_blank();
    }
#if defined(V12_R2_ENABLED) && V12_R2_CONFIG == 13
    if(action==w12::MainButton::ToggleRelayOnly&&!update_gate.latched()){
      const auto radio=v12::r2_activity();
      (void)v12::r2_set_relay_only(!radio.relay_only);
    }
#endif
#ifdef PTOB_W12_LORA_RX
    if(action==w12::MainButton::ToggleTx&&page==display_pages::LoraRx&&!update_gate.latched()){(void)w12_lora_cycle();last_ui=0;}
#endif
    if(action==w12::MainButton::NextPage&&!update_gate.latched()){
#ifdef V12_R2_ENABLED
      // The R2 client has one clock dashboard; diagnostics stay on serial.
#ifdef V12_GPS_SHADOW_OBSERVER
      page=page==display_pages::Front?display_pages::Gps:display_pages::Front;
#else
      page=page==display_pages::Front?display_pages::Precision:page==display_pages::Precision?display_pages::LoraRx:display_pages::Front;last_ui=0;
#endif
#else
      page=display_pages::next(page);
#endif
    }
#endif
    v12::Report row;for(unsigned budget=0;budget<8&&v12::transport_pop(row);++budget){
      if(!row.refusal&&(row.kind==1||row.kind==3))v12::public_observer_enqueue(row.bytes,row.length);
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
#ifdef PTOB_ESP_P1
    ptob_setup_poll(micros(),update_gate.stage==v12::UpdateStage::Ready);
#endif
    if(power_off.ready(update_gate.stage,gpio_get_level(GPIO_NUM_0)==0,now)){
      const int rc=w12::power_off();update_gate.stage=v12::UpdateStage::Fault;
      v12::fault_watchdog_fatal();std::printf("W12_V12_FATAL reason=POWER_OFF rc=%d\n",rc);
    }
    bool update_ui=!last_ui||ui_deadline.due(now);
#ifdef PTOB_W12_PORTRAIT
    update_ui|=portrait_hold.due(now);
#endif
#ifdef V12_R2_ENABLED
    // Clear a revoked root/fault promptly;1s is only the routine repaint cadence.
    update_ui|=r2_authority_update_needed();
#endif
    if(update_ui&&!power_off.requested()){last_ui=now;ui();}
#if defined(V12_R2_ENABLED) && V12_R2_CONFIG == 13
    if(ui_ready&&!power_off.requested()&&now-last_indicator_us>=20000){
      last_indicator_us=now;const auto now20=ticks();const auto gps=gnss_pps::activity(now20);
      const auto radio=v12::r2_activity();
      const auto lamps=indicator_model.update(now20,radio.rx,radio.tx,
        radio.requested&&!radio.fault&&!radio.mode_pending,radio.tx_armed,gps.packet20,gps.pps20,gps.fix);
      if(ui_subus&&!lamps.subus)last_ui=0; // Withdraw the header on the next main pass, too.
      ui_subus=lamps.subus;ui_gps_present=lamps.gps;
      ui_gps_lamps=uint8_t(lamps.pps)|(uint8_t(lamps.rx)<<1)|(uint8_t(lamps.tx)<<2);
#ifdef PTOB_W12_PORTRAIT
#ifdef PTOB_HV4
      display_physical_pps(gps_ready&&lamps.pps);
#endif
      display_packet_lamps(radio.packet_mask);
#else
#ifdef PTOB_W12_DUAL_UI
      if(page!=display_pages::LoraRx)
#endif
      display_update_indicators(lamps.pps,lamps.rx,lamps.tx);
#endif
    }
#endif
    clock_fault_progress();
    vTaskDelay(pdMS_TO_TICKS(1));
  }
}
