#include "controller_diag.h"
/* SPDX-License-Identifier: Apache-2.0 */
#include "app.h"
#include "gm_diagnostics.h"
#ifdef R2_GM7_NATIVE
#include "gm7_service.h"
#endif
#include "health.h"
#include "timing_events.h"
#include "ble_causal_events.h"
#include "initiator_diag.h"
#include "watchdog.h"
#include "time_service.h"
#ifdef R2_TZ_AUTO
#include "time_zone_config.h"
#endif
#include "capture.h"
#include "gnss_aid.h"
#ifdef R2_PC_PROFILE
#include "pc_experiment.h"
#endif
#ifdef R2_DC_PROFILE
#include "direct_connect.h"
#include "dc_gnss.h"
#endif
#ifdef R2_USB_SOF_PROBE
#include "usb_sof_probe.h"
#endif
#ifdef R2_USB_SOURCE_STREAM
#include "usb_source.h"
#endif
#include "ui.h"
#ifdef CONFIG_BOARD_HT1
#include "ht1_motion.h"
#endif
#ifdef R2_LORA
#include "lora_service.h"
#include "lora_watchdog.h"
#if defined(R2_GM7_NATIVE) && (defined(R2_LORA_PASSIVE_SLOW)||defined(R2_LORA_PASSIVE_FAST))
#include "rf_clock.h"
#endif
#endif
#ifdef R2_NATIVE_BLE
#include "ble_service.h"
#include "gnss_aid.h"
#include "radio_service.h"
#include "radio_audit.h"
#include "radio_capture.h"
#include "diagnostic.h"
#include "fault_boot.h"
#ifdef R2_TIMING_CHECKPOINT
#include "timing_checkpoint.h"
#endif
#ifdef R2_RC_PROFILE
#include "rc_unicast.h"
#include "rc_dynamic_service.h"
#include "rc_depth_display.h"
#include "runtime_profile.h"
#endif
#include "r2_enrollment.h"
#endif
#include "rc_shadow.h"
#include "bounded_json.h"
#include "lora_hf_watch.h"
#define R2_CONSOLE_FORMAT_OWNER
#include "console_formats.h"
#include "rc_direct_calibration.h"
#include "build_identity.h"
#ifdef R2_RC_PROFILE
#include <hal/nrf_clock.h>
#endif
#include <errno.h>
#include <stdio.h>
#include <string.h>
struct trace_record { uint64_t ms; uint32_t kind; int result; };
static struct trace_record trace[R2_TRACE_COUNT];
static unsigned trace_count, trace_lost;
static struct r2_identity identity;
#ifdef R2_COMMON_IMAGE
#include "mesh_boot.h"
const char *r2_runtime_silicon(void) { return identity.silicon; }
#endif
static struct r2_maint maintenance;
static uint32_t reply_sequence, last_request, rejected, heartbeat;
static bool startup_decided, platform_ready, boot_timeout;
/* The main owner finishes formatting before console_reply copies the frame
 * into its owned queue. Share that lifetime instead of duplicating 2976B RAM;
 * r2_frame explicitly supports this overlap. Capacities are unchanged. */
static union {char json[R2_REPLY_BYTES-96];char frame[R2_REPLY_BYTES];} reply_buffers;
#define json reply_buffers.json
#define frame reply_buffers.frame

/* All commands use the same framed response and original arrival deadline. */
static void __attribute__((noinline)) send_reply(const struct r2_request *request,uint64_t arrival)
{
  int n=r2_frame(frame,sizeof frame,request->id,++reply_sequence,json);
  if(n>0)(void)r2_console_reply(frame,(size_t)n,arrival+R2_REPLY_MS);
}
static bool diagnostic_busy(void)
{
#ifdef R2_NATIVE_BLE
  return r2_diag_busy();
#else
  return false;
#endif
}
static void event(uint32_t kind,int result)
{
  if(kind==5&&result>=0)return; /* No routine command trace after boot. */
  if(trace_count==R2_TRACE_COUNT) { if(trace_lost<UINT32_MAX) ++trace_lost; return; }
  trace[trace_count++]=(struct trace_record){.ms=k_uptime_get(),.kind=kind,.result=result};
}
#ifdef R2_NATIVE_BLE
static const char *error_name(int code){
 return !code?"NONE":code==-ETIMEDOUT?"ETIMEDOUT":code==-ESTALE?"ESTALE":
        code==-ERANGE?"ERANGE":code==-EFAULT?"EFAULT":code==-ENOBUFS?"ENOBUFS":"OTHER";
}
#endif
static void __attribute__((noinline)) clock_reply(const struct r2_request *r,uint64_t arrival)
{
#ifdef R2_DC_PROFILE
  uint32_t gnss_bridge[5];r2_dc_gnss_status(gnss_bridge);
#endif
  struct r2_clock_view t;uint32_t drops;r2_time_snapshot(&t,&drops);
  struct r2_pps_precision_view q;r2_time_precision_snapshot(&q);
  struct r2_gnss_aid_status aid;r2_gnss_aid_status(&aid);
  struct r2_source_pps_view source_pps;r2_time_source_pps_snapshot(&source_pps);
  struct clock_json_context {const char *source;uint32_t drops;int capture_error;};
  const struct clock_json_context context={R2_SOURCE_SHA,drops,r2_capture_error()};
#define CJ(kind,key,member) R2_JSON_FIELD(kind,key,1,struct r2_clock_view,member)
#define QJ(kind,key,member) R2_JSON_FIELD(kind,key,2,struct r2_pps_precision_view,member)
#define XJ(kind,key,member) R2_JSON_FIELD(kind,key,3,struct clock_json_context,member)
  static const struct r2_json_field fields[]={
    XJ(R2_J_STRING,R2_KEY(source),source),R2_JSON_FIELD(R2_J_HEX64,R2_KEY(boot),0,struct r2_identity,boot),
    CJ(R2_J_U32,R2_KEY(state),state),CJ(R2_J_BOOL,R2_KEY(valid),valid),
    CJ(R2_J_I64,R2_KEY(utc_us),utc_us),CJ(R2_J_I64,R2_KEY(mono_us),mono_us),
    CJ(R2_J_I64,R2_KEY(gps_age_us),gps_age_us),CJ(R2_J_I64,R2_KEY(pps_age_us),pps_age_us),
    CJ(R2_J_I64,R2_KEY(rx_age_us),rx_age_us),CJ(R2_J_I64,R2_KEY(gga_age_us),gga_age_us),CJ(R2_J_U16,R2_KEY(gga_hdop_centi),gga_hdop_centi),
    CJ(R2_J_I32,R2_KEY(input_error),input_error),CJ(R2_J_I32,R2_KEY(rate_ppb),rate_ppb),CJ(R2_J_I64,R2_KEY(phase_us),phase_us),
    CJ(R2_J_BOOL,R2_KEY(rate_valid),rate_valid),CJ(R2_J_BOOL,R2_KEY(source_available),source_available),
    CJ(R2_J_U32,R2_KEY(generation),generation),CJ(R2_J_U32,R2_KEY(source_epoch),source_epoch),
    CJ(R2_J_U32,R2_KEY(pairs),pairs),CJ(R2_J_U32,R2_KEY(accepted),accepted),CJ(R2_J_U32,R2_KEY(rejected),rejected),
    CJ(R2_J_U32,R2_KEY(faults),faults),CJ(R2_J_U32,R2_KEY(reason),reason),CJ(R2_J_U32,R2_KEY(association),association),
    CJ(R2_J_U32,R2_KEY(pps_edges),pps_edges),CJ(R2_J_U32,R2_KEY(pps_rejected),pps_rejected),
    CJ(R2_J_BOOL,R2_KEY(pps_present),pps_present),CJ(R2_J_BOOL,R2_KEY(fix_active),fix_active),
    CJ(R2_J_U32,R2_KEY(sats_used),sats_used),CJ(R2_J_U32,R2_KEY(gga_count),gga_count),XJ(R2_J_U32,R2_KEY(queue_drops),drops),
    QJ(R2_J_U64,R2_KEY(pps_capture_epoch),epoch),QJ(R2_J_I64,R2_KEY(pps_capture_age_us),age_us),QJ(R2_J_U32,R2_KEY(pps_fit_samples),samples),
    QJ(R2_J_BOOL,R2_KEY(pps_rate_valid),rate_valid),QJ(R2_J_BOOL,R2_KEY(pps_fit_valid),fit_valid),
    QJ(R2_J_I32,R2_KEY(pps_drift_ppb),drift_ppb),QJ(R2_J_I32,R2_KEY(pps_trim_ppb),trim_ppb),
    QJ(R2_J_U32,R2_KEY(pps_fit_rms_ns),fit_rms_ns),QJ(R2_J_U32,R2_KEY(pps_prediction_rms_ns),prediction_rms_ns),
    XJ(R2_J_I32,R2_KEY(native_capture_error),capture_error)};
#undef CJ
#undef QJ
#undef XJ
  const void *bases[]={&identity,&t,&q,&context};
  struct r2_json writer;r2_json_init(&writer,json,sizeof json);r2_json_text(&writer,"{");
  r2_json_fields(&writer,fields,sizeof fields/sizeof fields[0],bases,4);
#ifdef R2_GM7_NATIVE
  r2_json_format(&writer,",\"gnss_rx_rearms\":%u",r2_gnss_rx_rearms());
#endif
#ifdef R2_HT1
  unsigned setup[5],model[4];r2_gnss_setup_status(setup);r2_gnss_model_status(model);
  int gsv_age=t.gsv_peak_dbhz==UINT8_MAX?-1:(uint8_t)((uint8_t)(t.mono_us/1000000)-t.gsv_at_s);
  int receiver_at=r2_json_result(&writer);
  if(receiver_at<0||(size_t)receiver_at>=sizeof json)return;
  int receiver=r2_console_snprintf(json+receiver_at,sizeof json-(size_t)receiver_at,clock_receiver,
    ",\"gnss_setup\":[%u,%u,%u],\"gnss_receiver\":[%u,%u],\"gnss_model\":[%u,%u,%u,%u],\"gsv\":[%d,%u,%u],"
    "\"fix_dimension\":%u,\"pps_led\":%s,\"pps_hold\":%s,\"pps_led_hw\":%s",
    setup[0],setup[1],setup[2],setup[3],setup[4],model[0],model[1],model[2],model[3],gsv_age,t.gsv_group_sats,gsv_age<0?0u:t.gsv_peak_dbhz,
    r2_time_gnss_dimension(),
    r2_json_bool(r2_capture_pps_led_active()),r2_json_bool(t.state==R2_TIME_PPS_HOLD),
    r2_json_bool(r2_capture_pps_led_available()));
  if(receiver<0||(size_t)receiver>=sizeof json-(size_t)receiver_at)return;
  writer.used+=(size_t)receiver;
#endif
#if defined(R2_GM7_NATIVE) && !defined(R2_HT1)
  r2_json_format(&writer,",\"pps_hold\":%s",r2_json_bool(t.state==R2_TIME_PPS_HOLD));
#endif
  int source_at=r2_json_result(&writer);
  if(source_at<0||(size_t)source_at>=sizeof json||reply_sequence==UINT32_MAX)return;
  int source_size=r2_console_snprintf(json+source_at,sizeof json-(size_t)source_at,clock_source,
    ",\"source_pps\":[%llu,%llu,%llu,%llu,%llu,%d,%u,%s],\"rmc\":[%u,%u],\"aid\":[%u,%u,%u,%u,%d,%s,%llu],",
    (unsigned long long)source_pps.tick,(unsigned long long)source_pps.epoch,(unsigned long long)source_pps.ns,(unsigned long long)source_pps.generation,(unsigned long long)source_pps.map_from,source_pps.phase_ns,source_pps.observations, r2_json_bool(source_pps.valid),t.rmc_status,t.rmc_mode,aid.attempts,aid.completed,aid.aborted,aid.ack,aid.result, r2_json_bool(aid.busy),(unsigned long long)aid.utc_ms);
  if(source_size<0||(size_t)source_size>=sizeof json-(size_t)source_at)return;
  writer.used+=(size_t)source_size;
#ifdef R2_DC_PROFILE
  r2_json_format(&writer,"\"dc_gnss_bridge\":[%u,%u,%u,%u,%u],",
    gnss_bridge[0],gnss_bridge[1],gnss_bridge[2],gnss_bridge[3],gnss_bridge[4]);
#endif
  r2_json_text(&writer,"\"precision\":\"UNKNOWN\",\"timescale\":\"POSIX_UTC_ESTIMATE\",\"uncertainty_us\":null}");
  int n=r2_json_result(&writer);
  if(n<0||(size_t)n>=sizeof(json)||reply_sequence==UINT32_MAX)return;
#ifdef R2_TZ_AUTO
  struct r2_position position;r2_time_position_snapshot(&position);
  uint64_t now=(uint64_t)r2_time_now_us();
  uint64_t age=position.valid&&position.received_us>=0&&now>=(uint64_t)position.received_us?
    now-(uint64_t)position.received_us:UINT64_MAX;
  int extra=r2_console_snprintf(json+n-1,sizeof(json)-(size_t)n+1,position_reply,
    ",\"position\":{\"lat_e7\":%ld,\"lon_e7\":%ld,\"age_us\":%llu,\"valid\":%s}}",
    (long)position.latitude_e7,(long)position.longitude_e7,(unsigned long long)age,
 r2_json_bool(age<=R2_TZ_POSITION_US));
  if(extra<0||(size_t)extra>=sizeof(json)-(size_t)n+1)return;
#endif
#if defined(R2_UI_PARTIAL_JOBS)
  if(!r2_ui_critical_append(json,sizeof(json)))return;
#endif
  send_reply(r,arrival);
}
#ifdef R2_NATIVE_BLE
/* Explicit read-only query, never ISR or periodic logging. UINT32_MAX means
 * unavailable. Stack painting tracks historical high-water use, not just the
 * shallow query frame. Native main and shared BLE workqueue have static lives. */
