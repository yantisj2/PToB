// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
struct esp_lora_scan esp_scan;
extern "C" unsigned esp_lr_target(uint64_t){return 0;}
extern "C" void esp_lr_tuned(unsigned target){assert(!target);}
static void advance_profile(unsigned next,unsigned sf){
 const auto old_epoch=capture_epoch;
 for(unsigned i=0;i<2000&&owned.enabled;i++)step(true,100000);
 assert(!failed&&next_profile==next&&!capture_active&&!core_generation);
 expected_sf=sf;
 step(true);assert(owned.enabled&&LP_SELECTOR==next&&capture_epoch>old_epoch);
}
int main(){
 expected_sf=5;
 ptob_node.lora=1;ptob_node.lora_profile=9;
 cold();step(true);
 assert(owned.enabled&&LP_SCHEDULE==11&&!n30_lora_profile(8));
 advance_profile(10,8);advance_profile(9,10);advance_profile(8,11);
 assert(LP_SCHEDULE==12);
 advance_profile(11,5);
 for(unsigned selected:{8u,9u,10u,11u}){
  assert(n30_lora_mode(n30::LoRaMode::KeepOff)&&!n30_lora_profile(8));
  step(true);assert(n30_lora_off_proof()==15);
  assert(!n30_lora_profile(7)&&!n30_lora_profile(12));
  assert(n30_lora_profile(selected)&&LP_SELECTOR==selected&&!profile_pinned);
  expected_sf=selected==8?11:selected==9?10:selected==10?8:5;
  force_on();assert(owned.enabled&&!failed&&LP_SELECTOR==selected&&!prefer_selected);
  // Losing a previously admitted source always restarts the HF-first search.
  esp_scan.admitted=true;
  advance_profile(11,5);
  advance_profile(10,8);advance_profile(9,10);
  if(selected>=10){
   advance_profile(11,5);advance_profile(10,8);advance_profile(9,10);
  }
  advance_profile(8,11);
  assert(!retry_fixed);
 }
 ptob_node.lora=3;ptob_node.lora_profile=10;
 cold();step(true);
 assert(!owned.enabled&&fake::ops.empty()&&n30_lora_off_proof()==15);
 assert(LP_SCHEDULE==10&&n30_lora_profile(8,true));expected_sf=11;
 force_on();assert(owned.enabled&&!failed&&LP_SCHEDULE==12);
 advance_profile(11,5);advance_profile(10,8);advance_profile(9,10);
}
