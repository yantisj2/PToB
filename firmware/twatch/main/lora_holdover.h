// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <stdbool.h>
#include <stdint.h>

// W12HoldoverHorizon / EmpiricalHoldover sampled prefix test, adapted to
// 16 MHz LoRa captures. Each bin retains the latest 128 outcomes. Unknown
// witnesses count against a pass, but cannot establish a threshold crossing.
enum lor_outcome { LorPass=1,LorFail,LorUnknown };
struct lor_bin {uint8_t packed[32],head,n,bad,unknown;};
static inline void lor_add(struct lor_bin *b,enum lor_outcome outcome){
 const unsigned byte=b->head/4,shift=(b->head%4)*2;
 const unsigned old=(b->packed[byte]>>shift)&3;
 if(b->n==128){
  if(old!=LorPass)--b->bad;
  if(old==LorUnknown)--b->unknown;
 }else ++b->n;
 b->packed[byte]=(b->packed[byte]&~(3u<<shift))|((unsigned)outcome<<shift);
 b->head=(b->head+1)%128;
 if(outcome!=LorPass)++b->bad;
 if(outcome==LorUnknown)++b->unknown;
}
static inline enum lor_outcome lor_result(const struct lor_bin *b,unsigned percentile){
 if(b->n-b->unknown<100)return LorUnknown;
 const unsigned budget=(100-percentile)*b->n;
 if(100u*b->bad<=budget)return LorPass;
 return 100u*(b->bad-b->unknown)>budget?LorFail:LorUnknown;
}
struct lor_hold_view {
 uint8_t seconds,trials,bad,unknown;
 bool ready,lower;
};
