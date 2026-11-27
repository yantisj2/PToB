// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
namespace v12 {struct ConsoleFrame;}
void watch_lora_shadow_diagnostics(v12::ConsoleFrame&);
extern "C" {
#endif
// Worker-owned history timestamps in boot-monotonic microseconds. UINT64_MAX
// denotes no admitted full META yet; fit_us is the scored observation's time.
struct watch_lora_history_evidence {uint64_t first_meta_us,fit_us;};
struct watch_lora_history_evidence watch_lora_history_evidence_read(void);
// Registered once before the worker processes packets; authenticated schedule input only.
typedef void (*watch_lora_shadow_observer)(uint8_t,const uint8_t*,uint64_t,uint32_t,uint64_t,uint64_t,bool);
void watch_lora_shadow_set_observer(watch_lora_shadow_observer);
#ifdef __cplusplus
}
struct n30_lora_view;
watch_lora_history_evidence watch_lora_history_snapshot(n30_lora_view&);
#endif