/* Same linker-owned stack bounds and painting convention as pinned Zephyr's
 * thread_analyzer ISR scan. Main-only explicit query: no ISR scan/format/write,
 * allocation, guessed RAM or reset persistence claim. Historical minimum free
 * prefix; sampling perturbs main only and is not a proof against every nesting. */
#if defined(CONFIG_ARM) && defined(CONFIG_INIT_STACKS)
K_KERNEL_STACK_ARRAY_DECLARE(z_interrupt_stacks, CONFIG_MP_MAX_NUM_CPUS,
                             CONFIG_ISR_STACK_SIZE);
#endif
static uint32_t isr_stack_unused(void)
{
#if defined(CONFIG_ARM) && defined(CONFIG_INIT_STACKS)
  const volatile uint8_t *p=(const volatile uint8_t *)K_KERNEL_STACK_BUFFER(z_interrupt_stacks[0]);
  size_t n=K_KERNEL_STACK_SIZEOF(z_interrupt_stacks[0]),i=0;
  while(i<n&&p[i]==0xaa)++i;
  return (uint32_t)i;
#else
  return UINT32_MAX;
#endif
}
static uint32_t stack_unused(bool system_workqueue)
{
#ifdef CONFIG_INIT_STACKS
  size_t unused;
  struct k_thread *thread=system_workqueue?k_work_queue_thread_get(&k_sys_work_q):k_current_get();
  if(!k_thread_stack_space_get(thread,&unused)&&unused<=UINT32_MAX)return (uint32_t)unused;
#endif
  (void)system_workqueue;return UINT32_MAX;
}
#endif
/* Dispatch large diagnostics before entering the general reply frame. The
 * main owner and reply buffers are shared, but their temporary stack frames
 * must not accumulate with LoRa or PPS formatting. Capacities stay fixed. */
#ifdef R2_LORA
static void __attribute__((noinline)) lora_reply(const struct r2_request *r,uint64_t arrival,int result)
{
    int n;
    if(r->op==R2_LORA_UTC)n=r2_lora_utc_json(json,sizeof json,result);
    else
#if defined(R2_LORA_PASSIVE_FAST)||defined(R2_LORA_PASSIVE_SLOW)
#ifdef R2_LORA_LR62
#ifndef R2_HT1
    if(r->op==R2_LORA_DIAGNOSTICS&&r->trace_page==2)n=r2_hf_json(json,sizeof json,result);
    else
#endif
    if(r->op==R2_LORA_DIAGNOSTICS&&r->trace_page)n=r2_lora_power_json(json,sizeof json,result);
    else
#endif
    if(r->op==R2_LORA_DIAGNOSTICS)n=r2_lora_diagnostics_json(json,sizeof json,result);
    else
#endif
    n=r2_lora_json(json,sizeof json,result);
    if(n<=0||(size_t)n>=sizeof json||reply_sequence==UINT32_MAX)return;
    int extra=snprintf(json+n-1,sizeof json-(size_t)n+1,",\"source\":\"%s\"}",R2_SOURCE_SHA);
    if(extra<=0||(size_t)extra>=sizeof json-(size_t)n+1)return;
    send_reply(r,arrival);
    return;
}
#endif
#ifdef R2_NATIVE_BLE
static void __attribute__((noinline)) shadow_reply(const struct r2_request *r,uint64_t arrival,int result)
{
    struct rc_shadow_record q={0};struct rc_shadow_status st;
    struct shadow_json_values {int32_t result,correction;bool found;const char *input;} x={.result=result};
    x.found=r2_shadow_read((uint32_t)r->nonce,&q,&st);
#ifdef R2_COMMON_IMAGE
    x.correction=q.map.lora?0:RC_DIRECT_PPS_CORRECTION_NS;
#else
    x.correction=q.map.lora?0:(r2_enrollment.boundary_field?rc_direct_pps_correction(r2_enrollment.boundary_profile):RC_DIRECT_PPS_CORRECTION_NS);
#endif
    x.input=q.map.lora?"LORA":q.map.local_hold?"BLE_LOCAL_HOLD":q.map.normal?"BLE":"RC_FIELD";
#define SQ(kind,key,member) R2_JSON_FIELD(kind,key,1,struct rc_shadow_record,member)
#define SS(kind,key,member) R2_JSON_FIELD(kind,key,2,struct rc_shadow_status,member)
#define SX(kind,key,member) R2_JSON_FIELD(kind,key,3,struct shadow_json_values,member)
    static const struct r2_json_field fields[]={
      R2_JSON_FIELD(R2_J_CHARS,R2_KEY(silicon),0,struct r2_identity,silicon),
      R2_JSON_FIELD(R2_J_CHARS,R2_KEY(unit),0,struct r2_identity,unit),
      R2_JSON_FIELD(R2_J_HEX64,R2_KEY(boot),0,struct r2_identity,boot),
      SX(R2_J_I32,R2_KEY(result),result),SX(R2_J_BOOL,R2_KEY(found),found),SS(R2_J_BOOL,R2_KEY(enabled),enabled),
      /* request_mask is uint8, so emit it separately below as a promoted u32. */
    };
    static const struct r2_json_field record_fields[]={
      SS(R2_J_U32,R2_KEY(edges),edges),SS(R2_J_U32,R2_KEY(queue_drops),drops),SS(R2_J_U32,R2_KEY(overwritten),overwritten),
      SS(R2_J_U32,R2_KEY(disabled_edges),disabled),SS(R2_J_U32,R2_KEY(duplicates),duplicates),
      SS(R2_J_U64,R2_KEY(now_tick),now_tick),SS(R2_J_U64,R2_KEY(now_epoch),epoch),
      SQ(R2_J_U32,R2_KEY(sequence),sequence),SQ(R2_J_U64,R2_KEY(edge_tick),edge.tick),SQ(R2_J_U64,R2_KEY(edge_epoch),edge.epoch),
      SQ(R2_J_I64,R2_KEY(arrival_us),arrival_us),SQ(R2_J_U32,R2_KEY(reason),reason),SQ(R2_J_BOOL,R2_KEY(map_valid),valid),
      SQ(R2_J_U32,R2_KEY(map_generation),map.map.generation),SQ(R2_J_U64,R2_KEY(activation_lo),map.lo),
      SQ(R2_J_U64,R2_KEY(activation_tick),map.active),SQ(R2_J_U64,R2_KEY(discipline_tick),map.map.effective),
      SQ(R2_J_U64,R2_KEY(relay_ns),relay_ns),SQ(R2_J_I64,R2_KEY(utc_ns),utc_ns),SQ(R2_J_I64,R2_KEY(phase_ns),phase_ns),SQ(R2_J_BOOL,R2_KEY(pll),pll),
      SQ(R2_J_HEX64,R2_KEY(parent),map.parent),SQ(R2_J_HEX64,R2_KEY(parent_boot),map.parent_boot),
      SQ(R2_J_HEX64,R2_KEY(root),map.root),SQ(R2_J_HEX64,R2_KEY(root_boot),map.root_boot),
      SQ(R2_J_U32,R2_KEY(root_epoch),map.root_epoch),SQ(R2_J_U32,R2_KEY(parent_epoch),map.parent_epoch),
      SQ(R2_J_U32,R2_KEY(train),map.train),SQ(R2_J_U32,R2_KEY(accepted),map.accepted),SQ(R2_J_U64,R2_KEY(root_issued_ns),map.issued),
      SQ(R2_J_BOOL,R2_KEY(reference_seen),reference_seen),SQ(R2_J_U32,R2_KEY(association),association),
      SQ(R2_J_BOOL,R2_KEY(reference_fix),reference_fix),SQ(R2_J_BOOL,R2_KEY(reference_pps),reference_pps),
#if defined(R2_HT1) || defined(R2_T096_TIMING_TRIAL)
      SQ(R2_J_BOOL,R2_KEY(reference_hold),reference_hold),
#endif
      SQ(R2_J_U32,R2_KEY(reference_reason),reference_reason),SQ(R2_J_I64,R2_KEY(rmc_utc_us),rmc_utc_us),SQ(R2_J_I64,R2_KEY(rmc_at_us),rmc_at_us),
      SX(R2_J_I32,R2_KEY(applied_phase_correction_ns),correction),SX(R2_J_STRING,R2_KEY(input),input),SQ(R2_J_I32,R2_KEY(applied_lora_delay_ns),map.lora_delay_ns)
    };
#undef SQ
#undef SS
#undef SX
    const void *bases[]={&identity,&q,&st,&x};struct r2_json j;r2_json_init(&j,json,sizeof json);
    r2_json_text(&j,"{\"schema\":2,\"source\":\"" R2_SOURCE_SHA "\",\"commit\":\"" R2_CHILD_COMMIT "\",");
    r2_json_fields(&j,fields,sizeof fields/sizeof fields[0],bases,4);
    r2_json_format(&j,",\"request_mask\":%u,",st.request_mask);
    r2_json_fields(&j,record_fields,sizeof record_fields/sizeof record_fields[0],bases,4);
    r2_json_format(&j,",\"uncorrected_phase_ns\":");
    int64_t raw_phase=q.phase_ns-(q.map.lora?(int64_t)q.map.lora_delay_ns:0);
    if(raw_phase< -INT64_C(500000000))raw_phase+=INT64_C(1000000000);
    else if(raw_phase>=INT64_C(500000000))raw_phase-=INT64_C(1000000000);
    if(q.valid)r2_json_format(&j,"%lld",(long long)raw_phase);else r2_json_format(&j,"null");
    r2_json_format(&j,",\"absolute_error_ns\":null}");int n=r2_json_result(&j);
    if(n<0||(size_t)n>=sizeof json||reply_sequence==UINT32_MAX)return;
#ifdef R2_PC_PROFILE
    int extra=snprintf(json+n-1,sizeof json-(size_t)n+1,",\"image_profile\":\"PC\",\"pc_projection\":%s,\"experimental\":true}", r2_json_bool(q.map.experimental));
    if(extra<0||(size_t)extra>=sizeof json-(size_t)n+1)return;
#endif
    send_reply(r,arrival);
    return;
}
#endif

#ifdef R2_NATIVE_BLE
/* Page 9 snapshots the PT mailbox and formats the causal record. Keep
 * that call chain out of the general reply frame on the main stack. */
static void __attribute__((noinline)) gm_reply(const struct r2_request *r,uint64_t arrival)
{
#ifdef R2_GM7_NATIVE
  uint32_t gm7_profile[5];r2_service_profile_status(gm7_profile);
  int n;
#ifdef R2_BLE_CAUSAL_EVENTS
  if(r->nonce>=10&&r->nonce<=13)n=r2_ble_causal_json(json,sizeof json,identity.boot,(unsigned)r->nonce);
  else
#endif
  n=r2_gm7_diagnostic_format(json,sizeof json,(unsigned)r->nonce,R2_SOURCE_SHA,identity.boot,!gm7_profile[0]&&!gm7_profile[1]);
#else
  int n=snprintf(json,sizeof json,"{\"schema\":1,\"source\":\"%s\",\"boot\":\"%016llx\",\"available\":false}",R2_SOURCE_SHA,(unsigned long long)identity.boot);
#endif
  if(n<0||reply_sequence==UINT32_MAX)return;
  send_reply(r,arrival);
}
#endif

