/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "lora_clock_filter.h"
#include <assert.h>
#include <stdlib.h>

/* Synthetic slow receiver with distinct SYNC and FOLLOW capture errors. */
int main(void){
    struct sr_observer o={0};
    const uint8_t context[16]={1};
    const int prior[]={-253,345,-244,-763,-108};
    for(unsigned i=0;i<21;i++){
        uint64_t t=9992+79999584ULL*i+(7*i)%17;
        uint64_t ns=1000000000ULL+5000000000ULL*i;
        sr_observe(&o,context,1,t,ns,2*i,i+1);
        assert(o.result.valid==(i>=16));
        if(i>=16){
            assert(abs(o.result.error_ns-prior[i-16])<=1);
            int offset=o.result.packet_error_ns-o.result.error_ns;
            assert(offset==105||offset==106);
        }
        assert(sr_follow(&o,t+5600000-29+(3*i)%9)==(i!=0));
    }
    sr_observe(&o,context,2,1700000000ULL,106000000000ULL,42,22);
    assert(!o.result.valid&&o.bank.history==1&&!o.bank.trend_ns);
    return 0;
}
