// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Jonathan Yantis.
#pragma once
#include "lora_view.h"
#include "lora_policy.hpp"
#include "bounded_log.hpp"
void n30_lora_control(bool ble_locked,uint64_t sampled_us,bool allowed,bool ble_parked=false);
bool n30_lora_mode(n30::LoRaMode);
#ifdef R2_LORA_DUAL_PROFILE
bool n30_lora_profile(unsigned schedule,bool scan=false);
#endif
bool n30_lora_cycle();
bool n30_lora_hold60(uint64_t request_id);
bool n30_lora_configured();
// Operating errors remain visible separately from actual retirement failure.
bool n30_lora_cleanup_fault();
void n30_lora_snapshot(n30_lora_view&);
void n30_lora_diagnostics(v12::ConsoleFrame&);
#ifdef PTOB_N30_RC9_SERVER
namespace v12::rc9 {struct Time;}
bool n30_rc9_lora_snapshot(v12::rc9::Time&);
#endif
