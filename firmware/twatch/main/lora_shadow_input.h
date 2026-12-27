// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <stdint.h>
#include "lora_holdover.h"
#include <stdbool.h>
#ifdef __cplusplus
namespace v12 {struct ConsoleFrame;}
void watch_lora_shadow_diagnostics(v12::ConsoleFrame&);
extern "C" {
#endif
// Worker-owned history timestamps in boot-monotonic microseconds. UINT64_MAX
// denotes no admitted full META yet; fit_us is the scored observation's time.
// A zero lock start means there is no current uninterrupted pair stream.
struct watch_lora_history_evidence {uint64_t first_meta_us,fit_us,lock_since_us,lock_until_us;struct lor_hold_view p95,p99;uint8_t beat_s;};
struct watch_lora_history_evidence watch_lora_history_evidence_read(void);
// Registered once before the worker processes packets; authenticated schedule input only.
typedef void (*watch_lora_shadow_observer)(uint8_t,const uint8_t*,uint64_t,uint32_t,uint64_t,uint64_t,bool);
void watch_lora_shadow_set_observer(watch_lora_shadow_observer);
#ifdef __cplusplus
}
struct n30_lora_view;
watch_lora_history_evidence watch_lora_history_snapshot(n30_lora_view&);
#endif
