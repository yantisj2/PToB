/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "ht1_timing_store.h"
#include "core.h"
#include <errno.h>
#include <string.h>

enum {
 RECORD_BYTES=HT1_TIMING_STORE_RECORD_BYTES,
 SLOTS=HT1_TIMING_STORE_BYTES/RECORD_BYTES,
 CRC_AT=56, COMMIT_AT=60
};
#define COMMIT UINT32_C(0x32544448) /* "HDT2", schema 2, committed last. */
#define GAP_MASK UINT32_C(0x00ffffff)
_Static_assert(SLOTS==64,"Single-page append-only capacity");
_Static_assert(HT1_GAP_EVIDENCE_VALID<=GAP_MASK,"Checkpoint gap evidence width");

static void put(uint8_t *out,uint64_t value,unsigned bytes)
{
 for(unsigned i=0;i<bytes;i++)out[i]=(uint8_t)(value>>(8*i));
}
static uint64_t get(const uint8_t *p,unsigned bytes)
{
 uint64_t value=0;
 for(unsigned i=0;i<bytes;i++)value|=(uint64_t)p[i]<<(8*i);
 return value;
}
static bool blank(const uint8_t *p)
{
 for(unsigned i=0;i<RECORD_BYTES;i++)if(p[i]!=0xff)return false;
 return true;
}
static bool valid_io(const struct ht1_timing_store_io *io)
{return io&&io->read&&io->write&&io->now;}
static int read_within(const struct ht1_timing_store_io *io,unsigned at,void *bytes,
                       size_t count,uint64_t deadline)
{
 if(io->now(io->context)>=deadline)return -ETIMEDOUT;
 int rc=io->read(io->context,at,bytes,count);
 return rc?rc:io->now(io->context)>=deadline?-ETIMEDOUT:0;
}
static int write_within(const struct ht1_timing_store_io *io,unsigned at,const void *bytes,
                        size_t count,uint64_t deadline)
{
 if(io->now(io->context)>=deadline)return -ETIMEDOUT;
 int rc=io->write(io->context,at,bytes,count);
 return rc?rc:io->now(io->context)>=deadline?-ETIMEDOUT:0;
}
static uint32_t encode(uint8_t p[RECORD_BYTES],uint64_t generation,uint64_t boot,
                        const struct ht1_timing_diag *d)
{
 const uint16_t counts[]={d->losses,d->external_losses,d->internal_losses,d->unknown_losses,
     d->correction_gaps,d->sync_losses,d->admission_failures,d->renewal_failures,
     d->internal_faults,d->permission_expiries};
 put(p,generation,8);put(p+8,boot,8);put(p+16,d->last_loss_ms,8);
 put(p+24,d->last_duration_ms,4);put(p+28,d->last_fault_code,4);
 for(unsigned i=0;i<sizeof counts/sizeof counts[0];i++)put(p+32+2*i,counts[i],2);
 /* The roam cause uses the formerly reserved high bit. */
 p[52]=(uint8_t)(d->state|((d->last_cause&7u)<<2)|(d->path<<5)|((d->last_cause&8u)<<4));
 put(p+53,d->last_gap_flags,3);
 uint32_t crc=r2_crc32(p,CRC_AT);
 put(p+CRC_AT,crc,4);put(p+COMMIT_AT,COMMIT,4);
 return crc;
}
static bool decode(const uint8_t p[RECORD_BYTES],uint64_t generation,
                   struct ht1_timing_checkpoint *out)
{
 unsigned state=p[52]&3u,cause=((p[52]>>2)&7u)|((p[52]>>4)&8u),path=(p[52]>>5)&3u;
 if(get(p+COMMIT_AT,4)!=COMMIT||get(p,8)!=generation||!get(p+8,8)||
    state>HT1_TIMING_LOST||cause>HT1_TIMING_ROAM||path>HT1_TIMING_GNSS||
    get(p+CRC_AT,4)!=r2_crc32(p,CRC_AT))return false;
 *out=(struct ht1_timing_checkpoint){.generation=generation,.boot=get(p+8,8),.diag={
   .last_loss_ms=get(p+16,8),.last_duration_ms=(uint32_t)get(p+24,4),
   .last_fault_code=(uint32_t)get(p+28,4),.losses=(uint16_t)get(p+32,2),
   .external_losses=(uint16_t)get(p+34,2),.internal_losses=(uint16_t)get(p+36,2),
   .unknown_losses=(uint16_t)get(p+38,2),.correction_gaps=(uint16_t)get(p+40,2),
   .sync_losses=(uint16_t)get(p+42,2),.admission_failures=(uint16_t)get(p+44,2),
   .renewal_failures=(uint16_t)get(p+46,2),.internal_faults=(uint16_t)get(p+48,2),
   .permission_expiries=(uint16_t)get(p+50,2),.state=state,.last_cause=cause,.path=path,
   .last_gap_flags=(uint32_t)get(p+53,3)}};
 return true;
}
static void increment(uint16_t *value){if(*value<UINT16_MAX)++*value;}
static uint64_t next_attempt(uint64_t now)
{
 return now>UINT64_MAX-HT1_TIMING_STORE_INTERVAL_MS?
     UINT64_MAX:now+HT1_TIMING_STORE_INTERVAL_MS;
}