/* Keep the large USB command dispatcher within the existing app partition. */
#if defined(R2_RC_PROFILE) && defined(__GNUC__) && !defined(__clang__)
__attribute__((optimize("no-guess-branch-probability")))
#endif
static void __attribute__((noinline)) reply_body(const struct r2_request *r,uint64_t arrival,int result)
{
  if(r->op==R2_MENU){
    struct r2_ui_status u;r2_ui_snapshot(&u);bool rx=false;unsigned min_hop=0;
#ifdef R2_GM7_NATIVE
    rx=r2_service_ble_rx_requested();min_hop=r2_service_ble_min_hop();
#endif
    int n=r2_console_snprintf(json,sizeof json,menu,"{\"source\":\"%s\",\"boot\":\"%016llx\",\"silicon\":\"%s\",\"unit\":\"%s\",\"result\":%d,\"open\":%s,\"item\":%u,\"lora_menu\":%s,\"profile_menu\":%s,\"ble_menu\":%s,\"idle_seconds\":%u,\"hold_percent\":%u,\"button_down\":%s,\"drawn\":%s,\"page\":%u,\"ble_rx_requested\":%s,\"ble_min_hop\":%u,\"action_result\":%d,\"action_item\":%u}",R2_SOURCE_SHA,(unsigned long long)identity.boot,identity.silicon,identity.unit,result, r2_json_bool(u.menu.open),u.menu.item, r2_json_bool(u.menu.lora),r2_json_bool(u.menu.range),r2_json_bool(u.menu.ble),u.menu.seconds,u.menu.hold_percent, r2_json_bool(u.button_down), r2_json_bool(u.drawn_menu),u.page, r2_json_bool(rx),min_hop,u.menu_result,u.menu_result_item);
    if(n<0||(size_t)n>=sizeof json||reply_sequence==UINT32_MAX)return;
#ifdef CONFIG_BOARD_HT1
    struct ht1_motion v=ht1_motion_snapshot();
    bool fresh=ht1_motion_fresh(&v,(uint32_t)k_uptime_get());
    if(n<1)return;
    int extra=r2_console_snprintf(json+n-1,sizeof json-(size_t)n+1,motion,
        ",\"motion\":[%u,%u,%d,%d,%d,%d,%d,%d,%u,%u],\"imu_activity\":[%u,%u]}",
        v.ms,v.flags,v.accel[0],v.accel[1],v.accel[2],v.mag[0],v.mag[1],v.mag[2],v.flipped,v.heading,
        fresh?(unsigned)v.activity:HT1_NO_IMU,fresh?v.quiet_s:0u);
    if(extra<0||(size_t)extra>=sizeof json-(size_t)n+1)return;
#endif
    send_reply(r,arrival);
    return;
  }
#ifdef R2_PC_PROFILE
  if(r->op==R2_PC||r->op==R2_PC_RUN||r->op==R2_PC_CYCLE||r->op==R2_PC_ALIGN){
    int n=r2_pc_json(json,sizeof json,r->op==R2_PC?(uint32_t)r->nonce:UINT32_MAX,result);
    if(n<=0||(size_t)n>=sizeof json||reply_sequence==UINT32_MAX)return;
    int extra=snprintf(json+n-1,sizeof json-(size_t)n+1,",\"source\":\"%s\",\"commit\":\"%s\",\"boot\":\"%016llx\",\"silicon\":\"%s\",\"unit\":\"%s\"}",R2_SOURCE_SHA,R2_CHILD_COMMIT,(unsigned long long)identity.boot,identity.silicon,identity.unit);
    if(extra<0||(size_t)extra>=sizeof json-(size_t)n+1)return;
    send_reply(r,arrival);
    return;
  }
#endif

#ifdef R2_DC_PROFILE
  if(r->op==R2_PRECISION){
    uint32_t rms=0;unsigned samples=0;bool valid=r2_dc_metric(&rms,&samples);
    int n=snprintf(json,sizeof json,"{\"source\":\"%s\",\"boot\":\"%016llx\",\"image_profile\":\"DC\",\"metric\":\"GNSS_MAPPED_USB_SOF_SPAN_PER_FRAME_RMS\",\"rms_ns\":%u,\"rms_valid\":%s,\"samples\":%u,\"relay_hops\":0,\"absolute_utc_qualified\":false}",R2_SOURCE_SHA,(unsigned long long)identity.boot,rms, r2_json_bool(valid),samples);
    if(n<0||(size_t)n>=sizeof json||reply_sequence==UINT32_MAX)return;
    send_reply(r,arrival);
    return;
  }
#endif
  if(r->op==R2_EVENTS){
    int n=r2_timing_json(json,sizeof json,identity.boot,(uint32_t)r->nonce);
    if(n<=0||reply_sequence==UINT32_MAX)return;
    send_reply(r,arrival);
    return;
  }
#ifdef R2_RC_PROFILE
  if(r->op==R2_RC_PARENT){
    uint64_t parent;bool relay_only;uint32_t profile[5],transport[13],uc[8],acq[20],gm[7],connection[20];
    r2_service_test_parent_status(&parent,&relay_only);r2_service_profile_status(profile);
    r2_service_test_transport_status(transport);r2_uc_stats(uc);r2_service_test_acquisition_status(acq);r2_service_test_gm_admission_status(gm);r2_service_test_connection_status(connection);
    nrf_clock_hfclk_t hf_src;
    uint32_t domains[3]={(unsigned)nrf_clock_lf_src_get(NRF_CLOCK),
     (unsigned)nrf_clock_is_running(NRF_CLOCK,NRF_CLOCK_DOMAIN_LFCLK,NULL),(unsigned)(nrf_clock_is_running(NRF_CLOCK,NRF_CLOCK_DOMAIN_HFCLK,&hf_src)&&hf_src==NRF_CLOCK_HFCLK_HIGH_ACCURACY)};
    int prefix=r2_console_snprintf(json,sizeof json,rc_parent_reply,"{\"source\":\"%s\",\"boot\":\"%016llx\",\"result\":%d,\"rc_parent\":\"%016llx\",\"boot_relay_only\":%s,\"profile_rc\":%s,\"pending\":%s,\"transport\":",
     R2_SOURCE_SHA,(unsigned long long)identity.boot,result,(unsigned long long)parent,
 r2_json_bool(relay_only), r2_json_bool(profile[0]), r2_json_bool(profile[1]));
    if(prefix<0||(size_t)prefix>=sizeof json)return;
    struct r2_json writer={.out=json,.capacity=sizeof json,.used=(size_t)prefix};
    r2_json_u32_array(&writer,transport,13);
    r2_json_text(&writer,",\"clock_domains\":");r2_json_u32_array(&writer,domains,3);
    r2_json_text(&writer,",\"unicast\":");r2_json_u32_array(&writer,uc,8);
    r2_json_text(&writer,",\"acquisition\":");r2_json_u32_array(&writer,acq,20);
    r2_json_text(&writer,",\"gm_admission\":");r2_json_u32_array(&writer,gm,7);
    r2_json_text(&writer,",\"connection\":");r2_json_u32_array(&writer,connection,20);
    r2_json_text(&writer,"}");int n=r2_json_result(&writer);
    if(n<0||(size_t)n>=sizeof json||reply_sequence==UINT32_MAX)return;
    struct r2_rx_loss_capsule capsule;
    if(r2_radio_capture_loss(&capsule)){
      int extra=r2_console_snprintf(json+n-1,sizeof json-(size_t)n+1,rx_loss,",\"rx_loss_capsule\":{\"schema\":1,\"generation\":%u,\"sequence\":%u,\"count\":%u,\"lazy\":%u,\"queued\":%u,\"radio_extra_available\":false,\"entries\":[",capsule.generation,capsule.sequence,capsule.count,capsule.lazy,capsule.queued);
      if(extra<0||(size_t)extra>=sizeof json-(size_t)n+1)return;
      n+=extra-1;
      for(unsigned i=0;i<capsule.count;i++){
        unsigned at=(capsule.sequence-capsule.count+i)%8;
        extra=snprintf(json+n,sizeof json-(size_t)n,"%s[\"%016llx\",%u,%u]",i?",":"",(unsigned long long)capsule.event[at],capsule.outcome[at],capsule.owner[at]);
        if(extra<0||(size_t)extra>=sizeof json-(size_t)n)return;
        n+=extra;
      }
      extra=snprintf(json+n,sizeof json-(size_t)n,"]}}");if(extra<0||(size_t)extra>=sizeof json-(size_t)n)return;
        n+=extra;
    }
    n=r2_init_diag_append(json,sizeof json,n);if(n<=0)return;
    send_reply(r,arrival);
    return;
  }
#endif
#ifdef R2_NATIVE_BLE
  if(r->op==R2_HOLDOVER){
#ifdef R2_RC_PROFILE
    int test_result=0,n;
    if(r->trace_page==3){
      test_result=!r->nonce||(r2_switch_rc_active()&&maintenance.phase==R2_IDLE)?r2_radio_audit_capture((uint32_t)r->nonce):-EACCES;
      n=r2_radio_audit_trace(json,sizeof json,UINT32_MAX);
    }else if(r->trace_page==2)n=r2_radio_audit_trace(json,sizeof json,(uint32_t)r->nonce);
    else{
      test_result=r->seconds?(r2_switch_rc_active()&&maintenance.phase==R2_IDLE?r2_dynamic_service_holdover_test((uint32_t)r->nonce):-EACCES):0;
      n=r2_dynamic_service_holdover_json(json,sizeof json,r->trace_page==1);
    }
    if(n>0&&(size_t)n<sizeof json){int extra=snprintf(json+n-1,sizeof json-(size_t)n+1,",\"source\":\"%s\",\"boot\":\"%016llx\",\"result\":%d}",R2_SOURCE_SHA,(unsigned long long)identity.boot,test_result);if(extra<0)n=-1;else n+=extra-1;}
#else
    int n=snprintf(json,sizeof json,"{\"available\":false}");
#endif
    if(n<=0||reply_sequence==UINT32_MAX)return;
    send_reply(r,arrival);
    return;
  }
  if(r->op==R2_RADIO_AUDIT){
    struct r2_radio_audit_record q={0};struct r2_radio_audit_status st;
    bool found=r2_radio_audit_read((uint32_t)r->nonce,&q,&st);
    int n=r2_console_snprintf(json,sizeof json,
      gm_reference,"{\"schema\":1,\"source\":\"%s\",\"commit\":\"%s\",\"silicon\":\"%s\",\"unit\":\"%s\",\"boot\":\"%016llx\",\"result\":%d,\"found\":%s,\"reference\":\"RAW_ADDRESS_UNCALIBRATED\",\"produced\":%u,\"overwritten\":%u,\"sequence\":%u,\"kind\":%u,\"peer_boot\":\"%016llx\",\"root_boot\":\"%016llx\",\"epoch\":%u,\"peer_epoch\":%u,\"root_epoch\":%u,\"train\":%u,\"publication\":%u,\"event\":%u,\"channel\":%u,\"pdu_crc32\":%u,\"address_raw\":%u,\"raw\":%u,\"tick\":%llu,\"ns\":%llu,\"wire_ticks\":%llu,\"generation\":%llu,\"available\":%llu,\"original_available\":%llu,\"followup\":%llu,\"activation_lo\":%llu,\"activation_hi\":%llu,\"disciplined\":%s}",
      R2_SOURCE_SHA,R2_CHILD_COMMIT,identity.silicon,identity.unit,(unsigned long long)identity.boot,result, r2_json_bool(found),st.produced,st.overwritten,q.sequence,q.kind,
      (unsigned long long)q.peer_boot,(unsigned long long)q.root_boot,q.epoch,q.peer_epoch,q.root_epoch,q.train,q.publication,q.event,q.channel,q.crc,q.address_raw,q.raw,
      (unsigned long long)q.tick,(unsigned long long)q.ns,(unsigned long long)q.wire_ticks,(unsigned long long)q.generation,(unsigned long long)q.available,
      (unsigned long long)q.original_available,(unsigned long long)q.followup,(unsigned long long)q.activation_lo,(unsigned long long)q.activation_hi, r2_json_bool(q.disciplined));
    if(n<0||(size_t)n>=sizeof json||reply_sequence==UINT32_MAX)return;
    send_reply(r,arrival);
    return;
  }

  if(r->op==R2_JOIN){
    struct r2_service_status s;r2_service_snapshot(&s);
    char names[5][49];const char *hex="0123456789abcdef";
    for(unsigned i=0;i<5;i++){const char *name=i?s.peer_names[i-1]:s.name;unsigned j=0;
      for(;j<24&&name[j];j++){uint8_t c=(uint8_t)name[j];names[i][2*j]=hex[c>>4];names[i][2*j+1]=hex[c&15];}names[i][2*j]=0;
    }
    int n=r2_console_snprintf(json,sizeof json,group,"{\"source\":\"%s\",\"boot\":\"%016llx\",\"group_id\":\"%016llx\",\"key_epoch\":%u,\"name_utf8_hex\":\"%s\",\"authenticated_mask\":%u,\"control_capacity\":%u,\"peers\":[{\"id\":\"%016llx\",\"name_hex\":\"%s\"},{\"id\":\"%016llx\",\"name_hex\":\"%s\"},{\"id\":\"%016llx\",\"name_hex\":\"%s\"},{\"id\":\"%016llx\",\"name_hex\":\"%s\"}],\"gm_transport\":[",
      R2_SOURCE_SHA,(unsigned long long)identity.boot,(unsigned long long)s.group_id,s.key_epoch,names[0],s.authenticated_mask,R2_NET_PEERS,
      (unsigned long long)s.identities[0],names[1],(unsigned long long)s.identities[1],names[2],(unsigned long long)s.identities[2],names[3],(unsigned long long)s.identities[3],names[4]);
    uint32_t gm[R2_GM_TRANSPORT_WORDS]={0},pa[6]={0},reference_sequence=0;
#ifndef R2_PC_PROFILE
    if(!s.profile_rc){r2_ble_gm_diagnostics(gm);r2_radio_service_gm_diagnostics(pa);reference_sequence=r2_radio_service_gnss_sequence();}
#endif
    for(unsigned i=0;i<R2_GM_TRANSPORT_WORDS&&n>=0&&(size_t)n<sizeof json;i++){
      int added=snprintf(json+n,sizeof json-(size_t)n,"%s%u",i?",":"",gm[i]);
      if(added<0){n=-1;break;}n+=added;
    }
    if(n>=0&&(size_t)n<sizeof json){int added=r2_console_snprintf(json+n,sizeof json-(size_t)n,group_radio,
      "],\"gm_radio\":[%u,%u,%u,%u,%u,%u],\"gnss_diagnostic_sequence\":%u}",pa[0],pa[1],pa[2],pa[3],pa[4],pa[5],reference_sequence);if(added<0)n=-1;else n+=added;}
    if(n<0||(size_t)n>=sizeof json||reply_sequence==UINT32_MAX)return;
    send_reply(r,arrival);
    return;
  }
  if(r->op==R2_ROUTE){
    struct r2_service_status s;r2_service_snapshot(&s);struct r2_relay_status *v=&s.relay;
    struct r2_radio_capture_stats raw;r2_radio_capture_stats(&raw);
    bool normal_closed=true;uint32_t idle_discards=0;
#if !defined(R2_BOUNDARY_FIELD) || defined(R2_SWITCHABLE_FIELD)
#ifndef R2_PC_PROFILE
    normal_closed=r2_radio_service_closed();idle_discards=r2_radio_service_idle_discards();
#endif
#endif
    int n=r2_console_snprintf(json,sizeof(json),route,"{\"source\":\"%s\",\"commit\":\"%s\",\"silicon\":\"%s\",\"unit\":\"%s\",\"boot\":\"%016llx\",\"at_us\":%llu,\"session\":\"%016llx\",\"field_profile\":%s,\"activation_until_us\":%llu,\"pending\":%s,\"selected\":%s,\"active\":%s,\"persistent\":%s,\"deadline_us\":%llu,\"version\":2,\"root_slot\":%u,\"upstream_slot\":%u,\"role\":%u,\"root_identity\":\"%016llx\",\"upstream_identity\":\"%016llx\",\"root_boot\":\"%016llx\",\"source_epoch\":%u,\"source_created_ns\":%llu,\"source_expires_ns\":%llu,\"source_frame_ns\":%llu,\"source_projection_revision\":%llu,\"train\":%u,\"map_incarnation\":%u,\"lifecycle\":%llu,\"rx_lifecycle\":%llu,\"tx_lifecycle\":%llu,\"accepted_corrections\":%u,\"tx_corrections\":%u,\"correction_age_ms\":%u,\"upstream_update_age_ms\":%u,\"root_source_age_ms\":%u,\"map_valid\":%s,\"selected_utc_us\":%llu,\"quiet\":%s,\"phase_target_ns\":%lld,\"phase_ns\":%lld,\"phase_error_ns\":%lld,\"phase_admitted\":%s,\"retries\":%u,\"bound_ns\":%u,\"bound_known\":false,\"experimental_hold_us\":%u,\"experimental_held\":%s,\"max_reservation_us\":%u,\"max_prepare_us\":%u,\"max_receive_window_us\":%u,\"capture_completed\":%u,\"capture_invalid\":%u,\"capture_overflow\":%u,\"flushed\":%u,\"cost_refusals\":%u,\"rejected\":%u,\"duplicates\":%u,\"error\":%d,\"error_name\":\"%s\",\"fault_line\":%u,\"window_faults\":%u,\"window_recoveries\":%u,\"window_fault_site\":%u,\"window_fault_at_us\":%llu,\"window_fault_deadline_us\":%llu,\"window_recovering\":%s,\"direct_path\":[%llu,%llu,%llu,%llu],\"raw_capture\":[%u,%u,%u,%s],\"normal_receiver_closed\":%s,\"idle_capture_discards\":%u,\"absolute_utc_qualified\":false,\"output_qualified\":false}",
      R2_SOURCE_SHA,R2_CHILD_COMMIT,identity.silicon,identity.unit,(unsigned long long)identity.boot,(unsigned long long)s.at,(unsigned long long)s.relay_session,
 r2_json_bool(s.field_profile),(unsigned long long)s.activation_until, r2_json_bool(s.relay_pending), r2_json_bool(v->selected), r2_json_bool(v->active), r2_json_bool(s.normal),(unsigned long long)s.deadline,
      v->root,v->parent,v->role,(unsigned long long)v->root_identity,(unsigned long long)v->parent_identity,(unsigned long long)v->root_boot,v->source_epoch,
      (unsigned long long)v->source_created_ns,(unsigned long long)v->source_expires_ns,(unsigned long long)v->source_frame_ns,(unsigned long long)v->source_revision,
      v->train,v->map_generation,(unsigned long long)v->lifecycle,(unsigned long long)v->rx_lifecycle,(unsigned long long)v->tx_lifecycle,v->accepted,v->tx_corrections,v->correction_age_ms,v->update_age_ms,v->source_age_ms,
 r2_json_bool(v->map_valid),(unsigned long long)v->utc_us, r2_json_bool(v->quiet),(long long)v->target_ns,(long long)v->phase_ns,(long long)v->error_ns,
 r2_json_bool(v->phase_admitted),v->retries,v->bound_ns,v->deep_hold?750000u:500000u, r2_json_bool((v->held_time&&v->role==1)),v->reservation_max_us,v->prepare_max_us,v->rx_window_max_us,
      v->capture_completed,v->capture_invalid,v->capture_overflow,v->flushed,v->cost_refusals,v->rejected,v->duplicates,v->error,error_name(v->error),v->fault_line,v->window_faults,v->window_recoveries,v->window_fault_site,(unsigned long long)v->window_fault_at,(unsigned long long)v->window_fault_deadline, r2_json_bool(v->window_recovering),(unsigned long long)s.direct_path[0],(unsigned long long)s.direct_path[1],(unsigned long long)s.direct_path[2],(unsigned long long)s.direct_path[3],raw.completed,raw.invalid,raw.overflow, r2_json_bool(raw.armed), r2_json_bool(normal_closed),idle_discards);
    if(n<0||(size_t)n>=sizeof(json)||reply_sequence==UINT32_MAX)return;
    send_reply(r,arrival);
    return;
  }
  if(r->op==R2_PRECISION){
    struct r2_service_status s;r2_service_snapshot(&s);
    struct r2_pps_precision_view p;r2_time_precision_snapshot(&p);
    struct r2_radio_capture_stats raw;r2_radio_capture_stats(&raw);
    int n=r2_console_snprintf(json,sizeof(json),precision,"{\"source\":\"%s\",\"boot\":\"%016llx\",\"at_us\":%llu,\"root\":%u,\"metric\":\"%s\",\"rms_ns\":%u,\"rms_valid\":%s,\"samples\":%u,\"fit_valid\":%s,\"correction_age_valid\":%s,\"correction_age_ms\":%u,\"map_valid\":%s,\"locked\":%s,\"trim_ppb\":%d,\"drift_ppb\":%d,\"drift_valid\":%s,\"accepted\":%u,\"rejected\":%u,\"duplicates\":%u,\"overflows\":%u,\"pps_drift_ppb\":%d,\"pps_trim_ppb\":%d,\"pps_rate_valid\":%s,\"pps_prediction_rms_ns\":%u,\"captured\":%u,\"invalid_captures\":%u,\"rx_capture\":[%u,%u,%u,%u,%u,%u,%u,%u],\"rx_last\":[%llu,%llu,%llu],\"train\":%u,\"publications\":%u,\"tx_reject\":[%u,%u,%u,%u],\"authorized\":%s,\"lease_expired\":%u,\"start_delay_ticks\":%llu,\"publish_ticks\":%llu,\"stale_tx\":%u,\"slot\":%u,\"slot_scans\":%u,\"slot_scan_verified\":%u,\"slot_scan_failures\":%u,\"slot_scan_owned_us\":%llu,\"slot_changes\":%u,\"slot_rollbacks\":%u,\"slot_busy\":%u,\"slot_requests\":%u,\"client_quiet_faults\":%u,\"upstream_recoveries\":%u,\"sync_creating\":%s,\"sync_active\":%s,\"phase_acquiring\":%s,\"discipline_gap_max_us\":%llu,\"holdover_expiries\":%u,\"holdover_recoveries\":%u,\"gm_capable\":%s,\"source_eligible\":%s,\"admission_ms\":%u,\"coordinator\":%u,\"standby\":%u,\"hot_ready\":%s,\"hot_refusal\":%u,\"hello_map_refusals\":%u,\"hello_width_us\":%u,\"quality\":[%u,%u,%u,%u,%u],\"local_estimate\":%s,\"local_estimate_age_limit_ms\":%u,\"local_estimate_bound_known\":false,\"absolute_utc_qualified\":false}",
      R2_SOURCE_SHA,(unsigned long long)identity.boot,(unsigned long long)s.at,s.root,s.profile_rc?"RELATIVE_CAPTURE_FIT_RMS":s.serving?"GM_RADIO_BEAT":"FOLLOWER_DELIVERED_MAP",
      s.precision.rms_ns, r2_json_bool(s.precision.rms_valid),s.precision.samples, r2_json_bool(s.precision.fit_valid), r2_json_bool(s.precision.correction_age_valid),s.precision.correction_age_ms, r2_json_bool(s.precision.map_valid), r2_json_bool(s.precision.locked),s.serving?p.trim_ppb:s.precision.trim_ppb,s.serving?p.raw_rate_ppb:s.precision.drift_ppb, r2_json_bool((s.serving?p.rate_valid:s.precision.drift_valid)),s.precision.accepted,s.precision.rejected,s.precision.duplicates,s.precision.overflows,p.raw_rate_ppb,p.trim_ppb, r2_json_bool(p.rate_valid),p.prediction_rms_ns,s.precision.captured,s.precision.invalid,raw.rx.armed,raw.rx.completed,raw.rx.aborted,raw.rx.no_done,raw.rx.no_address,raw.rx.bad_crc,raw.rx.malformed,raw.rx.overflow,(unsigned long long)raw.rx.last_arm,(unsigned long long)raw.rx.last_complete,(unsigned long long)raw.rx.last_abort,s.precision.train,s.precision.publications,s.precision.tx_reject[0],s.precision.tx_reject[1],s.precision.tx_reject[2],s.precision.tx_reject[3], r2_json_bool(s.precision.authorized),s.lease_expired,(unsigned long long)s.relay.start_delay_ticks,(unsigned long long)s.relay.publish_ticks,s.relay.stale_tx,s.relay.slot,s.relay.slot_scans,s.relay.slot_scan_verified,s.relay.slot_scan_failures,(unsigned long long)s.relay.slot_scan_owned_us,s.relay.slot_changes,s.relay.slot_rollbacks,s.relay.slot_busy,s.relay.slot_requests,s.relay.client_quiet_faults,s.relay.upstream_recoveries, r2_json_bool(s.relay.sync_creating), r2_json_bool(s.relay.sync_active), r2_json_bool(s.relay.phase_acquiring),(unsigned long long)(s.relay.discipline_gap_max_ticks/16),s.relay.holdover_expiries,s.relay.holdover_recoveries, r2_json_bool(s.gm_capable), r2_json_bool(s.source_eligible),s.admission_ms,s.coordinator,s.standby, r2_json_bool(s.hot_ready),s.hot_refusal,s.hello_map_refusals,s.hello_width_us,s.quality.priority1,s.quality.clock_class,s.quality.accuracy,s.quality.variance,s.quality.priority2,
      r2_json_bool(s.profile_rc&&s.active&&!s.error&&!s.closing&&s.rc_deep_display&&!s.precision.locked&&
          k_ticks_to_us_floor64(k_uptime_ticks())<s.rc_display_hold_until),
      RC_DEPTH_DISPLAY_AGE_US/1000);
    if(n<0||n>=(int)sizeof(json)||reply_sequence==UINT32_MAX)return;
    send_reply(r,arrival);
    return;
  }
  if(r->op==R2_DIAG){
    uint8_t bytes[64];char encoded[129];int rc;
#ifdef R2_FAULT_DURABLE
    int wd_result=r2_fault_watchdog_result();unsigned cpu_slot=r2_fault_cpu_slot(),wd_slot=r2_fault_watchdog_slot();
#else
    int wd_result=-ENOTSUP;unsigned cpu_slot=16,wd_slot=16;
#endif
#ifdef R2_NATIVE_BLE
#ifdef R2_GM7_SURVEY
    if(r->trace_page==0x30d){r2_gm7_survey_snapshot(bytes);rc=0;}
    else
#endif
#ifdef R2_RC_AGE_SHADOW
    if(r->trace_page==0x30f){r2_dynamic_recovery_snapshot(bytes);rc=0;}
    else if(r->trace_page==0x30c||r->trace_page==0x30e){
      r2_dynamic_age_snapshot(bytes,r->trace_page==0x30e);rc=0;
    }
    else
#endif
    if(r->trace_page>=R2_RADIO_RX_CHANNEL_PAGE_BASE&&
       r->trace_page<R2_RADIO_RX_CHANNEL_PAGE_BASE+R2_RADIO_RX_CHANNEL_PAGES)
      rc=r2_radio_capture_channel_read(r->trace_page-R2_RADIO_RX_CHANNEL_PAGE_BASE,bytes);
    else
#endif
#ifdef R2_TIMING_CHECKPOINT
    if(r->trace_page>=R2_TIMING_CHECKPOINT_CHUNK&&
       r->trace_page<R2_TIMING_CHECKPOINT_CHUNK+R2_TIMING_CHECKPOINT_SLOTS)
      rc=r2_timing_checkpoint_read(r->trace_page-R2_TIMING_CHECKPOINT_CHUNK,bytes);
    else
#endif
#ifdef R2_FAULT_DURABLE
    if(r->trace_page>=512&&r->trace_page<640)rc=r2_fault_flash_read(r->trace_page-512,bytes);
    else
#endif
    rc=r->trace_page>=256?r2_health_crash_read(r->trace_page-256,bytes):r2_diag_read(r->trace_page/128,r->trace_page%128,bytes);
    for(unsigned i=0;i<64;i++)snprintf(encoded+2*i,3,"%02x",rc?0:bytes[i]);
    int n=r2_console_snprintf(json,sizeof(json),journal,"{\"source\":\"%s\",\"commit\":\"%s\",\"silicon\":\"%s\",\"unit\":\"%s\",\"boot\":\"%016llx\",\"result\":%d,\"runtime_state\":\"RAM_ONLY\",\"diag_state\":%d,\"crash_persist_result\":%d,\"fault_watchdog_result\":%d,\"fault_cpu_slot\":%u,\"fault_watchdog_slot\":%u,\"chunk\":%u,\"hex\":\"%s\"}",R2_SOURCE_SHA,R2_CHILD_COMMIT,identity.silicon,identity.unit,(unsigned long long)identity.boot,rc,r2_diag_state(),r2_diag_crash_result(),wd_result,cpu_slot,wd_slot,r->trace_page,encoded);
    if(n<0||n>=(int)sizeof(json)||reply_sequence==UINT32_MAX)return;
    send_reply(r,arrival);
    return;
  }
  if(r->op==R2_NETWORK){
    struct r2_service_status s;r2_service_snapshot(&s);
    int n=r2_console_snprintf(json,sizeof(json),network,"{\"version\":\"%s\",\"source\":\"%s\",\"commit\":\"%s\",\"silicon\":\"%s\",\"unit\":\"%s\",\"boot\":\"%016llx\",\"at_us\":%llu,\"deadline_us\":%llu,\"active\":%s,\"closed\":%s,\"error\":%d,\"self\":%u,\"coordinator\":%u,\"root\":%u,\"standby\":%u,\"serving\":%s,\"peer_delivery_confirmed\":%s,\"follower\":%s,\"rx\":%u,\"authenticated\":%u,\"rejected\":%u,\"drops\":%u,\"transport_errors\":%u,\"transport_fault\":[%u,%d,%u,%llu],\"gatt_bridge\":[%u,%u,%u,%u,%s],\"control\":{\"management_until_us\":%llu,\"pair_until_us\":%llu,\"hot_withdrawals\":%u,\"last_hot_withdrawal_us\":%llu,\"last_hot_withdrawal_reason\":%u,\"record_age_us\":%u,\"record_age_max_us\":%u,\"rx_latency_max_us\":%u,\"rx_queue_peak\":%u,\"backlog\":%u},\"worker_max_us\":%u,\"cycles\":%u,\"members\":%u,\"service_receipts\":%u,\"service_until_us\":%llu,\"root_boot\":\"%016llx\",\"source_epoch\":%u,\"follower_utc_us\":%llu,\"follower_clock_valid\":%s,\"time_source\":\"%s\",\"close_deadline_us\":%llu,\"closed_at_us\":%llu,\"configured\":%s,\"runtime_state\":\"RAM_ONLY\",\"diag_state\":%d,\"stack_unused_main\":%u,\"stack_unused_sysworkq\":%u,\"stack_unused_isr\":%u,\"stack_unused_owner\":%u,\"stack_unused_precision\":%u,\"pt\":[%u,%u,%u],\"supervision\":[%u,%llu,%llu,%u,%u,%u,%llu,%llu,%llu,%u],\"worker_stages\":[%u,%llu,%u,%llu,%u,%u,%u,%u,%u,%u,%u,%u],\"v14\":[%u,%u,%u,%llu,%llu,%llu,%llu],\"precision\":\"UNKNOWN\"}",
      R2_VERSION,R2_SOURCE_SHA,R2_CHILD_COMMIT,identity.silicon,identity.unit,(unsigned long long)identity.boot,
      (unsigned long long)s.at,(unsigned long long)s.deadline, r2_json_bool(s.active), r2_json_bool(s.closed),s.error,s.self,s.coordinator,s.root,s.standby,
 r2_json_bool(s.serving), r2_json_bool(s.peer_delivery_confirmed), r2_json_bool(s.follower),s.rx,s.authenticated,s.rejected,s.drops,s.errors,s.transport_fault.operation,s.transport_fault.error,s.transport_fault.peer,(unsigned long long)s.transport_fault.at,s.transport_fault.bridge_calls,s.transport_fault.bridge_queue_max_us,s.transport_fault.bridge_call_max_us,s.transport_fault.bridge_timeouts, r2_json_bool(s.transport_fault.bridge_pending),(unsigned long long)s.management_until,(unsigned long long)s.pair_until,s.hot_withdrawals,(unsigned long long)s.hot_withdrawal_at,s.hot_withdrawal_reason,s.record_age_us,s.record_age_max_us,s.rx_latency_max_us,s.rx_queue_peak,s.backlog,s.worker_max_us,s.cycles,s.members,s.service_receipts,(unsigned long long)s.service_until,(unsigned long long)s.root_boot,s.source_epoch,(unsigned long long)s.follower_utc, r2_json_bool(s.follower_clock_valid),s.serving?"GPS":s.follower&&s.follower_clock_valid?"BLE":"NONE",(unsigned long long)s.close_deadline,(unsigned long long)s.closed_at, r2_json_bool(s.configured),r2_diag_state(),stack_unused(false),stack_unused(true),isr_stack_unused(),r2_service_stack_unused(),r2_radio_service_stack_unused(),s.precision.pt_cycles,s.precision.pt_wall_max_us,s.precision.pt_capture_age_max_us,s.supervision.state,(unsigned long long)s.supervision.submitted,(unsigned long long)s.supervision.started,s.supervision.queue_max_us,s.supervision.late_queues,s.supervision.fault_site,(unsigned long long)s.supervision.fault_at,(unsigned long long)s.supervision.fault_submitted,(unsigned long long)s.supervision.fault_started,s.supervision.fault_state,s.supervision.stage,(unsigned long long)s.supervision.stage_at,s.supervision.fault_stage,(unsigned long long)s.supervision.fault_stage_at,s.supervision.owner_max_us,s.supervision.stage_max_us[0],s.supervision.stage_max_us[1],s.supervision.stage_max_us[2],s.supervision.stage_max_us[3],s.supervision.stage_max_us[4],s.supervision.stage_max_us[5],s.supervision.stage_max_us[6],s.membership_mask,s.standby_authorized,s.takeover_pending,(unsigned long long)s.root_health_at,(unsigned long long)s.takeover_started,(unsigned long long)s.takeover_not_before,(unsigned long long)s.relay.recovery_until);
    if(n<0||n>=(int)sizeof(json)||reply_sequence==UINT32_MAX)return;
    send_reply(r,arrival);
    return;
  }
#endif
  struct r2_platform p; struct r2_io io;struct r2_ui_status u;r2_ui_snapshot(&u);uint32_t service_profile[5]={0};
#if !defined(R2_BOUNDARY_FIELD) || defined(R2_SWITCHABLE_FIELD)
#ifdef R2_NATIVE_BLE
  r2_service_profile_status(service_profile);
#endif
#endif
  r2_platform_snapshot(&p); r2_console_snapshot(&io);
  const char *rf="OFF";
#ifdef R2_NATIVE_BLE
  struct r2_service_status net_status;r2_service_snapshot(&net_status);
  if(net_status.active||(net_status.closing&&!net_status.closed))rf=net_status.normal?"BLE_NORMAL":"BLE_BENCH";
#endif
  const char *profile_fields =
#ifdef R2_DC_PROFILE
    "{\"image_profile\":\"DC\",\"profile_toggleable\":false,\"relay_hops\":0,\"ble_enabled\":false,\"dc_source_active\":";
  const char *dc_active = r2_dc_active() ? "true," : "false,";
#elif defined(R2_PC_PROFILE)
    "{\"image_profile\":\"PC\",\"profile_toggleable\":false,\"awake_only\":true,\"relay_transmit\":false,";
  const char *dc_active = "";
#else
    "{";
  const char *dc_active = "";
#endif
  const char *options =
#ifdef R2_CONTROLLER_DIAGNOSTICS
    "\"controller_diagnostics\":true,"
#endif
#if defined(R2_LORA_BOOT_TX) && R2_LORA_BOOT_TX
    "\"lora_boot_tx\":true,"
#endif
#if defined(R2_USB_AWAKE_CONTROL) && R2_USB_AWAKE_CONTROL
    "\"usb_awake_control\":true,"
#endif
    "";
  int n=r2_console_snprintf(json,sizeof(json),status_reply,
    "%s%s\"version\":\"%s\",\"source\":\"%s\",\"commit\":\"%s\",\"dirty\":%d,%s"
    "\"silicon\":\"%s\",\"unit\":\"%s\",\"boot\":\"%016llx\",\"battery\":%d,"
    "\"uptime_ms\":%llu,\"heartbeat\":%u,\"result\":%d,\"identity_rc\":%d,\"pins_rc\":%d,"
    "\"platform_ready\":%s,\"boot_timeout\":%s,\"clock\":[%d,%d,%d,%d,%llu,%llu],"
    "\"bt\":[%d,%d,%s,%llu,%llu],\"usb_rc\":%d,\"dtr\":%s,"
    "\"maintenance\":[%u,%d,%llu],\"close\":[%d,%s,%llu],"
    "\"ui\":[%u,%u,%u,%u,%u,%d,%u,%s,%s,%s,%u],\"ui_input\":[%llu,%u,%u,%s,%s,%s,%s],\"ui_logic\":[%u,%u],\"ui_close_result\":%d,\"display_time\":[%s,%s,%lld],\"chip_temperature_qc\":%d,\"chip_temperature_valid\":%s,"
    "\"ui_saver\":[%s,%u,%u],\"ui_saver_drawn\":[%s,%u],\"ui_lamps\":[%u,%u,%u,%u,%u,%u,%u,%u],\"profile\":[%u,%u,%u,%u,%u],"
    "\"ui_holds_since_s\":[%u,%u],\"ui_active_since_s\":%u,",
    profile_fields,dc_active,R2_VERSION,R2_SOURCE_SHA,R2_CHILD_COMMIT,R2_SOURCE_DIRTY,options,
    identity.silicon,identity.unit,(unsigned long long)identity.boot,identity.battery,
    (unsigned long long)k_uptime_get(),(unsigned)heartbeat,result,identity.result,r2_board_safe(),
 r2_json_bool(platform_ready), r2_json_bool(boot_timeout),
    p.clock_request,p.clock_result,p.clock_release,p.clock_status,(unsigned long long)p.clock_start,(unsigned long long)p.clock_end,
    p.bt_submit,p.bt_result, r2_json_bool(p.bt_done),(unsigned long long)p.bt_start,(unsigned long long)p.bt_end,
    io.usb_rc, r2_json_bool(io.dtr),(unsigned)maintenance.phase,maintenance.error,(unsigned long long)maintenance.deadline,
    p.close_result, r2_json_bool(p.close_done),(unsigned long long)p.close_end,
    u.frames,u.missed,u.buttons,u.max_frame_ms,u.last_frame_ms,u.error,u.page, r2_json_bool(u.ready), r2_json_bool(u.stopped), r2_json_bool(u.analog),u.drawn_page,(unsigned long long)u.drawn_model_ms,u.drawn_role,u.poll_max_ms, r2_json_bool(u.drawn_scope), r2_json_bool(u.drawn_ble), r2_json_bool(u.drawn_pps), r2_json_bool(u.drawn_map),u.logic_age_ms,u.logic_flags,r2_ui_close_result(), r2_json_bool(u.drawn_time), r2_json_bool(u.drawn_coarse),(long long)u.drawn_utc_us,u.temperature_qc, r2_json_bool((u.temperature_valid&&u.ready&&k_uptime_get()-u.last_frame_ms<2500)),
 r2_json_bool(u.screensaver),u.screensaver_position,u.brightness_percent, r2_json_bool(u.drawn_screensaver),u.drawn_screensaver_position,u.drawn_lamps[0],u.drawn_lamps[1],u.drawn_lamps[2],u.drawn_lamps[3],u.drawn_lamps[4],u.drawn_lamps[5],u.drawn_lamps[6],u.drawn_lamps[7],service_profile[0],service_profile[1],service_profile[2],service_profile[3],service_profile[4],
    u.holds.pps_since,u.holds.hot_since,u.holds.active_since);
  if(n<0 || (size_t)n>=sizeof(json)) return;
#define SJ(kind,key,member) R2_JSON_FIELD(kind,key,0,struct r2_shadow_session_view,member)
  static const struct r2_json_field shadow_fields[]={
    SJ(R2_J_U8,R2_KEY(state),state),SJ(R2_J_BOOL,R2_KEY(active),active),SJ(R2_J_U64,R2_KEY(elapsed_ms),elapsed_ms),
    SJ(R2_J_U32,R2_KEY(session),session),SJ(R2_J_U32,R2_KEY(samples),samples),SJ(R2_J_U32,R2_KEY(skipped),skipped),
    SJ(R2_J_U32,R2_KEY(missing),missing),SJ(R2_J_BOOL,R2_KEY(valid),valid),SJ(R2_J_I64,R2_KEY(mean_tenth_ns),mean_tenth_ns),
    SJ(R2_J_U32,R2_KEY(rms_ns),rms_ns),SJ(R2_J_U32,R2_KEY(p95_ns),p95_ns),SJ(R2_J_U32,R2_KEY(p99_ns),p99_ns),
    SJ(R2_J_U32,R2_KEY(max_ns),max_ns),SJ(R2_J_BOOL,R2_KEY(approximate),approximate),
    R2_JSON_ARRAY(R2_J_U32_ARRAY,5,R2_KEY(startup),0,struct r2_shadow_session_view,warmup)};
#undef SJ
  const void *shadow_bases[]={&u.shadow};
  struct r2_json writer={.out=json,.capacity=sizeof json,.used=(size_t)n};
  r2_json_text(&writer,"\"shadow_ui\":{");
  r2_json_fields(&writer,shadow_fields,sizeof shadow_fields/sizeof shadow_fields[0],shadow_bases,1);
  r2_json_packed(&writer,status_io,"},\"io\":[%u,%u,%u,%u,%u,%u,%u,%u,%u],\"rejected\":%u,\"last_request\":%u,\"trace_lost\":%u,\"trace_count\":%u,\"trace_page\":%u,"
    "\"rf\":\"%s\",\"time_service\":\"GNSS_CLOCK_V1\",\"precision\":\"UNKNOWN\",\"trace\":[",
    io.rx_bytes,io.tx_bytes,io.rx_overflow,io.command_drops,io.tx_drops,io.tx_expired,io.fifo_errors,io.usb_events,io.dtr_changes,
    (unsigned)rejected,(unsigned)last_request,trace_lost,trace_count,r->trace_page,rf);
  n=r2_json_result(&writer);
  if(n<0 || (size_t)n>=sizeof(json)) return;
  size_t used=(size_t)n;
  /* Eight records per page, including at maximum integer widths. */
  if(r->op==R2_TRACE) {
    unsigned first=r->trace_page*8;
    for(unsigned i=first;i<trace_count && i<first+8;i++) {
      n=snprintf(json+used,sizeof(json)-used,"%s[%llu,%u,%d]",i==first?"":",",
        (unsigned long long)trace[i].ms,trace[i].kind,trace[i].result);
      if(n<0 || (size_t)n>=sizeof(json)-used) { event(9,-EMSGSIZE); return; }
      used+=(size_t)n;
    }
  }
  if(used+3>sizeof(json)) return;
  memcpy(json+used,"]}",3);
#if defined(R2_TZ_WIRE) && defined(R2_NATIVE_BLE)
  struct r2_tz tz=u.drawn_tz;
  int64_t local=0;
  bool local_valid=u.drawn_time&&(u.drawn_tz_flags&R2_UI_TZ_LOCAL_VALID)&&r2_tz_local_us(u.drawn_tz,u.drawn_utc_us,&local);
  int extra=r2_console_snprintf(json+used+1,sizeof(json)-used-1,
    zone,",\"tz\":{\"id\":%u,\"offset_min\":%d,\"local_valid\":%s,\"local_us\":%lld,\"display_flags\":%u,\"live\":[%u,%d]}}",
    tz.id,tz.offset_min, r2_json_bool(local_valid),(long long)local,u.drawn_tz_flags,net_status.tz.id,net_status.tz.offset_min);
  if(extra<0 || (size_t)extra>=sizeof(json)-used-1)return;
#ifdef R2_TZ_AUTO
  struct r2_tz_local_status tz_local;
  r2_time_tz_status(&tz_local,(uint64_t)k_uptime_get()*1000);
  size_t tz_end=used+1+(size_t)extra;
  int detail=r2_console_snprintf(json+tz_end-2,sizeof(json)-tz_end+2,local_zone,
    ",\"mode\":%u,\"selected\":%u,\"position_age_us\":%llu,\"confirmed_age_us\":%llu,"
    "\"hold\":%s,\"reason_scope\":\"LOCAL_GNSS\",\"reason\":\"%s\",\"database\":\"%s\",\"database_until_utc\":1956528000}}",
    tz_local.mode,tz_local.selected,(unsigned long long)tz_local.position_age_us,
    (unsigned long long)tz_local.confirmed_age_us, r2_json_bool(tz_local.hold),
    r2_tz_reason_name(tz_local.reason),r2_tz_db_version());
  if(detail<0||(size_t)detail>=sizeof(json)-tz_end+2)return;
#endif
#endif
  if(reply_sequence==UINT32_MAX) return;
  send_reply(r,arrival);
}
#ifdef R2_HT1
static void gnss_sample_reply(const struct r2_request *r,uint64_t arrival)
{
  bool available=platform_ready&&maintenance.phase==R2_IDLE&&r2_switch_rc_active();
  uint32_t received=0;
  const char *line=available?r2_gnss_sample((unsigned)r->nonce,&received):NULL;
  int n=r2_console_snprintf(json,sizeof json,gnss_sample,"{\"source\":\"%s\",\"boot\":\"%016llx\",\"result\":%d,\"rx_ms\":%u,\"nmea\":\"%s\"}",
     R2_SOURCE_SHA,(unsigned long long)identity.boot,available?0:-EACCES,received,line?line:"");
  if(n<0||(size_t)n>=sizeof json||reply_sequence==UINT32_MAX)return;
  send_reply(r,arrival);
}
#endif
static void __attribute__((noinline)) reply(const struct r2_request *r,uint64_t arrival,int result)
{
#ifdef R2_HT1
  if(r->op==R2_GNSS_SAMPLE){gnss_sample_reply(r,arrival);return;}
#endif
#ifdef R2_LORA
  if(r->op==R2_LORA_CONTROL||r->op==R2_LORA_RTT||r->op==R2_LORA_DIAGNOSTICS||r->op==R2_LORA_UTC){lora_reply(r,arrival,result);return;}
#endif
#ifdef R2_NATIVE_BLE
  if(r->op==R2_GM){gm_reply(r,arrival);return;}
  if(r->op==R2_SHADOW){shadow_reply(r,arrival,result);return;}
#endif
  if(r->op==R2_CLOCK){clock_reply(r,arrival);return;}
  reply_body(r,arrival,result);
}

