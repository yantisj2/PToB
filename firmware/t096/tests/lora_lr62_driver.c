/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#define LP_PROFILE_IMPLEMENTATION
#define main original_main
#include "lora_hw_test.c"
#undef main
uint32_t lp_radio_setting;
int main(void){
 assert(!r2_lora_hw_start(4,false));
 for(unsigned i=0;i<128;i++){
  bool meta=!(i%2);
  unsigned c=meta?0:i/2;
  assert(!r2_lora_hw_passive_configure(meta?R2_LORA_DTS:R2_LORA_FHSS,c));
  uint64_t hz=meta?922400000:902400000+c*400000;
  uint32_t expected=(uint32_t)((hz*((uint64_t)1<<25)+16000000)/32000000);
  uint32_t actual=0;
  for(unsigned j=0;j<4;j++)actual=(actual<<8)|configured_frequency[j];
  assert(actual==expected&&configured_modulation[0]==(meta?11:8));
  assert(configured_modulation[1]==(meta?6:3)&&configured_modulation[2]==(meta?4:1)&&!configured_modulation[3]);
  assert(r2_lora_hw_budget_us(24)==(meta?0:252688)&&r2_lora_hw_budget_us(32)==(meta?0:293648));
  assert(r2_lora_hw_budget_us(112)==(meta?797456:0)&&!r2_lora_hw_budget_us(28));
  regs[0x0889]=0xa1;
  assert(!r2_lora_hw_prepare(payload,meta?112:24,5));
  assert(regs[0x0889]==(meta?0xa1:0xa5));
 }
 puts("PASS LR62 SX1262 frequency, modem, airtime and TxModulation");
}
