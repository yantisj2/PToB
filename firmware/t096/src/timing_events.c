/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Jonathan Yantis.
 * Bounded RAM journal; callbacks copy one record, main formats/exports.
 */
#include "timing_events.h"
#include "ble_service.h"
#include "build_identity.h"
#include "console_formats.h"
#ifdef R2_TIMING_CHECKPOINT
#include "timing_checkpoint.h"
#endif
#ifdef R2_TIMING_DIAGNOSTICS
#include "ht1_timing_diag.h"
#include "radio_capture.h"
#ifdef R2_HT1
#define TIMING_SUMMARY_FIELD "ht1"
#else
#define TIMING_SUMMARY_FIELD "timing"
#endif
#endif
#include <errno.h>
#include <stdio.h>
#include <string.h>
#if defined(CONFIG_ARM)
#include <zephyr/kernel.h>
#define R2_LOCK_UNIT 16u
#include "health_lock.h"
static struct k_spinlock event_lock;
#else
/* Sequential host regression boundary; production uses the native spinlock. */
static unsigned event_lock;
typedef unsigned k_spinlock_key_t;
static unsigned k_spin_lock(unsigned *l){(void)l;return 0;}
static void k_spin_unlock(unsigned *l,unsigned k){(void)l;(void)k;}
extern int64_t k_uptime_get(void);
#endif
struct timing_record {
 uint64_t ms,peer;
 uint32_t detail,a,b;
 int32_t result;
};
_Static_assert(sizeof(struct timing_record)==32,"Bounded event RAM");
/* The sequence is implied by its locked cursor position. Store the full-width
 * kind separately so the ring retains all 29 entries without alignment padding. */
static struct timing_record records[R2_TIMING_EVENT_CAPACITY];
static uint32_t kinds[R2_TIMING_EVENT_CAPACITY];
static uint32_t produced,exhausted;
static uint32_t stream_cursor;
static uint64_t stream_due;
#ifdef R2_TIMING_DIAGNOSTICS
static struct ht1_timing_diag ht1_diag;
static uint32_t ht1_live_expiries;
static uint32_t ht1_gap_flags,ht1_gap_expiry;
static uint32_t ht1_permission_ms;
static bool ht1_pa_lost,ht1_owner_fault,ht1_service_failed,ht1_permission_expired;
static bool ht1_roam_pending;
static void increment(uint16_t *counter){if(*counter<UINT16_MAX)++*counter;}

uint32_t ht1_timing_gap_radio(const struct r2_radio_rx_stats *current,
                            const struct r2_radio_rx_stats *baseline)
{
 /* Selected-controller counters can reset with the capture lifecycle. Only
  * a genuine increase is evidence; decreases are never a synthetic burst. */
#define RX_COUNTER(field,index,flag) \
 _Static_assert(offsetof(struct r2_radio_rx_stats,field)==(index)*sizeof(uint32_t)&& \
                sizeof current->field==sizeof(uint32_t)&&(flag)==(1u<<(index)), \
                "HT1 selected RX counter layout")
 RX_COUNTER(armed,0,HT1_GAP_WINDOW);
 RX_COUNTER(completed,1,HT1_GAP_QUEUED);
 RX_COUNTER(aborted,2,HT1_GAP_ABORTED);
 RX_COUNTER(no_done,3,HT1_GAP_NO_DONE);
 RX_COUNTER(no_address,4,HT1_GAP_NO_ADDRESS);
 RX_COUNTER(bad_crc,5,HT1_GAP_BAD_CRC);
 RX_COUNTER(malformed,6,HT1_GAP_MALFORMED);
 RX_COUNTER(overflow,7,HT1_GAP_OVERFLOW);
#undef RX_COUNTER
 uint32_t flags=0;
 for(unsigned i=0;i<8;i++){
  uint32_t a,b;
  memcpy(&a,(const unsigned char *)current+i*sizeof a,sizeof a);
  memcpy(&b,(const unsigned char *)baseline+i*sizeof b,sizeof b);
  if(a>b)flags|=1u<<i;
 }
 return flags;
}

void ht1_timing_diag_snapshot(struct ht1_timing_diag *out)
{
 k_spinlock_key_t key=k_spin_lock(&event_lock);
 *out=ht1_diag;
 k_spin_unlock(&event_lock,key);
}