#ifdef R2_NATIVE_BLE
static void hot_report(const struct r2_service_status *s,const struct r2_clock *clock,uint64_t now)
{
  static uint64_t next,changed_after;
  static uint32_t previous;
  if(s->profile_rc||s->profile_pending||s->closing||!s->active||maintenance.phase!=R2_IDLE)return;
  uint32_t signature=s->hot_refusal|(s->source_eligible<<16)|(s->hot_ready<<17)|
    (clock->view.fix_active<<18)|(s->serving<<19);
  if(now<next&&(signature==previous||now<changed_after))return;
  struct r2_io io;r2_console_snapshot(&io);
  if(!io.dtr){next=now+1000;return;}
  struct r2_pps_precision_view pps;r2_time_precision_snapshot(&pps);
  bool pulse=pps.epoch&&pps.age_us>=0&&pps.age_us<R2_PPS_FRESH_US;
  char note[384];
  int n=snprintf(note,sizeof note,"#R2_HOT unit=%s boot=%016llx scope=%016llx role=%s gps_fix=%u pps_live=%u source=%u dwell_ms=%u members=%u root=%u coordinator=%u hot=%u blockers=0x%x hello_width_us=%u hello_refusals=%u note_drops=%u\n",
    identity.unit,(unsigned long long)identity.boot,(unsigned long long)s->profile_incarnation,
    s->serving?"GM":s->hot_ready?"HOT":"FOLLOW",clock->view.fix_active,pulse,s->source_eligible,
    s->admission_ms,s->membership_mask,s->root,s->coordinator,s->hot_ready,s->hot_refusal,
    s->hello_width_us,s->hello_map_refusals,io.note_drops);
  if(n>0&&(size_t)n<sizeof note&&!r2_console_note(note,(size_t)n,now+150)){
    next=now+60000;changed_after=now+5000;previous=signature;
  }else next=now+1000;
}
#endif
#if defined(R2_LORA) && !defined(R2_GM7_NATIVE)
/* Descriptive sender identity only; never timing selection or authority. */
static void lora_ui_view(struct r2_ui_model *m){
 uint64_t emitter;char received[25];r2_lora_view_named(&m->lora,&emitter,received);
 uint64_t now=m->lora.sampled_us/1000;if(now<m->sampled_ms)now=m->sampled_ms;
 if(r2_ui_lora_primary(m,now)){
  m->upstream_is_lora=true;
  if(emitter)r2_ui_identity_name(m->upstream_name,emitter,received);
  else snprintf(m->upstream_name,sizeof m->upstream_name,"--");
 }
}
#endif
#ifdef CONFIG_BOARD_HT1
#include "ht1_sync_led.h"
static void __attribute__((noinline)) sync_led(const struct r2_service_status *s,bool active){
 static uint64_t poll_at,pulse_end,root,boot;
 static bool via_ble,steady;
 static uint32_t epoch,source_epoch;
 static uint64_t incarnation;
 if(!(ht1_runtime()&HT1_RUNTIME_SYNC)){poll_at=pulse_end=0;return;}
 uint64_t now=r2_time_now_us();
 if(!active||s->error||s->closing){r2_capture_pps_led(false,false);poll_at=pulse_end=0;return;}
 if(!poll_at)r2_capture_pps_led(false,false);
 if(now<poll_at)return;
 poll_at=now+5000;
 struct r2_capture at;
 struct r2_rf_clock_sample sample={0};
 if(!r2_capture_now_at(&at,&now)){r2_capture_pps_led(false,false);pulse_end=0;return;}
 /* Never substitute an own-GM projection for a received BLE clock. */
 if(s->profile_rc||s->follower){
  if(!r2_service_rf_clock_try(&sample,at,now,NULL,NULL))return;
 }
 /* Do not disarm TIMER2 on a missed sample or a short lease gap. A
  * known change of clock or capture domain invalidates the pending edge. */
 bool ble=ht1_led_live(&sample,now);
 if(steady&&pulse_end>now&&at.epoch==epoch&&s->profile_incarnation==incarnation&&
    (s->profile_rc||s->follower)&&(!s->root_boot||s->root_boot==boot)&&
    (!s->source_epoch||s->source_epoch==source_epoch)&&
    (!sample.root||sample.root==root)&&(!sample.boot||sample.boot==boot)&&
    (!sample.source_epoch||sample.source_epoch==source_epoch))return;
 if(!ble)r2_lora_rf_clock(&sample,at,now);
 if(!steady&&pulse_end>now&&via_ble==ble&&root==sample.root&&boot==sample.boot&&ht1_led_live(&sample,now))return;
 via_ble=ble;root=sample.root;boot=sample.boot;
 steady=ble&&sample.rate_valid&&!sample.provisional&&s->precision.rms_valid&&
        s->precision.rms_ns<200&&s->precision.authorized&&s->precision.map_valid;
 epoch=at.epoch;source_epoch=sample.source_epoch;incarnation=s->profile_incarnation;
 uint32_t delay=ht1_led_project(&sample,now,steady?R2_UI_SAVER_OUTAGE_MS*1000u:0);
 ht1_led_schedule(at,delay);
 pulse_end=delay?now+delay+125000:0;
}
#endif

