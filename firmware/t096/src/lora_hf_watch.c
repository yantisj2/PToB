/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "lora_hf_watch.h"
#include "lora_hw.h"
#include "lora_watchdog.h"
#include "bounded_json.h"
#include "core.h"
#include <string.h>
#ifdef __ZEPHYR__
#include "build_identity.h"
#include <zephyr/kernel.h>
#else
#define __noinit
#define R2_WATCHDOG_BINDING "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef"
#endif

/* Only diagnostics cross reset. The main loop owns the periodic/terminal
 * sample, the radio worker owns the incident. Publish CRC before magic.
 * A preempted or torn update may be unavailable, never an input to TX. */
struct hf_record {
 uint64_t factory,boot;
 char binding[64];
 struct hf_sample data;
 uint32_t crc,magic;
};
#define HF_MAGIC UINT32_C(0x48465431)
_Static_assert(sizeof(struct hf_record)==296,"HF retained observation size");
static struct hf_record hf_records[2] __noinit;
static struct hf_sample previous_sample;
static uint64_t device,current_boot,previous_boot;
static uint32_t recoveries;

static bool valid(const struct hf_record *r){
 return __atomic_load_n(&r->magic,__ATOMIC_ACQUIRE)==HF_MAGIC&&device&&r->factory==device&&r->boot&&
  !memcmp(r->binding,R2_WATCHDOG_BINDING,64)&&
  r->crc==r2_crc32(r,offsetof(struct hf_record,crc));
}
void r2_hf_init(uint64_t factory,uint64_t boot){
 device=factory;current_boot=boot;recoveries=0;
 const struct hf_record *last=&hf_records[0];
 previous_boot=valid(last)&&last->boot!=boot?last->boot:0;
 if(previous_boot)previous_sample=last->data;
}
void r2_hf_save(struct hf_sample *s){
 bool incident=s->reason==HF_PAIR_STALL||s->reason==HF_CONFIG_LOST;
 struct hf_record *r=&hf_records[incident];
 struct r2_lora_hw_diag h;
 r2_lora_hw_diag(&h);
 const struct r2_lora_watchdog_state *w=&r2_diag_scratch.lora;
 s->radio[0]=h.phase;s->radio[1]=w->stage;s->radio[2]=w->irq_status;
 s->radio[3]=h.tx_done;s->radio[4]=h.spi_error;s->radio[5]=h.cutoffs;
 s->radio[6]=h.launch_aborts;s->radio[7]=h.busy_aborts;
 s->radio[8]=r2_lora_hw_hf_status();s->radio[9]=w->closure;
 s->radio[10]=w->beat;s->radio[11]=w->stage_at;s->radio[12]=w->attempt.prepare_max_us;
 if(w->record[0]==R2_LORA_FAULT_MAGIC)memcpy(s->fault,w->record,sizeof s->fault);
 uint32_t count=__atomic_load_n(&recoveries,__ATOMIC_RELAXED);
 if(incident&&count<UINT32_MAX)__atomic_store_n(&recoveries,count+1,__ATOMIC_RELAXED);
 __atomic_store_n(&r->magic,0,__ATOMIC_RELAXED);
 __atomic_thread_fence(__ATOMIC_SEQ_CST);
 r->factory=device;r->boot=current_boot;
 memcpy(r->binding,R2_WATCHDOG_BINDING,64);
 r->data=*s;r->crc=r2_crc32(r,offsetof(struct hf_record,crc));
 __atomic_store_n(&r->magic,HF_MAGIC,__ATOMIC_RELEASE);
}
static void emit(struct r2_json *j,uint64_t boot,const struct hf_sample *s){
 if(!boot){r2_json_text(j,"null");return;}
 r2_json_format(j,"{\"boot\":\"%016llx\",\"ms\":%llu,\"reason\":%u,\"flags\":%u,\"generation\":%u,"
  "\"stream\":%u,\"cursor\":%u,\"serial\":%u,\"pair_age_ms\":%u,\"sent\":",
  (unsigned long long)boot,(unsigned long long)s->ms,s->reason,s->flags,s->generation,s->stream,s->cursor,s->serial,s->pair_age_ms);
 r2_json_u32_array(j,s->packets,3);
 r2_json_text(j,",\"owner\":");r2_json_u32_array(j,s->owner,10);
 r2_json_text(j,",\"radio\":");r2_json_u32_array(j,s->radio,13);
 r2_json_text(j,",\"fault\":");r2_json_u32_array(j,s->fault,16);
 r2_json_text(j,"}");
}
int r2_hf_json(char *out,size_t capacity,int result){
 struct r2_json j;r2_json_init(&j,out,capacity);
 r2_json_format(&j,"{\"boot\":\"%016llx\",\"result\":%d,\"hf_watch\":1,\"recoveries\":%u,\"last\":",
  (unsigned long long)current_boot,result,__atomic_load_n(&recoveries,__ATOMIC_RELAXED));
 const struct hf_record *last=&hf_records[0],*incident=&hf_records[1];
 emit(&j,valid(last)&&last->boot==current_boot?current_boot:0,&last->data);
 r2_json_text(&j,",\"previous\":");emit(&j,previous_boot,&previous_sample);
 r2_json_text(&j,",\"incident\":");emit(&j,valid(incident)?incident->boot:0,&incident->data);
 r2_json_text(&j,"}");
 return r2_json_result(&j);
}