int ht1_timing_store_open(struct ht1_timing_store *s,const struct ht1_timing_store_io *io,
                         uint64_t generation,uint64_t deadline,struct ht1_timing_checkpoint *prior)
{
 if(!s)return -EINVAL;
 *s=(struct ht1_timing_store){0};
 if(!valid_io(io)||!generation||!prior)return -EINVAL;
 *prior=(struct ht1_timing_checkpoint){0};
 uint8_t record[RECORD_BYTES] __attribute__((aligned(4)));
 for(unsigned slot=0;slot<SLOTS;slot++){
  int rc=read_within(io,slot*RECORD_BYTES,record,sizeof record,deadline);
  if(rc){*prior=(struct ht1_timing_checkpoint){0};return rc;}
  if(blank(record))continue;
  s->next=(uint8_t)(slot+1);
  if(decode(record,generation,prior)){
   s->have_saved=true;
   s->saved_crc=(uint32_t)get(record+CRC_AT,4);
  }
 }
 s->generation=generation;
 if(s->have_saved)s->next_attempt=next_attempt(io->now(io->context));
 s->ready=true;
 return s->have_saved?0:-ENOENT;
}
int ht1_timing_store_poll(struct ht1_timing_store *s,const struct ht1_timing_store_io *io,
                         uint64_t boot,const struct ht1_timing_diag *d,uint64_t deadline)
{
 if(!s||!s->ready||!valid_io(io)||!boot||!d||d->state>HT1_TIMING_LOST||
    d->last_cause>HT1_TIMING_ROAM||d->path>HT1_TIMING_GNSS||
    (d->last_gap_flags&~GAP_MASK))return -EINVAL;
 if(!(d->losses||d->internal_faults||d->correction_gaps||d->sync_losses||
      d->admission_failures||d->renewal_failures||d->permission_expiries))return -EALREADY;
 uint8_t p[RECORD_BYTES] __attribute__((aligned(4)));
 uint8_t observed[RECORD_BYTES];
 uint32_t crc=encode(p,s->generation,boot,d);
 if(s->have_saved&&crc==s->saved_crc)return -EALREADY;
 if(s->next>=SLOTS)return -ENOSPC;
 uint64_t now=io->now(io->context);
 if(now<s->next_attempt){
  if(!s->have_offer||crc!=s->offered_crc)increment(&s->coalesced);
  s->offered_crc=crc;s->have_offer=true;
  return -EAGAIN;
 }
 if(now>=deadline)return -ETIMEDOUT;
 s->next_attempt=next_attempt(now);
 s->offered_crc=crc;s->have_offer=true;
 unsigned at=s->next*RECORD_BYTES;
 int rc=read_within(io,at,observed,sizeof observed,deadline);
 if(!rc&&!blank(observed))rc=-EEXIST;
 /* A failed body or commit can have partially programmed a slot. Advance
  * only once a nonblank slot is observed or a write becomes possible. */
 if(!rc||rc==-EEXIST)++s->next;
 if(!rc)rc=write_within(io,at,p,COMMIT_AT,deadline);
 if(!rc)rc=read_within(io,at,observed,COMMIT_AT,deadline);
 if(!rc&&memcmp(p,observed,COMMIT_AT))rc=-EIO;
 if(!rc)rc=write_within(io,at+COMMIT_AT,p+COMMIT_AT,4,deadline);
 if(!rc)rc=read_within(io,at+COMMIT_AT,observed+COMMIT_AT,4,deadline);
 if(!rc&&memcmp(p+COMMIT_AT,observed+COMMIT_AT,4))rc=-EIO;
 if(rc){increment(&s->failed);return rc;}
 increment(&s->saved);
 s->saved_crc=crc;s->have_saved=true;
 return 0;
}
