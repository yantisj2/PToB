#include "console_formats.h"
/* SPDX-License-Identifier: Apache-2.0
 * Out-of-band observer: no service locks, controller calls, flash or USB requests in
 * the watchdog thread. Main alone requests recovery through existing owners.
 */
#include "watchdog.h"
#include "watchdog_policy.h"
#ifdef R2_USB_SOURCE_STREAM
#include "usb_health.h"
static struct r2_usb_health usb_health;
extern void r2_usb_health_snapshot(uint32_t out[4]);
#endif
#include "rc_check_site.h"
#include "ble_service.h"
#include "build_identity.h"
#ifdef R2_FAULT_DURABLE
#include "fault_store.h"
#endif
#ifdef R2_LORA
#include "lora_watchdog.h"
#include "lora_service.h"
#endif
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <zephyr/drivers/watchdog.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/irq.h>
#include <cmsis_core.h>
#define WD_PARENT_MS 30000u
#define WD_POLL_MS 125u
#define WD_CORE_MS 30000u
#define WD_RC_WORKER_MS 30000u
_Static_assert(WD_PARENT_MS>=30000u&&WD_CORE_MS>=30000u&&WD_RC_WORKER_MS>=30000u,
               "Watchdogs observe failures, not precision timing gaps");
#define WD_MAGIC UINT32_C(0x52325744)
#define WD_WORDS 34u
enum {WD_NO_SYNC=1,WD_RETRIES_EXHAUSTED,WD_CORE_STALL,WD_RECOVERY_FAILED,WD_RC_WORKER_STALL,WD_LORA_FAULT,WD_USB_FAULT,
 WD_FATAL=16,WD_UF2=256};
/* CRC/commit, exact source and silicon binding; RAM survival is conditional. */
volatile uint32_t r2_watchdog_capsule[WD_WORDS] __noinit;
_Static_assert(sizeof r2_watchdog_capsule==136,"Fixed diagnostic watchdog retention");
struct uf2_request {uint32_t magic,checksum;char binding[64],silicon[16];};
static volatile struct uf2_request uf2_intent __noinit;
static uint32_t uf2_crc(void){
 const volatile uint8_t *p=(const volatile uint8_t *)&uf2_intent.binding;
 uint32_t c=UINT32_MAX;for(unsigned i=0;i<80;i++){c^=p[i];for(unsigned b=0;b<8;b++)c=(c>>1)^(UINT32_C(0xedb88320)&-(c&1u));}return ~c;
}
#ifdef R2_FAULT_DURABLE
/* Separate first-pending diagnostic record; never current-reset authority. */
static uint32_t previous[WD_WORDS] __noinit;
static bool pending_attributed;
#else
static uint32_t previous[WD_WORDS];
#endif
static uint64_t physical_boot;
static unsigned reset_kind;
static uint32_t reset_flags;
static char silicon[16];
static const struct device *const parent=DEVICE_DT_GET(DT_NODELABEL(wdt0));
static int parent_channel=-1;
static atomic_t main_at,intent,reset_reason,restart_request,restart_error;
/* Main is the only mailbox writer. All fields are atomic 32-bit values.
 * Odd publication is unavailable; the reader never spins on the producer. */
