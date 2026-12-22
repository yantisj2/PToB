/* Copyright 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include "group_auth.h"
#include "ptp_shadow.h"
#include <string.h>
/* A USB operator may authorize one boot and source epoch only. No field in
 * a timing label, dashboard or received radio message grants this right.
 * The independent operator attests isolation, timescale and a reviewed
 * coarse bound. The bound cannot be derived from a PHC residual. */
static inline bool bridge_check_grant(const uint8_t *w,bool join,const struct r2_group_config *key,
        const struct shadow_map *m,uint64_t now,uint64_t self,uint64_t boot,
        uint64_t group,uint32_t *bound,bool *continuous){
    uint64_t utc;
    size_t size=join?72:56;
    if(!group||!boot||!self||!m->peer||!shadow_utc(m,now,&utc)||
       (join?memcmp(w,"GM03",4):(memcmp(w,"GM01",4)&&memcmp(w,"GM02",4)))||
       r2_group_get(w+4,8)!=self||r2_group_get(w+12,8)!=boot||
       r2_group_get(w+20,8)!=group||r2_group_get(w+28,8)!=m->peer||
       r2_group_get(w+36,4)!=m->epoch||r2_group_get(w+52,4)!=SHADOW_TAI_OFFSET||
       !r2_group_verify(w+size,key,"PTOBOP01",w,size))return false;
    uint64_t sample=r2_group_get(w+40,8);
    uint32_t limit=r2_group_get(w+48,4);
    if(!limit||limit>50000||sample>now||now-sample>=SHADOW_HZ*5)return false;
    *continuous=join||!memcmp(w,"GM02",4);
    *bound=limit;
    return true;
}
static inline bool bridge_permit(const uint8_t w[72],const struct r2_group_config *key,
        const struct shadow_map *m,uint64_t now,uint64_t self,uint64_t boot,
        uint64_t group,bool quiet,uint32_t *bound,bool *continuous){
    return quiet&&bridge_check_grant(w,false,key,m,now,self,boot,group,bound,continuous);
}
/* GM03 permits entry to the normal election behind one live incumbent.
 * Its additional signed words bind the observed publisher and publication
 * boot. No election, standby or timing state is inherited from the scanner. */
static inline bool bridge_join(const uint8_t w[88],const struct r2_group_config *key,
        const struct shadow_map *m,uint64_t now,uint64_t self,uint64_t boot,
        uint64_t group,uint64_t leader,uint64_t leader_boot,bool current,
        uint32_t *bound,bool *continuous){
    return current&&leader&&leader!=self&&leader_boot&&r2_group_get(w+56,8)==leader&&
        r2_group_get(w+64,8)==leader_boot&&
        bridge_check_grant(w,true,key,m,now,self,boot,group,bound,continuous);
}
