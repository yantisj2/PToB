/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include <stdint.h>

/* MR observer only. Predict the mean rate for the next 15 s from two
 * adjacent interval means. Work in differences to retain sub-us precision
 * at Unix epochs. Reject gaps and abrupt changes back to the normal fit. */
static inline bool w12_mr_rate(uint64_t ticks0,uint64_t ns0,uint64_t ticks1,uint64_t ns1,
                               int32_t *out){
 if(ticks0<=160000000||ticks0>=336000000||ticks1<=160000000||ticks1>=336000000)return false;
 double a=(double)ticks0/16000000.0,b=(double)ticks1/16000000.0;
 double u=((double)ns0-62.5*ticks0)/a,v=((double)ns1-62.5*ticks1)/b;
 if(u< -50000||u>50000||v< -50000||v>50000||v-u< -250||v-u>250)return false;
 /* Damp the midpoint-to-midpoint extrapolation to limit timestamp noise. */
 double rate=v+0.85*(v-u)*(b+15.0)/(a+b);
 if(rate< -50000||rate>50000)return false;
 *out=(int32_t)(rate+(rate<0?-0.5:0.5));
 return true;
}