static atomic_t sequence,report_at,report_rc,report_useful,report_pending,report_generation,report_allowed,report_worker_stalled;
static atomic_t retries,silent_since;
/* Main-owned saturating diagnostic counts; no new journal or console cadence. */
static atomic_t observations,useful_observations,future_observations,stale_observations,refusal_flags;
static void count_observation(atomic_t *counter)
{uint32_t n=(uint32_t)atomic_get(counter);if(n<UINT32_MAX)atomic_set(counter,(atomic_val_t)(n+1));}
static struct r2_wd_policy policy;
K_THREAD_STACK_DEFINE(watchdog_stack,1024);
static struct k_thread watchdog_thread;
static uint32_t crc(const volatile uint32_t *p)
{
 uint32_t c=UINT32_MAX;
 for(unsigned i=1;i<WD_WORDS-1;i++)for(unsigned b=0;b<4;b++){
  c^=(p[i]>>(b*8))&255u;
  for(unsigned bit=0;bit<8;bit++)c=(c>>1)^(UINT32_C(0xedb88320)&-(c&1u));
 }
 return ~c;
}
static void capsule_base(volatile uint32_t *p)
{
 p[0]=0;p[1]=1;p[2]=(uint32_t)physical_boot;p[3]=(uint32_t)(physical_boot>>32);
 for(unsigned i=0;i<16;i++){
  uint32_t word;memcpy(&word,&R2_WATCHDOG_BINDING[4*i],4);p[12+i]=word;
 }
 for(unsigned i=0;i<4;i++){
  uint32_t word;memcpy(&word,silicon+4*i,4);p[28+i]=word;
 }
}
static void capsule(unsigned reason,uint32_t control_detail)
{
 capsule_base(r2_watchdog_capsule);
 r2_watchdog_capsule[4]=reason;r2_watchdog_capsule[5]=(uint32_t)atomic_get(&report_rc);
 r2_watchdog_capsule[6]=(uint32_t)atomic_get(&retries);r2_watchdog_capsule[7]=k_uptime_get_32();
 r2_watchdog_capsule[8]=(uint32_t)atomic_get(&silent_since);r2_watchdog_capsule[9]=(uint32_t)atomic_get(&main_at);
 r2_watchdog_capsule[10]=UINT32_MAX; /* A flash commit is never inferred here. */
 r2_watchdog_capsule[11]=(uint32_t)atomic_get(&report_generation);
 /* Source152 reason5: accepted CONTROL mailbox mask and signed16 error. */
 r2_watchdog_capsule[32]=reason==WD_RC_WORKER_STALL?control_detail:(uint32_t)atomic_get(&restart_error);
 r2_watchdog_capsule[33]=crc(r2_watchdog_capsule);
 __DMB();r2_watchdog_capsule[0]=WD_MAGIC;__DSB();
}
#if defined(R2_USB_SOURCE_STREAM) && defined(R2_FAULT_DURABLE)
/* Last observed physical/lifecycle transition, including legitimate suspend.
 * Not a failure decision or a claim that the host attempted any traffic.
 * Reuse the current diagnostic capsule; every WD context has priority. */