/* Pinned Zephyr maps the status-free PA Sync Lost HCI event to UNSPECIFIED
 * (0x1f). LOCALHOST_TERM_CONN (0x16) comes from deliberate local deletion. */
enum {HT1_PA_SYNC_LOST_REASON=0x1f};

/* Called under the journal lock. Counter evidence survives ring turnover. */
static void ht1_timing_event(unsigned kind,int result,uint32_t detail,uint32_t b,uint64_t ms)
{
 uint16_t *counter=NULL;
 switch(kind){
 case R2_TIMING_HOLDOVER_EXPIRE:
  counter=&ht1_diag.correction_gaps;
  ht1_gap_flags=b;
  ht1_gap_expiry=detail;
  break;
 case R2_TIMING_SYNC_TERM:
  if(detail&&result==HT1_PA_SYNC_LOST_REASON){
   counter=&ht1_diag.sync_losses;
   ht1_pa_lost=true;
  }
  break;
 case R2_TIMING_SYNC_READY:
  ht1_pa_lost=false;
  break;
 case R2_TIMING_PARENT:
  ht1_pa_lost=ht1_permission_expired=false;
  break;
 case R2_TIMING_HT1_ROAM:
  ht1_diag.last_roam_ms=ms;
  ht1_roam_pending=detail&&ht1_diag.state==HT1_TIMING_LIVE&&ht1_diag.path==HT1_TIMING_BLE;
  break;
 case R2_TIMING_HT1_CONTROL_TIMEOUT:
  counter=detail?&ht1_diag.renewal_failures:&ht1_diag.admission_failures;
  break;
 case R2_TIMING_HT1_PERMISSION_EXPIRED:
  counter=&ht1_diag.permission_expiries;
  ht1_permission_expired=true;
  ht1_permission_ms=ms;
  break;
 case R2_TIMING_OWNER_FAULT:
  counter=&ht1_diag.internal_faults;
  ht1_owner_fault=true;
  ht1_diag.last_fault_code=detail?detail:(uint32_t)result;
  break;
 default:
  break;
 }
 if(counter)increment(counter);
}

static HT1_GAP_OUTLINE void ht1_timing_sample(const struct r2_service_status *s,uint64_t now)
{
 bool intentional=s->profile_pending||(!s->error&&(s->closing||!s->active));
 unsigned path=s->serving&&s->source_eligible?HT1_TIMING_GNSS:
     s->follower_clock_valid&&s->precision.map_valid?HT1_TIMING_BLE:HT1_TIMING_NO_PATH;
 k_spinlock_key_t key=k_spin_lock(&event_lock);
 uint64_t sampled_ms=s->at/1000;
 bool after_roam=ht1_roam_pending&&sampled_ms>=ht1_diag.last_roam_ms;
 if(s->error&&!ht1_service_failed){
  if(!ht1_owner_fault){
   increment(&ht1_diag.internal_faults);
   ht1_diag.last_fault_code=(uint32_t)s->error;
  }
  ht1_owner_fault=false;
 }
 ht1_service_failed=s->error!=0;
 if(intentional||(path&&!s->error)){
  if(!intentional&&ht1_diag.state==HT1_TIMING_LOST){
   uint64_t span=now-ht1_diag.last_loss_ms;
   ht1_diag.last_duration_ms=span>UINT32_MAX?UINT32_MAX:(uint32_t)span;
  }
  ht1_diag.state=intentional?HT1_TIMING_WAITING:HT1_TIMING_LIVE;
  ht1_diag.path=intentional?HT1_TIMING_NO_PATH:path;
  ht1_live_expiries=s->relay.holdover_expiries;
  if(intentional||after_roam)ht1_roam_pending=false;
  if(intentional)ht1_pa_lost=ht1_permission_expired=false;
  else if(path==HT1_TIMING_GNSS||(int32_t)((uint32_t)sampled_ms-ht1_permission_ms)>0)
   ht1_permission_expired=false;
 }else if(ht1_diag.state==HT1_TIMING_LIVE){
  unsigned cause=HT1_TIMING_UNEXPLAINED;
  uint16_t *category=&ht1_diag.external_losses;
  if(s->error){
   cause=HT1_TIMING_INTERNAL;
   category=&ht1_diag.internal_losses;
  }else if(ht1_diag.path==HT1_TIMING_GNSS&&!s->source_eligible){
   cause=HT1_TIMING_SOURCE;
  }else if(ht1_pa_lost&&!s->relay.sync_active){
   cause=HT1_TIMING_SYNC_LOST;
  }else if(after_roam){
   cause=HT1_TIMING_ROAM;
  }else if(s->relay.holdover_expiries>ht1_live_expiries){
   cause=HT1_TIMING_CORRECTIONS;
  }else if(ht1_permission_expired){
   cause=HT1_TIMING_RENEWAL;
  }else category=&ht1_diag.unknown_losses;
  increment(category);
  increment(&ht1_diag.losses);
  ht1_diag.last_loss_ms=now;
  ht1_diag.last_duration_ms=0;
  ht1_diag.state=HT1_TIMING_LOST;
  ht1_diag.last_cause=cause;
  ht1_diag.last_gap_flags=cause==HT1_TIMING_CORRECTIONS&&s->relay.holdover_expiries==ht1_gap_expiry
                          ?ht1_gap_flags:0;
  ht1_permission_expired=false;
  ht1_roam_pending=false;
 }
 k_spin_unlock(&event_lock,key);
}
#endif

