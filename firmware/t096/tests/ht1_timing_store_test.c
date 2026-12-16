/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "ht1_timing_store.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>

static uint8_t page[HT1_TIMING_STORE_BYTES];
static uint64_t now_ms;
static unsigned writes;
static unsigned fail_at=UINT32_MAX;
static bool fail_read;
static int read_page(void *context,unsigned at,void *out,size_t n)
{
 (void)context;
 assert(at+n<=sizeof page);
 if(fail_read)return -EIO;
 memcpy(out,page+at,n);
 return 0;
}
static int write_page(void *context,unsigned at,const void *source,size_t n)
{
 (void)context;
 assert(at+n<=sizeof page);
 assert((at%64==0&&n==60)||(at%64==60&&n==4));
 ++writes;
 if(at==fail_at)return -EIO;
 const uint8_t *bytes=source;
 for(size_t i=0;i<n;i++){
  assert(!(bytes[i]&~page[at+i]));
  page[at+i]&=bytes[i];
 }
 return 0;
}
static uint64_t now(void *context){(void)context;return now_ms;}

int main(void)
{
 const struct ht1_timing_store_io io={NULL,read_page,write_page,now};
 memset(page,0xff,sizeof page);
 now_ms=9000000000;
 struct ht1_timing_store store;
 struct ht1_timing_checkpoint prior;
 assert(ht1_timing_store_open(&store,&io,1,now_ms+5,&prior)==-ENOENT);
 struct ht1_timing_diag d={0};
 assert(ht1_timing_store_poll(&store,&io,42,&d,now_ms+5)==-EALREADY&&!writes);
 d=(struct ht1_timing_diag){
   .last_loss_ms=now_ms-450,.last_duration_ms=430,.last_fault_code=UINT32_MAX,
   .losses=3,.unknown_losses=1,.external_losses=1,.internal_losses=1,.correction_gaps=1,
   .sync_losses=1,.admission_failures=3,.renewal_failures=2,.internal_faults=1,
   .permission_expiries=2,.state=HT1_TIMING_LIVE,.last_cause=HT1_TIMING_INTERNAL,
   .path=HT1_TIMING_BLE,
   .last_gap_flags=HT1_GAP_EVIDENCE_VALID|HT1_GAP_WINDOW|HT1_GAP_PARENT};
 assert(!ht1_timing_store_poll(&store,&io,42,&d,now_ms+5));
 assert(writes==2&&store.saved==1);
 assert(ht1_timing_store_poll(&store,&io,42,&d,now_ms+5)==-EALREADY);
 ++d.admission_failures;
 assert(ht1_timing_store_poll(&store,&io,42,&d,now_ms+5)==-EAGAIN);
 assert(ht1_timing_store_poll(&store,&io,42,&d,now_ms+5)==-EAGAIN);
 assert(writes==2&&store.coalesced==1);
 now_ms+=HT1_TIMING_STORE_INTERVAL_MS;
 fail_at=124; /* Body written, commit interrupted. */
 assert(ht1_timing_store_poll(&store,&io,42,&d,now_ms+5)==-EIO);
 assert(writes==4&&store.failed==1);
 assert(!ht1_timing_store_open(&store,&io,1,now_ms+5,&prior));
 assert(prior.generation==1&&prior.boot==42&&prior.diag.admission_failures==3);
 assert(prior.diag.last_loss_ms==d.last_loss_ms&&prior.diag.last_fault_code==UINT32_MAX);
 assert(prior.diag.last_gap_flags==d.last_gap_flags&&prior.diag.state==d.state&&
        prior.diag.last_cause==d.last_cause&&prior.diag.path==d.path);
 assert(prior.diag.permission_expiries==d.permission_expiries&&store.next==2);
 assert(ht1_timing_store_poll(&store,&io,43,&d,now_ms+5)==-EAGAIN);
 now_ms+=HT1_TIMING_STORE_INTERVAL_MS;
 d.last_cause=HT1_TIMING_ROAM;
 assert(!ht1_timing_store_poll(&store,&io,43,&d,now_ms+5)&&writes==6);
 assert(!ht1_timing_store_open(&store,&io,1,now_ms+5,&prior));
 assert(prior.boot==43&&prior.diag.admission_failures==4&&prior.diag.last_cause==HT1_TIMING_ROAM);
 page[128+16]^=1; /* A committed but corrupt record cannot replace older evidence. */
 assert(!ht1_timing_store_open(&store,&io,1,now_ms+5,&prior));
 assert(prior.boot==42&&store.next==3);
 assert(ht1_timing_store_open(&store,&io,2,now_ms+5,&prior)==-ENOENT);
 assert(!prior.boot&&store.next==3);
 assert(ht1_timing_store_poll(&store,&io,43,&d,now_ms)==-ETIMEDOUT&&writes==6);
 assert(!ht1_timing_store_poll(&store,&io,43,&d,now_ms+5));
 assert(!ht1_timing_store_open(&store,&io,1,now_ms+5,&prior)&&prior.boot==42);
 assert(!ht1_timing_store_open(&store,&io,2,now_ms+5,&prior)&&prior.boot==43);
 page[sizeof page-1]=0;
 assert(!ht1_timing_store_open(&store,&io,2,now_ms+5,&prior)&&store.next==64);
 ++d.losses;
 assert(ht1_timing_store_poll(&store,&io,43,&d,now_ms+5)==-ENOSPC&&writes==8);
 fail_read=true;
 assert(ht1_timing_store_open(&store,&io,2,now_ms+5,&prior)==-EIO&&!store.ready);
 assert(ht1_timing_store_poll(&store,&io,43,&d,now_ms+5)==-EINVAL&&writes==8);
 puts("PASS HT1 checkpoints: readback, torn commit, CRC, reboot, generation, cooldown and page capacity");
}
