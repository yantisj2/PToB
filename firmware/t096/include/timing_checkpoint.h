/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

#define R2_TIMING_CHECKPOINT_CHUNK 0x280u
#define R2_TIMING_CHECKPOINT_SLOTS 64u
void r2_timing_checkpoint_init(uint64_t boot);
void r2_timing_checkpoint_poll(uint32_t now);
int r2_timing_checkpoint_read(unsigned slot,uint8_t bytes[64]);
int r2_timing_checkpoint_status(unsigned *free_slots);
