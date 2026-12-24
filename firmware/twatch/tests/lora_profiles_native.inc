// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
int main(){
 ptob_node.lora=1;ptob_node.lora_profile=9;
 cold();step(true);
 assert(owned.enabled&&LP_SCHEDULE==9&&!n30_lora_profile(8));
 assert(n30_lora_mode(n30::LoRaMode::KeepOff)&&!n30_lora_profile(8));
 step(true);assert(n30_lora_off_proof()==15);
 assert(n30_lora_profile(8)&&LP_SCHEDULE==8);
 expected_sf=11;force_on();assert(owned.enabled&&!failed);
 assert(!n30_lora_profile(10)&&n30_lora_mode(n30::LoRaMode::KeepOff));
 step(true);assert(!n30_lora_profile(11)&&LP_SCHEDULE==8);
 assert(n30_lora_profile(10)&&LP_SCHEDULE==10&&LP_BEAT_US==5000000);
 expected_sf=8;force_on();assert(owned.enabled&&!failed);
 assert(n30_lora_mode(n30::LoRaMode::KeepOff));step(true);
 assert(n30_lora_profile(9));expected_sf=10;force_on();assert(owned.enabled&&!failed);
 ptob_node.lora=3;ptob_node.lora_profile=10;
 cold();step(true);
 assert(!owned.enabled&&fake::ops.empty()&&n30_lora_off_proof()==15);
 assert(LP_SCHEDULE==10&&n30_lora_profile(8));expected_sf=11;
 force_on();assert(owned.enabled&&!failed);
}
