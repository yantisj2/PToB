/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "ht1_timing_diag.h"

#define HT1_TIMING_STORE_BYTES 4096u
#define HT1_TIMING_STORE_RECORD_BYTES 64u
#define HT1_TIMING_STORE_INTERVAL_MS 900000u

/* For an explicitly commissioned single-purpose page. Callers serialize
 * access and provide an independently bounded, radio-safe read/write owner.
 * Offsets are relative to that page. No erase or address selection exists. */
struct ht1_timing_store_io {
 void *context;
 int (*read)(void *context,unsigned offset,void *bytes,size_t count);
 int (*write)(void *context,unsigned offset,const void *bytes,size_t count);
 uint64_t (*now)(void *context);
};
struct ht1_timing_checkpoint {
 uint64_t generation,boot;
 struct ht1_timing_diag diag;
};
struct ht1_timing_store {
 uint64_t generation,next_attempt;
 uint32_t offered_crc,saved_crc;
 uint16_t saved,coalesced,failed;
 uint8_t next;
 bool ready,have_offer,have_saved;
};

/* Generation is a nonzero installation identifier bound by the installer
 * to the exact image. It must survive reboot and change on a new flash.
 * -ENOENT opens an empty generation; a read error leaves the store closed.
 * Saved uptime belongs to checkpoint.boot, and must never be presented as an
 * elapsed interval in a different boot. */
int ht1_timing_store_open(struct ht1_timing_store *,const struct ht1_timing_store_io *,
                          uint64_t generation,uint64_t deadline,struct ht1_timing_checkpoint *prior);
/* 0 means verified append. -EALREADY means no relevant change, -EAGAIN means
 * throttled, and -ENOSPC requires reviewed off-device archival/maintenance. */
int ht1_timing_store_poll(struct ht1_timing_store *,const struct ht1_timing_store_io *,
                          uint64_t boot,const struct ht1_timing_diag *,uint64_t deadline);
