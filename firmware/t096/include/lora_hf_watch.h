/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

enum hf_event { HF_SAMPLE, HF_PAIR_STALL, HF_CONFIG_LOST, HF_TERMINAL };
struct hf_sample {
 uint64_t ms;
 uint32_t reason,flags,generation,stream,cursor,serial,pair_age_ms;
 uint32_t packets[3],owner[10],radio[13],fault[16];
};
void r2_hf_init(uint64_t factory,uint64_t boot);
void r2_hf_save(struct hf_sample *sample);
int r2_hf_json(char *out,size_t capacity,int result);