static void usb_observation(const uint32_t s[8],uint32_t now)
{
 uint32_t magic=r2_watchdog_capsule[0];
 if(magic==WD_MAGIC||atomic_get(&reset_reason))return;
 if(magic==R2_USB_OBSERVATION_MAGIC){
  /* Pending IRQ, requests, frame count and worker/DMA progress are traffic,
   * not independent transition triggers. Retain their sampled values. */
  if(!((r2_watchdog_capsule[4]^s[0])&UINT32_C(0x003ffe1f))&&
     r2_watchdog_capsule[9]==s[5]&&r2_watchdog_capsule[10]==s[6]&&r2_watchdog_capsule[11]==s[7])return;
 }else if((s[0]&3u)!=3u)return; /* Establish attached+ready before baseline. */
 uint32_t draft[WD_WORDS];capsule_base(draft);
 for(unsigned i=0;i<8;i++)draft[4+i]=s[i];
 draft[32]=now;draft[33]=crc(draft); /* No CRC work under the IRQ fence. */
 unsigned key=irq_lock();
 if(!atomic_get(&reset_reason)&&r2_watchdog_capsule[0]!=WD_MAGIC){
  r2_watchdog_capsule[0]=0;
  for(unsigned i=1;i<WD_WORDS;i++)r2_watchdog_capsule[i]=draft[i];
  __DMB();r2_watchdog_capsule[0]=R2_USB_OBSERVATION_MAGIC;__DSB();
 }
 irq_unlock(key);
}
#endif
/* Diagnostics only. These words never restore a profile, clock or train. */
static bool watchdog_bound(const struct r2_identity *id)
{
 return r2_watchdog_capsule[0]==WD_MAGIC&&r2_watchdog_capsule[1]==1&&
  r2_watchdog_capsule[33]==crc(r2_watchdog_capsule)&&
  !memcmp((const void *)&r2_watchdog_capsule[12],R2_WATCHDOG_BINDING,64)&&
  !memcmp((const void *)&r2_watchdog_capsule[28],id->silicon,16);
}
#ifdef R2_FAULT_DURABLE
static bool watchdog_any_bound(const volatile uint32_t *p,const char *factory)
{
 bool software=(p[0]==WD_MAGIC||p[0]==R2_USB_OBSERVATION_MAGIC)&&p[1]==1;
 bool observed=p[0]==R2_FAULT_RESET_MAGIC&&p[1]==2&&!p[4]&&
  (p[5]&(RESET_WATCHDOG|RESET_CPU_LOCKUP));
 if((!software&&!observed)||p[33]!=crc(p)||
    !(p[2]||p[3])||
    memcmp((const void *)&p[28],factory,16))return false;
 const volatile unsigned char *binding=(const volatile unsigned char *)&p[12];
 for(unsigned i=0;i<64;i++)if(!((binding[i]>='0'&&binding[i]<='9')||(binding[i]>='a'&&binding[i]<='f')))return false;
 return true;
}
static void observe_hardware_reset(const struct r2_identity *id)
{
 previous[0]=0;previous[1]=2;
 previous[2]=(uint32_t)id->boot;previous[3]=(uint32_t)(id->boot>>32);
 previous[4]=0;previous[5]=id->reset_cause; /* software cause/prior fault boot UNKNOWN */
 memcpy(previous+12,R2_WATCHDOG_BINDING,64);memcpy(previous+28,id->silicon,16);
 previous[33]=crc(previous);__DMB();previous[0]=R2_FAULT_RESET_MAGIC;__DSB();
}
const volatile uint32_t *r2_watchdog_pending_record(void)
{
#if defined(R2_HT1) || defined(R2_COMMON_IMAGE)
 /* Keep routine USB observations in RAM, including any retained during an
  * upgrade. Genuine USB watchdog faults carry WD_MAGIC and remain eligible. */
 if(previous[0]==R2_USB_OBSERVATION_MAGIC)return NULL;
#endif
 return watchdog_any_bound(previous,silicon)?previous:NULL;
}
void r2_watchdog_pending_saved(uint32_t retained_crc)
{
 if(r2_watchdog_pending_record()&&previous[33]==retained_crc){
  memset(previous,0,sizeof previous);pending_attributed=false;
 }
}
#endif
static const char *previous_reason_name(void)
{
#ifdef R2_FAULT_DURABLE
 if(previous[0]==R2_USB_OBSERVATION_MAGIC)return "USB_OBSERVATION";
 if(previous[0]==R2_FAULT_RESET_MAGIC)return "UNKNOWN";
#endif
 if(previous[0]!=WD_MAGIC)return "UNAVAILABLE";
#ifdef R2_FAULT_DURABLE
 if(!pending_attributed)return "UNKNOWN"; /* older pending context is not this reset */
#endif
 switch(previous[4]){
 /* A recovery request continues feeding; its stale context cannot attribute
  * a later parent timeout. The raw words still preserve that observation. */
 case WD_NO_SYNC:return "UNKNOWN";
 case WD_RETRIES_EXHAUSTED:return "RETRIES_EXHAUSTED";
 case WD_CORE_STALL:return "CORE_STALL";
 case WD_RECOVERY_FAILED:return "RECOVERY_FAILED";
 case WD_RC_WORKER_STALL:return "CONTROL_STALL";
 case WD_LORA_FAULT:return "LORA_FAULT";
 case WD_USB_FAULT:return "USB_FAULT";
 default:return previous[4]>=WD_FATAL&&previous[4]<WD_UF2?"CPU_FATAL":"UNKNOWN";
 }
}
static bool updater_bound(const struct r2_identity *id,uint32_t magic){
 return uf2_intent.magic==magic&&uf2_intent.checksum==uf2_crc()&&
 !memcmp((const void *)uf2_intent.binding,R2_WATCHDOG_BINDING,64)&&
 !memcmp((const void *)uf2_intent.silicon,id->silicon,16);
}
bool r2_watchdog_restore_rc(bool *rc)
{
 (void)rc;return false; /* Boot profile is an immutable image input. */
}
void r2_watchdog_main_beat(void){atomic_set(&main_at,(atomic_val_t)k_uptime_get_32());}
void r2_watchdog_enable(bool enabled)
{atomic_set(&intent,enabled);if(!enabled)atomic_set(&restart_request,0);}
void r2_watchdog_observe(const struct r2_service_status *s,bool allowed)
{
 /* Service snapshots use native-tick microseconds. Millisecond-floor uptime
  * can precede a snapshot from the current millisecond and falsely break the
  * sustained-health interval. Keep strict future/staleness/expiry comparisons
  * in the producer's clock domain, without adding permission or slack. */
 uint64_t now=k_ticks_to_us_floor64(k_uptime_ticks());
 bool live=s->active&&!s->closing&&!s->profile_pending&&!s->error&&now>=s->at&&now-s->at<1000000;
 /* GM beat RMS validity comes from fresh associated actual TX captures; it
  * is used only as activity, never as output/UTC precision qualification. */
 bool gm=!s->profile_rc&&s->serving&&s->source_eligible&&s->precision.authorized&&s->precision.rms_valid;
 bool follower=s->follower_clock_valid&&now<s->service_until&&s->precision.map_valid&&s->precision.authorized&&
  s->precision.correction_age_valid&&s->precision.correction_age_ms<2000;
 if(s->profile_rc)follower=follower&&s->precision.locked&&!s->relay.held_time;
 bool coordination=s->gm_cold&&!s->profile_rc;
#ifdef R2_LORA
 struct r2_gm_coordination c;r2_lora_coordination(&c);
 uint64_t self=s->self<4?s->identities[s->self]:0;
 coordination=coordination||(!s->profile_rc&&!s->serving&&self&&r2_gm_coordination_live(&c,self,now)&&
  (s->root>=4||s->identities[s->root]==c.root));
#endif
 uint32_t refused=(!s->active||s->closing||s->profile_pending||s->error)?1u:0u;
 bool future=now<s->at,stale=!future&&now-s->at>=1000000;
 if(future)refused|=2u;
 if(stale)refused|=4u;
 if(!gm){
  if(!s->follower_clock_valid)refused|=8u;
  if(now>=s->service_until)refused|=16u;
  if(!s->precision.map_valid)refused|=32u;
  if(!s->precision.authorized)refused|=64u;
  if(!s->precision.correction_age_valid||s->precision.correction_age_ms>=2000)refused|=128u;
  if(s->profile_rc&&!s->precision.locked)refused|=256u;
  if(s->profile_rc&&s->relay.held_time)refused|=512u;
 }
 count_observation(&observations);
 if(live&&(gm||follower))count_observation(&useful_observations);
 if(future)count_observation(&future_observations);
 if(stale)count_observation(&stale_observations);
 atomic_set(&refusal_flags,(atomic_val_t)refused);
 /* Every profile owns CONTROL progress, including intentional GM COLD.
  * Terminal errors and an expired original close deadline already prove
  * failure; do not add a second drain grace or wait for NO_SYNC recovery.
  * A profile restart clears close_deadline before normal operation resumes.
  * No RF, source, precision-lock or packet counter participates here. */
 uint32_t stalled=((s->active||s->closing||s->profile_pending)&&now>=s->at&&
  now-s->at>=(uint64_t)WD_RC_WORKER_MS*1000)?1u:0u;
 if(s->error)stalled|=2u;
 if(s->closing&&!s->closed&&s->close_deadline&&now>=s->close_deadline)stalled|=4u;
 /* Preserve the failure predicates; pack detail in the existing atomic. */
 stalled|=(uint32_t)(uint16_t)s->error<<16;
 /* Source153: copy only the matching normal-backend first retirement detail
  * into the accepted mailbox. Diagnostic bits never participate in reset. */
 if(!s->profile_rc&&s->error==-ETIMEDOUT&&s->transport_fault.error==s->error&&s->transport_fault.operation==3)
  stalled|=s->transport_fault.host_detail&UINT32_C(0xfff8);
 /* Copy typed diagnostic detail from this accepted snapshot. These bits never
  * participate in the unchanged low3 failure predicates. Unknown is allowed. */
 if(s->error==-EIO&&s->transport_fault.error==s->error&&
    s->transport_fault.operation==R2_RC_CHECK_OPERATION&&
    r2_rc_check_site(s->error,s->transport_fault.host_detail))
  stalled|=s->transport_fault.host_detail&UINT32_C(0xfff8);
 atomic_inc(&sequence);
 atomic_set(&report_at,(atomic_val_t)k_uptime_get_32());atomic_set(&report_rc,s->profile_rc);
 /* Bit1 is a legitimate coordinated operating mode, NOT qualified time.
  * Keep precision refusal flags and qualified-observation counters separate.
  * It refreshes only ordinary NO_SYNC policy; core/owner/LoRa fault observers
  * retain their original paths and deadlines. Reuse the existing atomic. */
 atomic_set(&report_useful,live?((gm||follower)?1:coordination?2:0):0);atomic_set(&report_pending,s->profile_pending);
 atomic_set(&report_generation,(atomic_val_t)s->profile_changes);atomic_set(&report_allowed,allowed);
 atomic_set(&report_worker_stalled,stalled);
 atomic_inc(&sequence);
}
unsigned r2_watchdog_take_restart(void)
{unsigned request=(unsigned)atomic_set(&restart_request,0);return atomic_get(&intent)&&atomic_get(&report_allowed)?request:0;}
void r2_watchdog_restart_result(int result)
{if(result)atomic_set(&restart_error,result);}
void r2_watchdog_fatal(unsigned reason)
{
 /* A crash must never continue feeding, even if fault capture itself fails. */
 atomic_set(&reset_reason,WD_FATAL+reason);capsule(WD_FATAL+reason,0);
}
static void transport_fault(unsigned reason,int error,uint32_t stage,uint32_t generation,uint32_t closure,int journal_result)
{
 /* Same source/silicon/boot binding and physical parent reset as BLE. Do
  * not overwrite an earlier fatal/reset decision or issue a software reset. */
 if(atomic_get(&reset_reason))return;
 atomic_set(&reset_reason,reason);capsule(reason,0);
 r2_watchdog_capsule[0]=0;
 r2_watchdog_capsule[8]=(uint32_t)error;r2_watchdog_capsule[9]=stage;
 r2_watchdog_capsule[10]=closure;r2_watchdog_capsule[11]=generation;
 r2_watchdog_capsule[32]=(uint32_t)journal_result;
 r2_watchdog_capsule[33]=crc(r2_watchdog_capsule);
 __DMB();r2_watchdog_capsule[0]=WD_MAGIC;__DSB();
}
void r2_watchdog_lora(int error,uint32_t stage,uint32_t generation,uint32_t closure,int journal_result)
{transport_fault(WD_LORA_FAULT,error,stage,generation,closure,journal_result);}
static bool watchdog_step(void)
{
 if(atomic_get(&reset_reason))return false;
#ifdef R2_LORA
 r2_lora_watchdog_check();
#endif
 if(atomic_get(&reset_reason))return false;
#ifdef R2_USB_SOURCE_STREAM
#ifdef R2_FAULT_DURABLE
 uint32_t usb[8];r2_usb_debug_snapshot(usb);
#else
 uint32_t usb[4];r2_usb_health_snapshot(usb);
#endif
 uint32_t usb_at=k_uptime_get_32();
 if(r2_usb_health_stalled(&usb_health,usb,usb_at)){
  transport_fault(WD_USB_FAULT,-ETIMEDOUT,usb[0],usb[2],usb[1],(int)usb[3]);return false;
 }
#ifdef R2_FAULT_DURABLE
 usb_observation(usb,usb_at);
#endif
#endif
 /* Main has higher priority and may publish after this thread wakes.
  * Read each timestamp before its comparison time; a preempting producer
  * must never look2^32ms stale through unsigned age subtraction. */
 uint32_t beat=(uint32_t)atomic_get(&main_at),now=k_uptime_get_32();
 if((uint32_t)(now-beat)>=WD_CORE_MS){
  atomic_set(&reset_reason,WD_CORE_STALL);capsule(WD_CORE_STALL,0);return false;
 }
 if(atomic_get(&restart_error)){
  atomic_set(&reset_reason,WD_RECOVERY_FAILED);capsule(WD_RECOVERY_FAILED,0);return false;
 }
 uint32_t seq=(uint32_t)atomic_get(&sequence);
 if(seq&1u)return true;
 bool enabled=atomic_get(&intent)&&atomic_get(&report_allowed);
 bool rc=atomic_get(&report_rc),useful=atomic_get(&report_useful),pending=atomic_get(&report_pending);
 uint32_t generation=(uint32_t)atomic_get(&report_generation),at=(uint32_t)atomic_get(&report_at);
 uint32_t stalled=(uint32_t)atomic_get(&report_worker_stalled);
 if(seq!=(uint32_t)atomic_get(&sequence))return true;
 now=k_uptime_get_32(); /* Causal with the accepted mailbox copy. */
 if(enabled&&(stalled&7u)&&(uint32_t)(now-at)<1000u){
  atomic_set(&reset_reason,WD_RC_WORKER_STALL);capsule(WD_RC_WORKER_STALL,stalled);return false;
 }
 useful=useful&&(uint32_t)(now-at)<1000u;
 enum r2_wd_action action=r2_wd_policy_step(&policy,now,enabled,rc,useful,pending,generation);
 atomic_set(&retries,(atomic_val_t)policy.retries);atomic_set(&silent_since,(atomic_val_t)policy.since);
 if(action==R2_WD_RESTART){capsule(WD_NO_SYNC,0);atomic_set(&restart_request,(atomic_val_t)policy.retries);}
 if(action==R2_WD_RESET){unsigned reason=policy.recovering?WD_RECOVERY_FAILED:WD_RETRIES_EXHAUSTED;atomic_set(&reset_reason,reason);capsule(reason,0);return false;}
 return true;
}
static void watchdog_owner(void *a,void *b,void *c)
{
 for(;;){
  if(watchdog_step()){
   if(wdt_feed(parent,parent_channel)){atomic_set(&reset_reason,WD_RECOVERY_FAILED);capsule(WD_RECOVERY_FAILED,0);}
  }
  k_sleep(K_MSEC(WD_POLL_MS));
 }
}
int r2_watchdog_boot(const struct r2_identity *id)
{
 if(!id||id->result)return -EACCES;
 physical_boot=id->boot;memcpy(silicon,id->silicon,16);
 bool updater=(id->reset_cause&RESET_WATCHDOG)&&updater_bound(id,WD_MAGIC);
 uint64_t prior=(uint64_t)r2_watchdog_capsule[2]|((uint64_t)r2_watchdog_capsule[3]<<32);
 bool immediate=id->reset_cause==RESET_WATCHDOG&&prior&&prior!=id->boot&&watchdog_bound(id);
 unsigned immediate_reason=immediate?r2_watchdog_capsule[4]:0;
#ifdef R2_FAULT_DURABLE
 uint64_t pending_boot=(uint64_t)previous[2]|((uint64_t)previous[3]<<32);
 bool pending=pending_boot&&pending_boot!=id->boot&&watchdog_any_bound(previous,id->silicon);
 bool hard_reset=!updater&&(id->reset_cause&(RESET_WATCHDOG|RESET_CPU_LOCKUP));
 unsigned last=r2_watchdog_capsule[4];
 bool terminal=(last>=2&&last<=WD_USB_FAULT)||(last>=WD_FATAL&&last<WD_UF2);
 bool current=prior&&prior!=id->boot&&watchdog_any_bound(r2_watchdog_capsule,id->silicon);
 bool current_terminal=current&&r2_watchdog_capsule[0]==WD_MAGIC&&terminal;
 /* A nonfault USB observation must never hide later terminal/reset evidence.
  * Replacing it loses that lower-priority observation, not a flash record.
  * An existing pending WD/hardware context otherwise remains first. */
 if(pending&&previous[0]==R2_USB_OBSERVATION_MAGIC&&(current_terminal||hard_reset))pending=false;
 if(!pending){
  memset(previous,0,sizeof previous);
  bool usb_observed=r2_watchdog_capsule[0]==R2_USB_OBSERVATION_MAGIC;
  if(current&&(current_terminal||(usb_observed&&!hard_reset)||
     ((!updater||terminal)&&id->reset_cause==RESET_WATCHDOG&&r2_watchdog_capsule[0]==WD_MAGIC)))
   memcpy(previous,(const void *)r2_watchdog_capsule,sizeof previous);
  else if(hard_reset)
   observe_hardware_reset(id);
 }
 pending_attributed=immediate&&!memcmp(previous,(const void *)r2_watchdog_capsule,sizeof previous);
#else
 memset(previous,0,sizeof previous);
 if(immediate)memcpy(previous,(const void *)r2_watchdog_capsule,sizeof previous);
#endif
 memset((void *)r2_watchdog_capsule,0,sizeof r2_watchdog_capsule);
 memset((void *)&uf2_intent,0,sizeof uf2_intent); /* consume once, even malformed */
 uint32_t flags=id->reset_cause;reset_flags=flags;
 reset_kind=!flags?R2_UI_RESET_UNKNOWN:(flags&(flags-1))?R2_UI_RESET_MULTIPLE:
  flags==RESET_PIN?R2_UI_RESET_PIN:flags==RESET_SOFTWARE?R2_UI_RESET_SOFTWARE:
  flags==RESET_POR?R2_UI_RESET_POWER:flags==RESET_BROWNOUT?R2_UI_RESET_BROWNOUT:
  flags==RESET_WATCHDOG?R2_UI_RESET_WATCHDOG:flags==RESET_CPU_LOCKUP?R2_UI_RESET_LOCKUP:
  flags==RESET_LOW_POWER_WAKE?R2_UI_RESET_WAKE:flags==RESET_DEBUG?R2_UI_RESET_DEBUG:R2_UI_RESET_UNKNOWN;
 if(flags==RESET_WATCHDOG&&immediate){
  unsigned reason=immediate_reason;
  if(reason==WD_RETRIES_EXHAUSTED)reset_kind=R2_UI_RESET_WD_PROFILE;
  else if(reason==WD_CORE_STALL)reset_kind=R2_UI_RESET_WD_CORE;
  else if(reason==WD_RECOVERY_FAILED)reset_kind=R2_UI_RESET_WD_RECOVERY;
  else if(reason==WD_RC_WORKER_STALL||reason==WD_LORA_FAULT||reason==WD_USB_FAULT||
          (reason>=WD_FATAL&&reason<WD_UF2))reset_kind=R2_UI_RESET_WD_FAULT;
 }
 int cleared=hwinfo_clear_reset_cause();if(cleared)return cleared;
 /* Watchdog reset clears WDT, unlike a soft reset. A bound one-shot UF2
  * continuation runs BEFORE arming WDT and uses the existing public request.
  * Lost/torn RAM falls back to normal boot; the host still requires real MSC. */
 if(updater){(void)r2_bootloader_request();
  /* A successful public request never returns. If retention/entry fails,
   * resume ordinary startup with a working parent instead of a dark halt. */
  reset_kind=R2_UI_RESET_WD_RECOVERY;
 }
 if(!device_is_ready(parent))return -ENODEV;
 const struct wdt_timeout_cfg timeout={.window={.min=0,.max=WD_PARENT_MS},.flags=WDT_FLAG_RESET_SOC};
 parent_channel=wdt_install_timeout(parent,&timeout);if(parent_channel<0)return parent_channel;
 int result=wdt_setup(parent,0);if(result)return result;
 r2_watchdog_main_beat();
 k_thread_create(&watchdog_thread,watchdog_stack,K_THREAD_STACK_SIZEOF(watchdog_stack),watchdog_owner,NULL,NULL,NULL,4,0,K_NO_WAIT);
 k_thread_name_set(&watchdog_thread,"r2_watchdog");return 0;
}
unsigned r2_watchdog_reset_kind(void){return reset_kind;}
static int maintenance_reset(uint64_t original_deadline_ms,uint32_t magic)
{
 if(parent_channel<0)return 0;
 uint64_t now=k_uptime_get();
 /* Commit must still fit the original READY deadline after all owners have
  * drained. Once committed, the fixed30s hardware watchdog performs the reset;
  * it is not shortened for maintenance and no timing authority is retained.
  * Host tools must allow that reset latency after a successful commit. */
 if(now>=original_deadline_ms||original_deadline_ms-now<250u)return -ETIMEDOUT;
 uf2_intent.magic=0;memcpy((void *)uf2_intent.binding,R2_WATCHDOG_BINDING,64);
 memcpy((void *)uf2_intent.silicon,silicon,16);uf2_intent.checksum=uf2_crc();
 __DMB();uf2_intent.magic=magic;__DSB();atomic_set(&reset_reason,WD_UF2);
 /* No flash or USB here. The independent peripheral performs a true reset. */
 for(;;)k_sleep(K_MSEC(WD_POLL_MS));
}
int r2_watchdog_bootloader(uint64_t deadline)
{
 return maintenance_reset(deadline,WD_MAGIC);
}
#ifdef R2_COMMON_IMAGE
/* Use the same drained, one-shot watchdog handoff. Consume before key loading.
 * An invalid or stale request never diverts a normal boot into setup. */
