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
#ifndef R2_HT1
 r2_lora_hw_stop_begin(mock_us+200000);closed();
 lp_radio_setting=lp_profile_word(11,0);
 assert(!r2_lora_hw_start(6,false));
 assert(!r2_lora_hw_passive_configure(R2_LORA_FHSS,50));
 uint8_t expected[4];memcpy(expected,configured_frequency,4);
 configured_frequency[0]^=1;configured_modulation[0]=0;
 assert(!r2_lora_hw_prepare(payload,112,6));
 assert(!memcmp(expected,configured_frequency,4)&&configured_modulation[0]==5);
 mock_us=UINT32_MAX-10000u;
 assert(!r2_lora_hw_launch_before_source(6,mock_us+1000000,(mock_us+3000000)*16,7));
 mock_us+=last_budget-10000;inject(1);
 struct r2_lora_hw_event e;
 assert(r2_lora_hw_take(&e)==1&&e.kind==R2_LORA_HW_TX_DONE&&mock_us>UINT32_MAX);
 regs[0x740]=0;
 assert(r2_lora_hw_prepare(payload,112,6)==R2_LORA_HW_CONFIG_LOST);
 assert(!atomic_get(&prepared_budget)&&set_tx_commands==1);
 regs[0x740]=0x14;pins[30]=0;
 assert(r2_lora_hw_prepare(payload,112,6)==R2_LORA_HW_CONFIG_LOST);
 assert(!atomic_get(&prepared_budget)&&set_tx_commands==1);
 r2_lora_hw_stop_begin(mock_us+200000);closed();
 puts("PASS HF refresh, microsecond rollover and inhibition on sync word or power loss");
#endif
}
