// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
int main(){
 ptob_node.lora=1;ptob_node.lora_profile=9;
 cold();step(true);
 assert(owned.enabled&&LP_SCHEDULE==9&&!n30_lora_profile(false));
 assert(n30_lora_mode(n30::LoRaMode::KeepOff)&&!n30_lora_profile(false));
 step(true);assert(n30_lora_off_proof()==15);
 assert(n30_lora_profile(false)&&LP_SCHEDULE==8);
 expected_sf=11;force_on();assert(owned.enabled&&!failed);
 ptob_node.lora=3;
 cold();step(true);
 assert(!owned.enabled&&fake::ops.empty()&&n30_lora_off_proof()==15);
 assert(LP_SCHEDULE==9&&n30_lora_profile(false));
 force_on();assert(owned.enabled&&!failed);
}
