// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Called in standby between packets under the RX owner's SPI lease.
static unsigned lr_programmed;
static int lr_program(unsigned target){
 const bool hop=target!=0;
 const uint64_t hz=hop?902400000u+(target-1)*400000u:922400000u;
 const uint32_t word=(hz*(UINT64_C(1)<<25)+16000000)/32000000;
 const uint8_t freq[]={uint8_t(word>>24),uint8_t(word>>16),uint8_t(word>>8),uint8_t(word)};
 const uint8_t mod[]={uint8_t(hop?8:11),uint8_t(hop?3:6),uint8_t(hop?1:4),0};
 int rc=command(0x86,freq,sizeof freq);
 if(!rc)rc=command(0x8b,mod,sizeof mod);
 if(!rc){lr_programmed=target;esp_lr_tuned(target);}
 return rc;
}
