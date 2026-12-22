// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// P1 Standard BLE has no LoRa task, radio pins or clock samples.
#include "native_lora.hpp"
#include "n30_lora.hpp"

#if !defined(PTOB_N30_STANDARD_BLE) || defined(PTOB_RC9) || defined(PTOB_N30_RC9_SERVER) || defined(V12_R2_RC7_TX_ESTIMATE_LAB) || defined(PTOB_N30_LORA_RX_ONLY)
#error "Incompatible N30 Standard BLE configuration"
#endif

namespace v12 {
bool lora_start_worker(){return true;}
bool lora_request(bool enable,uint32_t){return !enable;}
LoRaStatus lora_status(){return {};}
}

void n30_lora_control(bool,uint64_t,bool,bool){}
bool n30_lora_mode(n30::LoRaMode){return false;}
bool n30_lora_cycle(){return false;}
bool n30_lora_hold60(uint64_t){return false;}
bool n30_lora_configured(){return false;}
bool n30_lora_cleanup_fault(){return false;}
void n30_lora_snapshot(n30_lora_view& view){view={};}
void n30_lora_diagnostics(v12::ConsoleFrame& frame){frame.format("N30_LORA disabled=1\n");}