int r2_watchdog_setup(uint64_t deadline)
{
 return parent_channel<0 ? -EACCES : maintenance_reset(deadline,~WD_MAGIC);
}
bool r2_watchdog_take_setup(const struct r2_identity *id)
{
 if(uf2_intent.magic!=~WD_MAGIC)return false;
 bool valid=!id->result && (id->reset_cause&RESET_WATCHDOG) && updater_bound(id,~WD_MAGIC);
 uf2_intent.magic=0;
 return valid && !hwinfo_clear_reset_cause();
}
#endif
void r2_watchdog_console(char *line,size_t capacity)
{
 static bool reported;
 static uint32_t signature;
 static uint64_t report_due;
 uint64_t now=(uint64_t)k_uptime_get();
 uint32_t current=(unsigned)atomic_get(&intent)|((unsigned)atomic_get(&report_rc)<<1)|
  ((unsigned)(atomic_get(&report_useful)&2)<<1)|((unsigned)atomic_get(&retries)<<8)|((unsigned)atomic_get(&reset_reason)<<16);
 if(reported&&current==signature&&now<report_due)return;
 int n=r2_console_snprintf(line,capacity,watchdog_status,"R2_WATCHDOG {\"parent_ms\":%u,\"gm_ms\":%u,\"rc_ms\":%u,\"enabled\":%u,\"profile_rc\":%u,\"retries\":%u,\"silent_ms\":%u,\"reset_reason\":%u,\"reset_flags\":%u,\"last_reset\":%u,\"refusal_flags\":%u,\"coordination_activity\":%s,\"observations\":[%u,%u,%u,%u],\"boot\":\"%016llx\",\"previous_boot\":\"%016llx\",\"previous_cause\":\"%s\",\"previous\":[",
  WD_PARENT_MS,R2_WD_GM_MS,R2_WD_RC_MS,(unsigned)atomic_get(&intent),(unsigned)atomic_get(&report_rc),
  (unsigned)atomic_get(&retries),(uint32_t)(k_uptime_get_32()-(uint32_t)atomic_get(&silent_since)),(unsigned)atomic_get(&reset_reason),reset_flags,reset_kind,(unsigned)atomic_get(&refusal_flags),(atomic_get(&report_useful)&2)?"true":"false",
  (unsigned)atomic_get(&observations),(unsigned)atomic_get(&useful_observations),
  (unsigned)atomic_get(&future_observations),(unsigned)atomic_get(&stale_observations),
  (unsigned long long)physical_boot,
  (unsigned long long)((previous[0]==WD_MAGIC
#ifdef R2_FAULT_DURABLE
   ||previous[0]==R2_USB_OBSERVATION_MAGIC
#endif
  )?((uint64_t)previous[2]|((uint64_t)previous[3]<<32)):0),previous_reason_name());
 if(n<0||(size_t)n>=capacity)return;
 bool previous_available=previous[0]==WD_MAGIC;
#ifdef R2_FAULT_DURABLE
  previous_available=previous_available||previous[0]==R2_FAULT_RESET_MAGIC||previous[0]==R2_USB_OBSERVATION_MAGIC;
#endif
  for(unsigned i=0;previous_available&&i<WD_WORDS;i++){
  int added=snprintf(line+n,capacity-(size_t)n,"%s%u",i?",":"",previous[i]);
  if(added<0||(size_t)added>=capacity-(size_t)n)return;
  n+=added;
 }
 if((size_t)n+4>=capacity)return;
 memcpy(line+n,"]}\n",3);n+=3;
 if(!r2_console_note(line,(size_t)n,now+250)){
  signature=current;reported=true;report_due=now+60000;
 }
}