#ifdef R2_GM7_NATIVE
/* Mandatory presentation logic reuses the timing loop's owned snapshots.
 * No names, peer scans, calendar, RF comparison or renderer admission here. */
static void __attribute__((noinline)) gm7_ui_logic(uint64_t now,bool platform_ready,bool bt_ready,
 const struct r2_service_status *service,struct r2_clock *local){
 /* This main-local scratch has already been consumed by timing owners. */
 r2_clock_advance(local,r2_time_now_us());
 struct r2_ui_model m={.sampled_ms=now,.platform_ready=platform_ready,.bt_ready=bt_ready,
  .reset_kind=r2_watchdog_reset_kind(),.clock=local->view};
#ifdef R2_HT1
 m.gnss_dimension=local->gsa_dimension;
#endif
#if defined(R2_HT1) && defined(R2_TZ_AUTO)
 m.map_position=local->position;
#endif
#ifdef R2_COMMON_IMAGE
 /* The console unit is a USB locator. The face uses the provisioned name.
  * The compact label has five ASCII cells. Never split a UTF-8 sequence. */
 for(unsigned i=0;i<sizeof m.unit-1 && r2_runtime.name[i];i++){
  unsigned char ch=r2_runtime.name[i];
  if(ch>=127 || ch=='>')break;
  m.unit[i]=ch;
 }
 if(!m.unit[0])
#endif
  memcpy(m.unit,identity.unit,sizeof m.unit);
 r2_time_ui_guard(&m.clock,&m.queue_drops);
 r2_time_precision_snapshot(&m.pps_precision);
 r2_service_ui_logic(&m,service);
 if(m.role==R2_UI_GM){
  int64_t utc;bool valid=m.gm_source_fresh&&r2_time_source_utc_now(m.clock.source_epoch,&utc);
  m.clock.valid=m.coarse_valid=valid;
  if(valid){m.clock.utc_us=utc;m.coarse_utc_us=(uint64_t)utc;m.coarse_at_us=(uint64_t)r2_time_now_us();}
 }
 uint64_t emitter=0;
#ifdef R2_LORA
 /* The owner projects its actual clock and original deadlines. Label lookup
  * is optional; copying an authenticated cached name grants no time. */
 r2_lora_view_named(&m.lora,&emitter,m.upstream_name);
 if(r2_ui_lora_primary(&m,m.lora.sampled_us/1000))m.upstream_is_lora=true;
 else m.upstream_name[0]=0;
#endif
 struct r2_ui_label_ids labels;r2_service_ui_label_ids(&labels,service);
#ifdef R2_LORA
 if(m.upstream_is_lora)labels.upstream=emitter;
#endif
 m.sampled_ms=k_uptime_get();r2_ui_publish_owned(&m,emitter,&labels);
}
#endif