void r2_timing_event(unsigned kind,int result,uint64_t peer,uint32_t detail,uint32_t a,uint32_t b)
{
 struct timing_record record={.ms=(uint64_t)k_uptime_get(),.peer=peer,
  .detail=detail,.a=a,.b=b,.result=result};
 k_spinlock_key_t key=k_spin_lock(&event_lock);
#ifdef R2_TIMING_DIAGNOSTICS
 ht1_timing_event(kind,result,detail,b,record.ms);
#endif
 if(produced==UINT32_MAX){if(exhausted<UINT32_MAX)++exhausted;}
 else {
  unsigned slot=produced++%R2_TIMING_EVENT_CAPACITY;
  records[slot]=record;kinds[slot]=kind;
 }
 k_spin_unlock(&event_lock,key);
}
/* Copy a single record under the lock; CRC/framing/USB stay outside it. */
static int format(char *out,size_t capacity,uint64_t boot,uint32_t after,uint32_t *sequence)
{
 struct timing_record r={0};uint32_t last,lost,first,next=0,kind=0;
 k_spinlock_key_t key=k_spin_lock(&event_lock);
 last=produced;lost=exhausted;first=last>R2_TIMING_EVENT_CAPACITY?last-R2_TIMING_EVENT_CAPACITY+1:1;
 if(after<last){
  next=after<first?first:after+1;
  unsigned slot=(next-1)%R2_TIMING_EVENT_CAPACITY;
  r=records[slot];kind=kinds[slot];
 }
 k_spin_unlock(&event_lock,key);
 uint32_t missed=next&&after<first?first-after-1:0;
 *sequence=next;
 int n=r2_console_snprintf(out,capacity,timing_event,
  "{\"schema\":1,\"source\":\"%s\",\"boot\":\"%016llx\",\"found\":%s,\"last\":%u,\"overwritten\":%u,\"exhausted\":%u,\"missed\":%u,\"sequence\":%u,\"ms\":%llu,\"kind\":%u,\"result\":%d,\"peer\":\"%016llx\",\"detail\":%u,\"a\":%u,\"b\":%u}",
  R2_SOURCE_SHA,(unsigned long long)boot,next?"true":"false",last,
  last>R2_TIMING_EVENT_CAPACITY?last-R2_TIMING_EVENT_CAPACITY:0,lost,missed,
  next,(unsigned long long)r.ms,kind,r.result,(unsigned long long)r.peer,r.detail,r.a,r.b);
 return n<0||(size_t)n>=capacity?-ENOSPC:n;
}
int r2_timing_json(char *out,size_t capacity,uint64_t boot,uint32_t after)
{
 uint32_t sequence;
 int n=format(out,capacity,boot,after,&sequence);
#ifdef R2_TIMING_DIAGNOSTICS
 if(n>0){
  struct ht1_timing_diag d;
  ht1_timing_diag_snapshot(&d);
  /* Timing diagnostics schema 1. New fields append to the stable prefix. */
  size_t used=(size_t)n-1;
  int added=r2_console_snprintf(out+used,capacity-used,timing_summary,
   ",\"%s\":[1,%u,%u,%u,%llu,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%u,%llu]}",
   TIMING_SUMMARY_FIELD,
   d.state,d.path,d.last_cause,(unsigned long long)d.last_loss_ms,
   d.last_duration_ms,d.losses,d.external_losses,d.internal_losses,d.unknown_losses,
   d.correction_gaps,d.sync_losses,d.admission_failures,d.renewal_failures,
   d.internal_faults,d.last_fault_code,d.permission_expiries,d.last_gap_flags,
   (unsigned long long)d.last_roam_ms);
  if(added<0||(size_t)added>=capacity-used)return -ENOSPC;
  n=(int)used+added;
#ifdef R2_TIMING_CHECKPOINT
  unsigned free;
  int state=r2_timing_checkpoint_status(&free);
  used=(size_t)n-1;
  added=r2_console_snprintf(out+used,capacity-used,timing_checkpoint_summary,
   ",\"timing_store\":[%d,%u]}",state,free);
  if(added<0||(size_t)added>=capacity-used)return -ENOSPC;
  n=(int)used+added;
#endif
 }
#endif
 return n;
}
void r2_timing_console(uint64_t boot,uint64_t now)
{
 if(now<stream_due)return;
 stream_due=now+100; /* At most ten small best-effort notes/second. */
 char line[512];uint32_t sequence;
 int n=format(line+11,sizeof line-13,boot,stream_cursor,&sequence);
 if(n<=0||!sequence)return;
 memcpy(line,"#R2_TIMING ",11);line[11+n]='\n';
 /* Small low-priority notes reserve no queue slot unless idle. Failure
  * retains this cursor for the next poll. */
 if(!r2_console_note(line,(size_t)n+12,now+150))stream_cursor=sequence;
}
void r2_timing_sample(const struct r2_service_status *s,uint64_t now)
{
#ifdef R2_TIMING_DIAGNOSTICS
 ht1_timing_sample(s,now);
#endif
 static bool seen;static uint32_t previous,epoch;static int error;
 static uint32_t hot_refusal,hot_withdrawals;
 static uint64_t peer,root_boot,heartbeat;
 uint32_t flags=s->active|(s->profile_rc<<1)|(s->relay.sync_active<<2)|
  (s->relay.sync_creating<<3)|(s->precision.map_valid<<4)|(s->precision.locked<<5)|
  (s->precision.authorized<<6)|(s->serving<<7)|(s->follower<<8)|
  (s->closing<<9)|(s->profile_pending<<10)|(s->relay.phase_acquiring<<11)|
  (s->hot_ready<<12)|(s->source_eligible<<13)|(s->standby_authorized<<14)|
  (s->takeover_pending<<15)|(s->gm_capable<<16);
 uint64_t selected=s->profile_rc?s->identities[0]:s->root<4?s->identities[s->root]:0;
 if(!s->profile_rc&&(!seen||hot_refusal!=s->hot_refusal||hot_withdrawals!=s->hot_withdrawals)){
  r2_timing_event(R2_TIMING_HOT,(int)s->hot_withdrawal_reason,selected,s->hot_refusal,s->hello_width_us,s->hot_withdrawals);
  hot_refusal=s->hot_refusal;hot_withdrawals=s->hot_withdrawals;
 }
 if(!seen||selected!=peer||s->root_boot!=root_boot||s->source_epoch!=epoch){
  r2_timing_event(R2_TIMING_SCOPE,0,selected,s->source_epoch,(uint32_t)s->root_boot,(uint32_t)(s->root_boot>>32));
  peer=selected;root_boot=s->root_boot;epoch=s->source_epoch;
 }
 if(!seen||flags!=previous||error!=s->error){
  r2_timing_event(R2_TIMING_STATE,s->error,selected,flags,s->precision.accepted,s->precision.rejected);
  previous=flags;error=s->error;heartbeat=now;
 }else if(now>=heartbeat&&now-heartbeat>=30000){
  r2_timing_event(R2_TIMING_HEARTBEAT,s->error,selected,flags,s->precision.accepted,s->precision.rejected);heartbeat=now;
 }
 seen=true;
}
