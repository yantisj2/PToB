/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Jonathan Yantis.
 */
#define R2_TIMING_EVENTS_TEST 1
#include <assert.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>
#include "../src/timing_events.c"
#include "../src/initiator_diag.c"
#include "core.h"
#include "rc_admission_policy.h"
static int64_t fake_ms;
static unsigned notes;static bool blocked;
static char note[512];
int64_t k_uptime_get(void){return fake_ms;}
int r2_console_note(const char *bytes,size_t size,uint64_t expiry){
 assert(size<=sizeof note&&expiry==(uint64_t)fake_ms+150);
 if(blocked)return -EAGAIN;
 memcpy(note,bytes,size);note[size-1]=0;++notes;return 0;
}
#ifdef R2_TIMING_DIAGNOSTICS
#define TIMING_PREFIX "\"" TIMING_SUMMARY_FIELD "\":[1,"
static struct ht1_timing_diag diagnostic_sample(struct r2_service_status *s)
{
 s->at=(uint64_t)fake_ms*1000;
 r2_timing_sample(s,(uint64_t)fake_ms);
 struct ht1_timing_diag d;
 ht1_timing_diag_snapshot(&d);
 return d;
}
static void diagnostic_test(void)
{
 struct r2_service_status s={.active=true,.profile_rc=true};
 ht1_diag=(struct ht1_timing_diag){0};
 assert(diagnostic_sample(&s).state==HT1_TIMING_WAITING);
 r2_timing_event(R2_TIMING_HT1_CONTROL_TIMEOUT,-ETIMEDOUT,2,0,0,0);
 r2_timing_event(R2_TIMING_HT1_CONTROL_TIMEOUT,-ETIMEDOUT,2,1,0,0);
 s.follower_clock_valid=s.precision.map_valid=s.relay.sync_active=true;
 struct ht1_timing_diag d=diagnostic_sample(&s);
 assert(d.state==HT1_TIMING_LIVE&&d.path==HT1_TIMING_BLE&&!d.losses);
 assert(d.admission_failures==1&&d.renewal_failures==1);

 /* Correction expiry is causal evidence for the map boundary, even if a
  * relay permission fence expired in the same drainage interval. */
 fake_ms+=50;
 r2_timing_event(R2_TIMING_HT1_PERMISSION_EXPIRED,0,2,0,0,0);
 const struct r2_radio_rx_stats baseline={.armed=13,.completed=UINT32_MAX,.aborted=1,.bad_crc=4};
 const struct r2_radio_rx_stats current={.armed=17,.completed=UINT32_MAX,.no_done=1,
     .no_address=1,.bad_crc=5,.malformed=1,.overflow=2};
 const unsigned radio=ht1_timing_gap_radio(&current,&baseline);
 assert(radio==(HT1_GAP_WINDOW|HT1_GAP_NO_DONE|HT1_GAP_NO_ADDRESS|
                HT1_GAP_BAD_CRC|HT1_GAP_MALFORMED|HT1_GAP_OVERFLOW));
 assert(ht1_timing_gap_radio(&baseline,&baseline)==0);
 const uint32_t flags=HT1_GAP_EVIDENCE_VALID|HT1_GAP_CAPTURE|HT1_GAP_PARENT|
     HT1_GAP_ORIGINAL|HT1_GAP_FOLLOWUP|HT1_GAP_PERMISSION|radio;
 r2_timing_event(R2_TIMING_HOLDOVER_EXPIRE,0,2,1,0,flags);
 assert(records[(produced-1)%R2_TIMING_EVENT_CAPACITY].b==flags);
 s.relay.holdover_expiries++;
 s.follower_clock_valid=s.precision.map_valid=false;
 d=diagnostic_sample(&s);
 assert(d.state==HT1_TIMING_LOST&&d.last_cause==HT1_TIMING_CORRECTIONS);
 assert(d.losses==1&&!d.unknown_losses&&d.external_losses==1);
 assert(d.last_loss_ms==(uint64_t)fake_ms&&!d.last_duration_ms&&d.correction_gaps==1);
 assert(d.last_gap_flags==flags);
 fake_ms+=400;
 assert(diagnostic_sample(&s).losses==1);
 s.follower_clock_valid=s.precision.map_valid=true;
 d=diagnostic_sample(&s);
 assert(d.last_duration_ms==400&&d.state==HT1_TIMING_LIVE);

 /* Expiry and recovery between polls cannot replace the prior loss evidence. */
 r2_timing_event(R2_TIMING_HOLDOVER_EXPIRE,0,2,2,0,HT1_GAP_EVIDENCE_VALID|HT1_GAP_QUEUED);
 s.relay.holdover_expiries++;
 for(unsigned i=0;i<R2_TIMING_EVENT_CAPACITY;i++)r2_timing_event(R2_TIMING_HEARTBEAT,0,2,0,0,0);
 d=diagnostic_sample(&s);
 assert(d.last_gap_flags==flags&&d.losses==1&&d.correction_gaps==2);

 r2_timing_event(R2_TIMING_SYNC_TERM,0x16,2,1,0,0);
 assert(diagnostic_sample(&s).sync_losses==0);
 r2_timing_event(R2_TIMING_SYNC_TERM,0x1f,2,0,0,0);
 assert(diagnostic_sample(&s).sync_losses==0);
 r2_timing_event(R2_TIMING_SYNC_TERM,0x1f,2,1,0,0);
 fake_ms+=200;
 s.relay.sync_active=s.follower_clock_valid=s.precision.map_valid=false;
 d=diagnostic_sample(&s);
 assert(d.last_cause==HT1_TIMING_SYNC_LOST&&d.external_losses==2&&d.sync_losses==1);
 assert(!d.last_gap_flags);
 s.profile_pending=true;
 assert(diagnostic_sample(&s).state==HT1_TIMING_WAITING);
 s.profile_pending=s.profile_rc=false;
 s.serving=s.source_eligible=true;
 d=diagnostic_sample(&s);
 assert(d.path==HT1_TIMING_GNSS&&d.losses==2);

 r2_timing_event(R2_TIMING_OWNER_FAULT,-EIO,2,0x98765432,0,0);
 s.error=-EIO;
 d=diagnostic_sample(&s);
 assert(d.internal_faults==1&&d.last_fault_code==0x98765432&&d.last_cause==HT1_TIMING_INTERNAL);
 assert(d.internal_losses==1&&d.losses==3);
 assert(diagnostic_sample(&s).internal_faults==1);
 ht1_diag.renewal_failures=UINT16_MAX;
 r2_timing_event(R2_TIMING_HT1_CONTROL_TIMEOUT,-ETIMEDOUT,2,1,0,0);
 assert(diagnostic_sample(&s).renewal_failures==UINT16_MAX);
 char json[512];
 assert(r2_timing_json(json,sizeof json,1,produced)>0);
 assert(strstr(json,TIMING_PREFIX "2,2,5,")&&strstr(json,",65535,1,2557891634,1,0,0]}"));

 s.error=0;
 s.profile_rc=true;
 s.serving=s.source_eligible=false;
 s.follower_clock_valid=s.precision.map_valid=s.relay.sync_active=true;
 assert(diagnostic_sample(&s).state==HT1_TIMING_LIVE);
 fake_ms+=20;
 unsigned before_roam=produced;
 HT1_TIMING_ROAM_OBSERVE(0,2,true);
 HT1_TIMING_ROAM_OBSERVE(2,2,true);
 assert(produced==before_roam);
 HT1_TIMING_ROAM_OBSERVE(UINT64_C(0x1234567800000002),3,true);
 unsigned slot=(produced-1)%R2_TIMING_EVENT_CAPACITY;
 assert(produced==before_roam+1&&kinds[slot]==R2_TIMING_HT1_ROAM);
 assert(records[slot].peer==3&&records[slot].detail==1&&records[slot].a==2&&records[slot].b==0x12345678);
 r2_timing_event(R2_TIMING_PARENT,0,3,1,0,0);
 /* A pre-switch live status may still be published when the event arrives. */
 --fake_ms;
 assert(diagnostic_sample(&s).state==HT1_TIMING_LIVE);
 fake_ms+=21;
 s.follower_clock_valid=s.precision.map_valid=false;
 d=diagnostic_sample(&s);
 assert(d.last_cause==HT1_TIMING_ROAM&&d.external_losses==3&&d.losses==4);
 assert(d.last_roam_ms==(uint64_t)(fake_ms-20)&&!d.last_gap_flags);
 assert(r2_timing_json(json,sizeof json,1,produced)>0&&strstr(json,TIMING_PREFIX "2,1,8,"));

 s.follower_clock_valid=s.precision.map_valid=true;
 assert(diagnostic_sample(&s).state==HT1_TIMING_LIVE);
 fake_ms+=20;
 r2_timing_event(R2_TIMING_HT1_PERMISSION_EXPIRED,0,3,0,0,0);
 s.follower_clock_valid=s.precision.map_valid=false;
 d=diagnostic_sample(&s);
 assert(d.last_cause==HT1_TIMING_RENEWAL&&d.external_losses==4&&d.losses==5);
 fake_ms+=50;
 r2_timing_event(R2_TIMING_HT1_ROAM,0,2,0,3,0);
 d=diagnostic_sample(&s);
 assert(d.last_roam_ms==(uint64_t)fake_ms&&d.last_cause==HT1_TIMING_RENEWAL&&d.losses==5);

 s.follower_clock_valid=s.precision.map_valid=true;
 assert(diagnostic_sample(&s).state==HT1_TIMING_LIVE);
 s.follower_clock_valid=s.precision.map_valid=false;
 d=diagnostic_sample(&s);
 assert(d.last_cause==HT1_TIMING_UNEXPLAINED&&d.unknown_losses==1&&d.losses==6);
 assert(d.external_losses==4&&d.internal_losses==1);
 puts("PASS HT1 timing diagnostics: observed cause, duration, counters, saturation and USB packet");
}
#endif
int main(void){
 for(uint64_t n=0;n<81*17;n++){
  struct rc_admission_scan scan=rc_admission_scan(n);
  assert(scan.interval>=80&&scan.interval<=160&&scan.window>=16&&scan.window<=32&&scan.window<scan.interval);
 }
 assert(rc_admission_interval(false,false)==6&&rc_admission_interval(false,true)==6);
 assert(rc_admission_interval(true,false)==6&&rc_admission_interval(true,true)==16);
 char json[512];
 assert(r2_timing_json(json,sizeof json,1,0)>0&&strstr(json,"\"found\":false"));
 fake_ms=(INT64_C(1)<<33)+15;
 r2_timing_event(R2_TIMING_SYNC_TERM,8,2,1,3,4);
 assert(r2_timing_json(json,sizeof json,1,0)>0&&strstr(json,"\"ms\":8589934607")&&strstr(json,"\"result\":8"));
 blocked=true;r2_timing_console(1,(uint64_t)fake_ms);assert(!notes&&!stream_cursor);
 fake_ms+=100;blocked=false;r2_timing_console(1,(uint64_t)fake_ms);assert(notes==1&&stream_cursor==1&&strstr(note,"#R2_TIMING {"));
 r2_timing_console(1,(uint64_t)fake_ms);assert(notes==1);
 for(unsigned i=0;i<40;i++)r2_timing_event(R2_TIMING_RC_ERROR,-ENOTCONN,UINT64_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX);
 char first[40],missed[40];snprintf(first,sizeof first,"\"sequence\":%u",42-R2_TIMING_EVENT_CAPACITY);
 snprintf(missed,sizeof missed,"\"missed\":%u",41-R2_TIMING_EVENT_CAPACITY);
 assert(r2_timing_json(json,sizeof json,1,0)>0&&strstr(json,first)&&strstr(json,missed));
 assert(r2_timing_json(json,sizeof json,1,41)>0&&strstr(json,"\"found\":false"));
 assert(r2_timing_json(json,30,1,0)==-ENOSPC);
 /* States include long established connections: no acquisition-only gate. */
 struct r2_service_status s={.active=true,.profile_rc=true,.root_boot=7,.source_epoch=1};
 s.identities[0]=2;s.relay.sync_active=true;s.precision.map_valid=s.precision.locked=true;
 r2_timing_sample(&s,(uint64_t)fake_ms);unsigned before=produced;
 r2_timing_sample(&s,(uint64_t)fake_ms+29999);assert(produced==before);
 fake_ms+=30000;r2_timing_sample(&s,(uint64_t)fake_ms);assert(produced==before+1&&kinds[(produced-1)%R2_TIMING_EVENT_CAPACITY]==R2_TIMING_HEARTBEAT);
 s.precision.locked=false;r2_timing_sample(&s,(uint64_t)fake_ms+1);assert(produced==before+2);
 s.precision.locked=true;r2_timing_sample(&s,(uint64_t)fake_ms+2);assert(produced==before+3);
 s.root_boot=8;r2_timing_sample(&s,(uint64_t)fake_ms+3);assert(produced==before+4);
 s.profile_rc=false;s.gm_capable=s.hot_ready=true;s.hot_refusal=7;
 before=produced;r2_timing_sample(&s,(uint64_t)fake_ms+4);assert(produced==before+2);
 assert(kinds[(produced-2)%R2_TIMING_EVENT_CAPACITY]==R2_TIMING_HOT);
 s.hot_ready=false;s.hot_withdrawals=1;s.hot_withdrawal_reason=3;
 before=produced;r2_timing_sample(&s,(uint64_t)fake_ms+5);assert(produced==before+2);
 assert(records[(produced-2)%R2_TIMING_EVENT_CAPACITY].result==3&&records[(produced-2)%R2_TIMING_EVENT_CAPACITY].b==1);
 /* Sticky attempt evidence survives actual ring overrun, without increasing
  * record RAM. Frame the maximal reply through the real CRC formatter. */
 struct r2_init_diag baseline;r2_init_diag_snapshot(&baseline);
 const uint8_t address[6]={1,2,3,4,5,0xc6};r2_init_diag_target(address,1,2);
 r2_init_diag_aux_rsp(true,true,false);r2_init_diag_emit(UINT64_MAX,INT32_MIN,&baseline);
 char sticky[1024]="{}",again[1024]="{}";int sticky_n=r2_init_diag_append(sticky,sizeof sticky,2);assert(sticky_n>0);
 for(unsigned i=0;i<R2_TIMING_EVENT_CAPACITY*4;i++)r2_timing_event(1,0,0,0,0,0);
 assert(r2_init_diag_append(again,sizeof again,2)==sticky_n&&!strcmp(sticky,again));
 char wide[2977],frame[3072];memset(wide,'x',2070);memcpy(wide,"{\"padding\":\"",12);wide[2068]='\"';wide[2069]='}';wide[2070]=0;
 for(unsigned i=0;i<R2_INIT_COUNTERS;i++)state.count[i]=UINT32_MAX;
 memset(&baseline,0,sizeof baseline);r2_init_diag_emit(UINT64_MAX,INT32_MIN,&baseline);
 int wide_n=r2_init_diag_append(wide,sizeof wide,2070);assert(wide_n>2070&&wide_n<2976);
 int frame_n=r2_frame(frame,sizeof frame,UINT32_MAX,UINT32_MAX,wide);assert(frame_n>wide_n&&frame_n<3072);
 unsigned request,sequence,size,crc;assert(sscanf(frame,"R2 %x %x %u %x",&request,&sequence,&size,&crc)==4);
 const char *payload=strchr(frame,'\n')+1;assert(size==(unsigned)wide_n&&!memcmp(payload,wide,size)&&r2_crc32(payload,size)==crc);
 /* A source155 terminal snapshot appends details25..31 once, using seven
  * existing slots. At a full ring it evicts exactly seven, three more than154. */
 unsigned first_fault_sequence=produced+1;
 for(unsigned d=25;d<=31;d++)r2_timing_event(R2_TIMING_GM_CONTROL,0,7,d,8,9);
 assert(produced==first_fault_sequence+6);
 for(unsigned d=25;d<=31;d++)assert(records[(first_fault_sequence+d-26)%R2_TIMING_EVENT_CAPACITY].detail==d);
 assert(r2_timing_json(json,sizeof json,1,first_fault_sequence-1)>0&&strstr(json,"\"detail\":25"));
#ifdef R2_TIMING_DIAGNOSTICS
 diagnostic_test();
#endif
 /* Do not alias a new record to an old cursor after sequence exhaustion. */
 produced=UINT32_MAX-2;
 r2_timing_event(1,0,0,0,0,0);
 assert(r2_timing_json(json,sizeof json,1,UINT32_MAX-2)>0&&strstr(json,"\"sequence\":4294967294"));
 r2_timing_event(1,0,0,0,0,0);
 assert(r2_timing_json(json,sizeof json,1,UINT32_MAX-1)>0&&strstr(json,"\"sequence\":4294967295"));
 r2_timing_event(1,INT_MIN,UINT64_MAX,UINT32_MAX,UINT32_MAX,UINT32_MAX);assert(produced==UINT32_MAX&&exhausted==1);
 assert(r2_timing_json(json,sizeof json,UINT64_MAX,UINT32_MAX)>0&&strstr(json,"\"exhausted\":1"));
 puts("PASS timing events: boot/cursor binding, overwrite gaps, 64-bit uptime, backpressure, heartbeat, established lock loss/recovery, scope change, exhaustion");
}
