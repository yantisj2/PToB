/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "timing_checkpoint.h"
#include "ht1_timing_store.h"
#include "build_identity.h"
#include "crash_record.h"
#include <errno.h>
#include <zephyr/kernel.h>
#include <zephyr/drivers/flash.h>
#include <zephyr/sys/atomic.h>

#define CHECKPOINT_AREA DT_NODELABEL(timing_checkpoint_partition)
#define CHECKPOINT_START DT_REG_ADDR(CHECKPOINT_AREA)
#define CHECKPOINT_STARTUP_MS 60000u
_Static_assert(CHECKPOINT_START==0xe3000&&DT_REG_SIZE(CHECKPOINT_AREA)==HT1_TIMING_STORE_BYTES,
               "Exact dedicated timing page");
_Static_assert(R2_TIMING_CHECKPOINT_SLOTS*HT1_TIMING_STORE_RECORD_BYTES==HT1_TIMING_STORE_BYTES,
               "Timing readout covers the page");
static const struct device *const flash=DEVICE_DT_GET(DT_CHOSEN(zephyr_flash_controller));
extern bool nrf_flash_sync_is_required(void);
static struct ht1_timing_store store;
static uint64_t boot_id;
static uint32_t due;
static atomic_t summary;

static int read_slot(void *context,unsigned at,void *out,size_t n)
{
 (void)context;
 if(at>=HT1_TIMING_STORE_BYTES||n>HT1_TIMING_STORE_BYTES-at)return -EINVAL;
 return flash_read(flash,CHECKPOINT_START+at,out,n);
}

static int program_slot(void *context,unsigned at,const void *data,size_t n)
{
 (void)context;
 if(at>=HT1_TIMING_STORE_BYTES||n>HT1_TIMING_STORE_BYTES-at||
    !((at%64==0&&n==60)||(at%64==60&&n==4))||!nrf_flash_sync_is_required())
  return -EACCES;
 return flash_write(flash,CHECKPOINT_START+at,data,n);
}

static uint64_t uptime(void *context){(void)context;return (uint64_t)k_uptime_get();}
static const struct ht1_timing_store_io io={NULL,read_slot,program_slot,uptime};

void r2_timing_checkpoint_init(uint64_t boot)
{
 if(!boot||!device_is_ready(flash))return;
 boot_id=boot;
 due=k_uptime_get_32()+CHECKPOINT_STARTUP_MS;
 atomic_set(&summary,-EAGAIN*256);
}

/* Base-priority display worker only, outside its lock and urgent jobs. The
 * synchronized driver owns each controller slot. Decline its direct-write path. */
void r2_timing_checkpoint_poll(uint32_t now)
{
 if(!boot_id||(int32_t)(now-due)<0||!nrf_flash_sync_is_required())return;
 due=now+1000;
 const uint64_t deadline=uptime(NULL)+500;
 if(!store.ready){
  const char *binding=R2_WATCHDOG_BINDING;
  uint64_t generation=((uint64_t)r2_crash_hex32(binding)<<32)|r2_crash_hex32(binding+8);
  struct ht1_timing_checkpoint prior;
  int opened=ht1_timing_store_open(&store,&io,generation,deadline,&prior);
  unsigned free=store.ready?R2_TIMING_CHECKPOINT_SLOTS-store.next:0;
  atomic_set(&summary,(store.ready?0:opened)*256+free);
  if(!store.ready){due=now+HT1_TIMING_STORE_INTERVAL_MS;return;}
 }
 struct ht1_timing_diag diag;
 ht1_timing_diag_snapshot(&diag);
 int result=ht1_timing_store_poll(&store,&io,boot_id,&diag,deadline);
 if(result==-EAGAIN||result==-EALREADY)return;
 atomic_set(&summary,result*256+R2_TIMING_CHECKPOINT_SLOTS-store.next);
 due=now+HT1_TIMING_STORE_INTERVAL_MS;
}

int r2_timing_checkpoint_status(unsigned *free_slots)
{
 int value=atomic_get(&summary);
 *free_slots=(unsigned)value&255;
 return boot_id?value>>8:-ENODEV;
}

int r2_timing_checkpoint_read(unsigned slot,uint8_t bytes[64])
{
 if(!boot_id)return -ENODEV;
 if(slot>=R2_TIMING_CHECKPOINT_SLOTS)return -EINVAL;
 return read_slot(NULL,slot*HT1_TIMING_STORE_RECORD_BYTES,bytes,HT1_TIMING_STORE_RECORD_BYTES);
}