int main(void)
{
  k_thread_priority_set(k_current_get(),7);
#ifdef R2_COMMON_IMAGE
  r2_identify(&identity);
  struct ps_store store;
  enum ps_state state = r2_mesh_load(&identity,&store);
  if (state != PS_ACTIVE) r2_setup(&identity,&store,state);
  const struct r2_enrollment *config = r2_runtime_config();
  r2_time_init();
#else
#ifdef R2_NATIVE_BLE
  const struct r2_enrollment *config = &r2_enrollment;
#endif
  r2_time_init();
  r2_identify(&identity);
#endif
  r2_health_init(identity.boot); event(1,identity.result);
#ifdef R2_PC_PROFILE
  r2_pc_init();r2_shadow_enable(true);
#endif
#ifdef R2_USB_SOF_PROBE
  r2_usb_sof_init(&identity);
#endif
#ifdef R2_USB_SOURCE_STREAM
  r2_usb_source_init(&identity);
#endif
#ifdef R2_DC_PROFILE
  r2_dc_init(&identity);
  r2_shadow_serving(true); /* No mesh witness collection in DC. */
#endif
  int watchdog_rc=r2_watchdog_boot(&identity);
  if(watchdog_rc)identity.result=watchdog_rc;
#ifdef R2_NATIVE_BLE
  event(11,r2_diag_init(&identity));
  int enrollment_rc=r2_service_configure(&identity,config);
#ifdef R2_COMMON_IMAGE
  if (enrollment_rc) r2_setup(&identity,NULL,PS_QUARANTINE);
#endif
  event(10,enrollment_rc);
#ifdef R2_LORA
  uint64_t lora_factory=0,lora_transmitter=(uint64_t)R2_LORA_TRANSMITTER_FACTORY;
  (void)r2_factory_parse(identity.silicon,&lora_factory);
#ifdef R2_COMMON_IMAGE
  lora_transmitter=ps_transmitter(&r2_runtime,lora_factory,identity.boot,config->group.id);
#endif
#endif
#ifdef R2_TIMING_CHECKPOINT
  if(!identity.result&&!R2_SOURCE_DIRTY)r2_timing_checkpoint_init(identity.boot);
#endif
#ifdef R2_LORA
  /* Diagnostic scan scratch becomes the LoRa fault observer only after the
   * startup scan completes; the two owners must never overlap. */
  r2_lora_init(enrollment_rc?0:lora_factory,identity.boot,lora_transmitter,&config->group);
#endif
#endif
  r2_platform_start();
  struct r2_platform p; r2_platform_snapshot(&p); event(2,p.clock_result);
  r2_console_start();
  uint64_t boot_deadline=k_uptime_get()+R2_BOOT_MS;
  bool recorded_bt=false, recorded_close=false,source_started=false,close_started=false;
#ifdef R2_NATIVE_BLE
  bool diagnostic_close_started=false,normal_started=false,poweroff_requested=false;int diagnostic_close_error=0;
#ifdef R2_GM7_NATIVE
  bool normal_start_failed=false;
#endif
#endif
 #ifndef R2_GM7_NATIVE
  uint64_t ui_due=0;
 #endif
  for(;;) {
    uint64_t now=k_uptime_get(); if(heartbeat<UINT32_MAX) ++heartbeat;
    r2_health_beat();r2_watchdog_main_beat();
    r2_ui_input_tick(now);
    r2_time_service();
#ifdef R2_DC_PROFILE
    r2_dc_poll(platform_ready&&maintenance.phase==R2_IDLE&&!r2_ui_poweroff_requested());
    if(r2_ui_poweroff_requested()){
      platform_ready=false;r2_ui_stop();
      if(!r2_ui_close_result()){
        r2_time_stop();
        if(!r2_time_close_result()){
          if(!p.close_done)(void)r2_platform_close();
          else if(!p.close_result)(void)r2_board_poweroff();
        }
      }
    }
#endif
#ifdef R2_NATIVE_BLE
    struct r2_clock local_clock;r2_time_copy(&local_clock);r2_service_clock(&local_clock);
    struct r2_service_status service;r2_service_snapshot(&service);
#ifdef CONFIG_BOARD_HT1
    bool led_active=platform_ready&&normal_started&&maintenance.phase==R2_IDLE&&
             !poweroff_requested&&!r2_ui_poweroff_requested()&&!service.profile_pending;
    ht1_set_gm(!service.profile_rc,led_active&&service.serving&&!service.follower&&
               !service.error&&!service.closing);
    sync_led(&service,led_active);
#endif
    r2_timing_sample(&service,now);
    if(maintenance.phase==R2_IDLE&&!poweroff_requested&&!r2_ui_poweroff_requested())
      r2_ble_causal_poll(identity.boot,now);
#ifdef R2_CONTROLLER_DIAGNOSTICS
    /* Ordinary images retain the journal and explicit queries without the
     * unsolicited formatter/USB stream. Watchdog observation stays independent. */
    r2_timing_console(identity.boot,now);
    r2_controller_diag_console(identity.boot,now);
#endif
#ifdef R2_RC_PROFILE
    r2_watchdog_observe(&service,
#ifdef R2_PC_PROFILE
      false /* Intentional HOLD is not a failed parent; core WDT stays active. */
#else
      maintenance.phase==R2_IDLE&&!poweroff_requested&&!r2_ui_poweroff_requested()
#ifdef R2_GM7_NATIVE
      &&r2_service_ble_rx_requested()
#endif
#endif
    );
#ifndef R2_PC_PROFILE
    /* A latched GNSS driver failure cannot recover in place. Ordinary
     * no-fix, VOID, PPS absence and source expiry never set this latch.
     * Keep RC, PC, maintenance and intentional poweroff outside this policy. */
    if(normal_started&&service.normal&&!service.profile_rc&&!service.profile_pending&&
       maintenance.phase==R2_IDLE&&!poweroff_requested&&!r2_ui_poweroff_requested()
#ifdef R2_GM7_NATIVE
       &&r2_service_ble_rx_requested()
#endif
       ){
      int gnss_error=r2_gnss_input_error();
      if(gnss_error)r2_watchdog_restart_result(gnss_error);
    }
#endif
    unsigned watchdog_retry=r2_watchdog_take_restart();
    if(watchdog_retry){
      r2_diag_watchdog(watchdog_retry,-ETIMEDOUT);
      int restart_rc=maintenance.phase==R2_IDLE&&!poweroff_requested&&!r2_ui_poweroff_requested()?r2_service_restart(k_uptime_get()):-ECANCELED;
      r2_watchdog_restart_result(restart_rc);
    }
#endif
#ifdef R2_LORA
    if(r2_lora_source_needed()){
      const char *advertised=service.name[0]&&strncmp(service.name,"Clock-",6)?service.name:identity.unit;
      r2_lora_name_publish(advertised);
#ifdef R2_TZ_WIRE
      r2_lora_tz_publish(service.tz,service.tz_until_us,
        service.root<4?service.identities[service.root]:0,service.root_boot,service.source_epoch);
#endif
    }
    bool ble_preferred=service.follower_clock_valid;
    if(service.profile_rc){
      uint64_t now_us=k_ticks_to_us_floor64(k_uptime_ticks());
      ble_preferred=service.active&&!service.closing&&!service.error&&
        (now_us<service.rc_display_hold_until||
         (!service.rc_deep_display&&ble_preferred&&now_us<service.service_until));
    }
    /* A BLE-only drain/restart in RC must leave the independent receiver
     * running. Actual role changes and maintenance still fence LoRa. */
    bool lora_profile_ready=!service.profile_pending||(service.profile_rc&&service.profile_target_rc);
    r2_lora_control(service.profile_rc,platform_ready&&normal_started&&maintenance.phase==R2_IDLE&&!poweroff_requested&&!r2_ui_poweroff_requested()&&lora_profile_ready,
      ble_preferred?RC8_SELECT_BLE:service.serving&&service.source_eligible?RC8_SELECT_LOCAL_GM:RC8_SELECT_NONE);
    r2_lora_shadow_publish();
    unsigned lora_action=r2_ui_take_lora_toggle();
    if(lora_action){
      int result=maintenance.phase==R2_IDLE&&platform_ready&&!service.profile_pending?0:-EACCES;
#ifdef R2_LORA_DUAL_PROFILE
      if(!result&&lora_action>=8)result=r2_lora_select_profile(lora_action);
      else
#endif
      if(!result)result=r2_lora_mode_request(lora_action==3);
      r2_ui_menu_result(R2_MENU_LORA,result);
    }
#endif
    r2_shadow_serving(service.serving);
    hot_report(&service,&local_clock,now);
#if !defined(R2_BOUNDARY_FIELD) || defined(R2_SWITCHABLE_FIELD)
#ifdef CONFIG_BOARD_HT1
    /* Only a completed menu switch changes the user's boot preference.
     * Host maintenance, retries and automatic election remain temporary. */
    static unsigned char requested_mode;
    if(requested_mode&&!service.profile_pending){
     if(!service.error&&requested_mode==1u+service.profile_rc)ht1_save_setting(HT1_ROLE,requested_mode);
     requested_mode=0;
    }
#endif
    if(r2_ui_take_profile_toggle()){
#ifdef R2_LORA
     r2_lora_stop();
#endif
     int profile_rc=maintenance.phase==R2_IDLE&&platform_ready?r2_service_profile(2,now):-EACCES;
#ifdef CONFIG_BOARD_HT1
     if(!profile_rc)requested_mode=service.profile_rc?1:2;
#endif
     r2_ui_menu_result(R2_MENU_MODE,profile_rc);if(!profile_rc)r2_ui_profile_flash(!service.profile_rc);
    }
#endif
#ifdef R2_GM7_NATIVE
    if(r2_ui_take_ble_toggle()){
     int result=maintenance.phase==R2_IDLE&&platform_ready?r2_service_ble_rx(!r2_service_ble_rx_requested(),now):-EACCES;
#ifdef CONFIG_BOARD_HT1
     if(!result)ht1_save_setting(HT1_BLE_OFF,!r2_service_ble_rx_requested());
#endif
     r2_ui_menu_result(R2_MENU_BLE,result);
    }
    unsigned hop_action=r2_ui_take_ble_hop();
    if(hop_action){
     int result=maintenance.phase==R2_IDLE&&platform_ready?r2_service_ble_hop(hop_action-1,now):-EACCES;
#ifdef CONFIG_BOARD_HT1
     if(!result)ht1_save_setting(HT1_HOP,hop_action-1);
#endif
     r2_ui_menu_result(R2_MENU_HOP_RESULT,result);
    }
#endif
#if !defined(R2_BOUNDARY_FIELD) || defined(R2_SWITCHABLE_FIELD)
    /* A boundary profile's GPS is an independent physical witness. Even a
     * coarse acquisition hint from the followed clock would couple it back. */
    uint64_t aid_utc=0,aid_sample=0;
    bool aid_valid=maintenance.phase==R2_IDLE&&!poweroff_requested&&!r2_ui_poweroff_requested()&&!service.profile_rc&&!service.profile_pending&&!r2_ui_shadow_requested()&&
      r2_peer_aid(&service,(uint64_t)r2_time_now_us(),&aid_utc,&aid_sample);
    r2_gnss_aid(aid_utc,aid_sample,aid_valid,local_clock.view.fix_active);
#endif
    if((service.closing&&!service.profile_pending)||poweroff_requested||r2_ui_poweroff_requested()||maintenance.phase!=R2_IDLE)r2_diag_quiesce();
#ifdef R2_LORA
    r2_lora_watchdog_poll();
#if defined(R2_LORA_PASSIVE_FAST)||defined(R2_LORA_PASSIVE_SLOW)
    r2_lora_console_poll(identity.boot,now);
#endif
#endif
    r2_diag_sample(&service,&local_clock.view);
#ifdef R2_RC_PROFILE
    uint32_t uc_trace[3];if(r2_uc_trace(uc_trace))r2_diag_uc_trace(uc_trace);
#endif
    r2_diag_poll();
    if(r2_ui_poweroff_requested()&&!poweroff_requested){poweroff_requested=true;r2_service_stop();r2_ui_stop();}
    if(poweroff_requested&&service.closed&&r2_diag_shutdown_ready()
#ifdef R2_LORA
       &&!r2_lora_close_result()
#endif
       &&!r2_ui_close_result()&&!r2_time_close_result()){
      struct r2_platform off;r2_platform_snapshot(&off);
      if(off.close_done&&!off.close_result)(void)r2_board_poweroff();
    }
    /* A contained normal-service fault fences radio/time authority, but is
     * not an operator request to turn off the clock UI and console. Preserve
     * the failed service and journal; do not blindly restart controller state. */
    bool terminal_close=!service.normal||poweroff_requested||maintenance.phase!=R2_IDLE;
    if(service.normal&&service.closing&&service.closed&&!terminal_close&&!service.profile_pending)
      r2_diag_finish(service.error);
    if(terminal_close&&(service.closing||poweroff_requested)&&service.closed&&!diagnostic_close_started&&!r2_diag_busy()
#ifdef R2_LORA
       &&!r2_lora_close_result()
#endif
       ){
      r2_ui_stop();
      if(!r2_ui_close_result()){
        r2_time_stop();
        if(!r2_time_close_result()){diagnostic_close_started=true;diagnostic_close_error=r2_platform_close();}
      }
    }
    if(terminal_close&&service.closing&&service.close_deadline&&(uint64_t)k_uptime_get()*1000>=service.close_deadline){
      struct r2_platform closing;r2_platform_snapshot(&closing);
      if(!closing.close_done||closing.close_result||closing.close_end*1000>=service.close_deadline||r2_ui_close_result()||r2_time_close_result())diagnostic_close_error=-ETIMEDOUT;
    }
    if(diagnostic_close_started)r2_diag_finish(diagnostic_close_error?diagnostic_close_error:service.error);
#endif
    r2_platform_snapshot(&p);
    if(p.bt_done && !recorded_bt) { event(3,p.bt_result); recorded_bt=true; }
    if(!startup_decided) {
      if(now>=boot_deadline) { boot_timeout=true; startup_decided=true; event(4,-ETIMEDOUT); }
      else if(p.bt_done && p.bt_submit!=-EAGAIN) {
        startup_decided=true;
        platform_ready=!identity.result && !r2_board_safe() && p.clock_done && !p.clock_result &&
          p.clock_release>=0 &&
#ifdef R2_DC_PROFILE
          !R2_SOURCE_DIRTY;
#else
          !p.bt_result && !p.bt_submit && p.bt_end<boot_deadline && !R2_SOURCE_DIRTY;
#endif
        event(4,platform_ready?0:-EIO);
      }
    }
    if(platform_ready&&!source_started){source_started=true;r2_time_start();r2_ui_start();}
#ifdef R2_NATIVE_BLE
#ifdef R2_GM7_NATIVE
    if(platform_ready&&source_started&&!normal_started&&!normal_start_failed&&!r2_switch_rc_active()){
      /* time_start requests capture asynchronously. Do not arm diagnostics or
       * consume the one normal start before the real HF domain is published.
       * Keep the original boot deadline; failed/cancelled boot cannot revive. */
      uint64_t start_now=k_uptime_get();
      int rc=maintenance.phase!=R2_IDLE||poweroff_requested||r2_ui_poweroff_requested()?-ECANCELED:
        start_now>=boot_deadline?-ETIMEDOUT:r2_gm7_start_ready();
      if(rc!=-EAGAIN){
        bool armed=false;
        start_now=k_uptime_get();
        if(!rc&&start_now>=boot_deadline)rc=-ETIMEDOUT;
        if(!rc){
          rc=r2_diag_arm(start_now,0);event(13,rc);armed=!rc;
          if(!rc){start_now=k_uptime_get();rc=start_now>=boot_deadline?-ETIMEDOUT:r2_service_run(start_now);}
        }
        if(rc){normal_start_failed=true;r2_gm7_start_failed(rc);if(armed)r2_diag_cancel_arm(rc);}
        else normal_started=true;
        event(12,rc);
      }
    }
    else if(r2_switch_rc_active())
#endif
    if(platform_ready&&source_started&&!normal_started&&maintenance.phase==R2_IDLE){
      normal_started=true;int diagnostic_rc=r2_diag_arm(now,0);event(13,diagnostic_rc);
      int rc=r2_service_run(now);if(rc)r2_diag_cancel_arm(rc);
      event(12,rc);
    }
#endif
#ifdef R2_GM7_NATIVE
    /* Cheap source fencing/TZ learning is independent of optional projection.
     * Main remains sole profile/model producer; no new profile-owner races. */
    struct r2_ui_context ui_context={
      .incarnation=service.profile_incarnation,
      .root=service.root<4?service.identities[service.root]:0,
      .boot=service.root_boot,.source_epoch=service.serving?service.local_source_epoch:service.source_epoch,
      .train=service.precision.train,
      .flags=(service.profile_rc?R2_UI_CONTEXT_RC:0)|
        (service.profile_pending?R2_UI_CONTEXT_SWITCH:0)|
        (service.serving?R2_UI_CONTEXT_SERVING:0)|
        ((service.active&&!service.closing&&!service.error)?R2_UI_CONTEXT_LIVE:0)|
        ((!service.active||service.closing||service.error)?R2_UI_CONTEXT_BLE_FAULT:0)|
        ((maintenance.phase!=R2_IDLE||poweroff_requested||r2_ui_poweroff_requested())?R2_UI_CONTEXT_STOP:0)};
    r2_ui_context_update(&ui_context);
    r2_ui_source_hint(R2_UI_HINT_KNOWN|(service.serving?R2_UI_HINT_LOCAL:0)|
      ((!service.serving&&service.follower_clock_valid&&!service.error&&!service.closing)?R2_UI_HINT_BLE_VALID:0)|
      ((service.serving&&service.source_eligible&&
        r2_ui_local_source_current(local_clock.view.source_available,local_clock.view.valid,local_clock.view.fix_active,local_clock.view.pps_present)&&
        service.local_source_epoch==local_clock.view.source_epoch)?R2_UI_HINT_LOCAL_VALID:0));
#ifdef R2_TZ_WIRE
    if(now<=UINT64_MAX/1000&&now*1000<service.tz_until_us)
      r2_ui_learn_tz(service.tz,service.serving&&service.source_eligible?R2_UI_TZ_LOCAL:R2_UI_TZ_NETWORK);
#endif
    if(r2_ui_logic_due((uint64_t)k_uptime_get(),service.service_until,service.follower_clock_valid)){
#else
    if(now>=ui_due){
#endif
#ifdef R2_GM7_NATIVE
      gm7_ui_logic(now,platform_ready,p.bt_done&&!p.bt_result&&!p.bt_submit,&service,&local_clock);
#else
      struct r2_ui_model m={.sampled_ms=now,.platform_ready=platform_ready,.bt_ready=p.bt_done&&!p.bt_result&&!p.bt_submit,.reset_kind=r2_watchdog_reset_kind()};
      memcpy(m.unit,identity.unit,sizeof(m.unit));r2_time_snapshot(&m.clock,&m.queue_drops);
#ifdef R2_NATIVE_BLE
      r2_service_ui(&m);
      if(m.role==R2_UI_GM){
        int64_t utc;bool valid=m.gm_source_fresh&&r2_time_source_utc_now(m.clock.source_epoch,&utc);
        m.clock.valid=m.coarse_valid=valid;
        if(valid){m.clock.utc_us=utc;m.coarse_utc_us=(uint64_t)utc;m.coarse_at_us=(uint64_t)r2_time_now_us();}
      }
#endif
#ifdef R2_DC_PROFILE
      r2_dc_ui(&m);
#endif
#ifdef R2_LORA
      lora_ui_view(&m);
#endif
      m.sampled_ms=k_uptime_get();r2_ui_publish(&m);ui_due=m.sampled_ms+20;
#endif
    }
    if(maintenance.phase==R2_CLOSING&&!close_started){
      int rc=r2_ui_close_result();
#ifdef R2_NATIVE_BLE
      if(!rc)rc=r2_service_close_result();
#ifdef R2_LORA
      if(!rc)rc=r2_lora_close_result();
#endif
#endif
      if(rc!=-EAGAIN&&!diagnostic_busy()){close_started=true;if(!rc){r2_time_stop();rc=p.close_done?p.close_result:r2_platform_close();}
        if(rc){maintenance.phase=R2_FAULT;maintenance.error=rc;}}
    }
    r2_expire(&maintenance,now);
    /* A failed/expired update has withdrawn normal service. A live main loop
     * is not recovery: preserve the fault and let the independent WDT restore
     * the selected profile. Explicit poweroff remains a separate path. */
    if(maintenance.phase==R2_FAULT)r2_watchdog_restart_result(maintenance.error?maintenance.error:-EIO);
    if(maintenance.phase==R2_CLOSING && p.close_done && !recorded_close && r2_time_close_result()!=-EAGAIN) {
      int rc=r2_closed(&maintenance,now,p.close_result?p.close_result:r2_time_close_result()); event(7,rc); recorded_close=true;
    }
    struct r2_command command;
    if(r2_console_get(&command)) {
      /* RX can preempt this loop after its earlier time sample. Admission
       * must compare against time sampled after acquiring this command. */
      now=k_uptime_get();
      struct r2_request r;
      int rc=r2_parse(command.text,&r);
      if(rc || !r2_admit(&r,identity.silicon,R2_SOURCE_SHA,identity.boot,
                         command.arrival,now,&last_request)) {
        if(rejected<UINT32_MAX) ++rejected;
        event(5,rc?rc:-EACCES);
      } else {
        event(5,(int)r.op);
#ifdef R2_NATIVE_BLE
        r2_diag_command(r.id,r.op,0,command.arrival);
#endif
        if(r.op==R2_PREPARE) {
          rc=diagnostic_busy()?-EBUSY:r2_prepare(&maintenance,r.nonce,command.arrival,now,platform_ready);
          if(!rc) {
            platform_ready=false;r2_ui_stop();
#ifdef R2_DC_PROFILE
            r2_dc_poll(false);
#endif
#ifdef R2_NATIVE_BLE
            r2_diag_quiesce();
            r2_service_stop();
#ifdef R2_LORA
            r2_lora_stop();
#endif
#endif
            if(rc) { maintenance.phase=R2_FAULT; maintenance.error=rc; }
          }
          event(6,rc);
#ifdef R2_PC_PROFILE
        } else if(r.op==R2_PC_RUN){
          rc=maintenance.phase==R2_IDLE&&platform_ready?r2_pc_begin(r.trace_page,r.nonce):-EACCES;
        } else if(r.op==R2_PC_CYCLE){
          rc=maintenance.phase==R2_IDLE&&platform_ready?r2_pc_begin_cadence(r.seconds,r.nonce):-EACCES;
        } else if(r.op==R2_PC_ALIGN){
          rc=maintenance.phase==R2_IDLE&&platform_ready?r2_pc_begin_aligned(r.seconds,r.nonce):-EACCES;
#endif
#ifdef R2_NATIVE_BLE
#ifdef R2_LORA
        } else if(r.op==R2_LORA_CONTROL){
          if(r.seconds){rc=maintenance.phase==R2_IDLE&&platform_ready?0:-EACCES;if(!rc){
#ifdef R2_LORA_DUAL_PROFILE
            if(r.seconds==2)rc=r2_lora_restart();
#ifdef R2_T096_TIMING_TRIAL
            else if(r.seconds==3)rc=r2_lora_rx_gain_request((unsigned)r.nonce);
            else if(r.seconds==4)rc=r2_lora_rx_gain_request(R2_LORA_RX_BYPASS);
#endif
            else if(r.seconds>=8)rc=r2_lora_profile_request(r.seconds,(uint32_t)r.nonce);
            else
#endif
            r2_lora_request(r.nonce!=0);
          }}
        } else if(r.op==R2_LORA_UTC){
          if(r.nonce){rc=maintenance.phase==R2_IDLE&&platform_ready?0:-EACCES;
            if(!rc)rc=r2_lora_utc_request(r.nonce,r.seconds,r.trace_page!=0);}
        } else if(r.op==R2_LORA_RTT){
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
          rc=-ENOTSUP;
#else
          if(r.seconds){rc=maintenance.phase==R2_IDLE&&platform_ready?0:-EACCES;if(!rc)r2_lora_rtt_lab(r.nonce!=0);}
#endif
#endif
        } else if(r.op==R2_GM_YIELD) {
#ifdef R2_GM7_NATIVE
          uint32_t profile[5];r2_service_profile_status(profile);
          rc=maintenance.phase==R2_IDLE&&platform_ready&&!profile[0]&&!profile[1]
              ?r2_gm7_request_yield():-EACCES;
#else
          rc=-ENOTSUP;
#endif
        } else if(r.op==R2_WITNESS) {
          if(maintenance.phase!=R2_IDLE)rc=-EACCES;else r2_shadow_manual(r.nonce!=0);
        } else if(r.op==R2_PROFILE) {
#if defined(R2_BOUNDARY_FIELD) && !defined(R2_SWITCHABLE_FIELD)
          rc=-ENOTSUP;
#else
          uint32_t profile[5];r2_service_profile_status(profile);
#ifdef R2_LORA
          if(maintenance.phase==R2_IDLE&&platform_ready)r2_lora_stop();
#endif
          rc=maintenance.phase!=R2_IDLE||!platform_ready?-EACCES:r2_service_profile((unsigned)r.nonce,command.arrival);
          if(!rc)r2_ui_profile_flash(r.nonce==2?!profile[0]:r.nonce==1);
#endif
#ifdef R2_RC_PROFILE
        } else if(r.op==R2_RC_PARENT) {
          rc=maintenance.phase!=R2_IDLE||!platform_ready?-EACCES:
             r.seconds?0:r2_service_test_parent(r.nonce,command.arrival);
#endif
        } else if(r.op==R2_MARK) {
          rc=maintenance.phase==R2_IDLE?r2_diag_mark():-EACCES;
        } else if(r.op==R2_BLE) {
          rc=platform_ready&&maintenance.phase==R2_IDLE?0:-EACCES;
          if(!rc&&!r.nonce)r2_diag_quiesce();
          if(!rc&&r.nonce)rc=r2_service_preflight((uint32_t)r.nonce,command.arrival);
          if(!rc&&r.nonce)rc=r2_diag_arm(command.arrival,(uint32_t)r.nonce);
          if(!rc){rc=r2_service_start((uint32_t)r.nonce,command.arrival);if(rc)r2_diag_cancel_arm(rc);}
          r2_diag_command(r.id,r.op,rc,command.arrival);
        } else if(r.op==R2_NAME){
          rc=r2_service_name(r.name);
        } else if(r.op==R2_RELAY){
          rc=platform_ready&&maintenance.phase==R2_IDLE?r2_service_relay(r.nonce,r.seconds,command.arrival):-EACCES;
          r2_diag_command(r.id,r.op,rc,command.arrival);
#endif
#ifndef R2_NATIVE_BLE
        } else if(r.op==R2_GM_YIELD) {
          rc=-ENOTSUP;
#endif
#ifdef R2_DC_PROFILE
        } else if(r.op==R2_PROFILE||r.op==R2_BLE||r.op==R2_RELAY||r.op==R2_WITNESS||r.op==R2_NAME) {
          rc=-ENOTSUP;
#endif
        } else if(r.op==R2_MENU) {
#if defined(R2_DC_PROFILE) || defined(R2_PC_PROFILE)
          rc=-ENOTSUP;
#else
          rc=maintenance.phase==R2_IDLE&&platform_ready?0:-EACCES;
          if(!rc&&r.seconds)rc=r2_ui_press((unsigned)r.nonce);
#endif
        } else if(r.op==R2_UI) {
          if(r.trace_page<R2_UI_PAGES)rc=r2_ui_page(r.trace_page);
        } else if(r.op==R2_COMMIT) {
          rc=r2_commit(&maintenance,r.nonce,command.arrival,now);
          if(!rc) {
            /* Commit only after the independent owner reported public disable
             * completion, no clock reference, and within original READY expiry. */
#ifdef R2_NATIVE_BLE
            if(!r2_diag_maintenance_safe())rc=-EBUSY;
#endif
#ifdef R2_LORA
            if(!rc)rc=r2_lora_close_result();
#endif
            if(rc||!p.close_done || p.close_result || r2_ui_close_result() || r2_time_close_result() || p.clock_release<0 ||
               (uint64_t)k_uptime_get()>=maintenance.deadline) rc=-EACCES;
            else {
#ifdef R2_COMMON_IMAGE
              if(r.trace_page)rc=r2_watchdog_setup(maintenance.deadline);
              else
#endif
              rc=r2_watchdog_bootloader(maintenance.deadline);
              if(!rc)rc=r2_bootloader_request();
            }
            maintenance.phase=R2_FAULT; maintenance.error=rc;
          }
          event(8,rc);
        }
        reply(&r,command.arrival,rc);
      }
    }
    k_sleep(K_MSEC(1));
  }
}
