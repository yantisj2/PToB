/* Copyright 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#define SHADOW_HZ UINT64_C(16000000)
#define SHADOW_TTL (SHADOW_HZ*3/10)
#define SHADOW_MIN 16u
#define SHADOW_TAI_OFFSET 37u
/* Prefer ordinary GM7 sources (default priority1 128) in both elections
 * and planned handback. A larger priority number loses. */
#define MHAT_GM_PRIORITY 254u
/* Only relative 16 MHz coordinates enter the wire clock. A UART arrival
 * never timestamps an edge. Rate is estimated from past edge pairs. */
struct shadow_map {
    uint64_t tick,tai,peer;
    uint32_t count,epoch;
    int64_t rate_ppb,residual;
};
static inline bool shadow_fresh(const struct shadow_map *m,uint64_t now){
    return m->count && now>=m->tick && now-m->tick<SHADOW_TTL;
}
static inline int64_t shadow_delta(const struct shadow_map *m,uint64_t tick){
    int64_t nominal=(int64_t)((tick-m->tick)*125/2);
    return nominal+nominal*m->rate_ppb/1000000000;
}
static inline void shadow_drop(struct shadow_map *m){
    m->count=0;m->rate_ppb=0;m->residual=0;
}
static inline bool shadow_observe(struct shadow_map *m,uint64_t tick,uint64_t now,
                                  uint64_t tai,uint64_t peer) {
    if(!peer||!tick||now<tick||now-tick>=SHADOW_HZ/8||
       tai<UINT64_C(1577836800000000000)||tai>=UINT64_C(4102444800000000000)||
       tick<=m->tick||tai<=m->tai||m->epoch==UINT32_MAX){
        shadow_drop(m);return false;
    }
    if(!shadow_fresh(m,tick)||peer!=m->peer)shadow_drop(m);
    if(m->count){
        int64_t dt=(int64_t)(tai-m->tai);
        int64_t dn=(int64_t)((tick-m->tick)*125/2);
        int64_t e=dt-shadow_delta(m,tick);
        if(dn<100000000||dt>300000000||e>50000||e< -50000||
           dt-dn>dn/5000||dn-dt>dn/5000){
            shadow_drop(m);return false;
        }
        m->residual=e;
        int64_t rate=(dt-dn)*1000000000/dn;
        m->rate_ppb+=(rate-m->rate_ppb)/(m->count<16?m->count:16);
    }else ++m->epoch;
    m->tick=tick;m->tai=tai;m->peer=peer;
    if(m->count<UINT32_MAX)++m->count;
    return true;
}
static inline bool shadow_utc(const struct shadow_map *m,uint64_t tick,uint64_t *utc){
    if(m->count<SHADOW_MIN||!shadow_fresh(m,tick))return false;
    *utc=m->tai+shadow_delta(m,tick)-SHADOW_TAI_OFFSET*UINT64_C(1000000000);
    return true;
}
