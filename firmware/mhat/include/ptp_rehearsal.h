/* Copyright 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include "gm7_owner.h"
#include "group_join.h"
#include "ptp_shadow.h"
#include <string.h>

/* Exercise the normal JOINv5 codec and both exchange roles on an ephemeral
 * test key. No connection, source lease, live-group proof or RF operation.
 * The peer clock uncertainty is unknown. Never issue a timed ACCEPT. */
static inline bool shadow_join(const struct r2_group_config *test,
                               uint64_t self,uint64_t boot_id,uint64_t at) {
    struct r2_join_exchange a,b;
    uint64_t other=self==1?2:1,client_boot=at;
    if(r2_group_join_begin(&a,false,other,self,client_boot,at,at)||
       r2_group_join_begin(&b,true,self,other,boot_id,at+1,at))return false;
    uint64_t echo=0;
    for(unsigned i=0;i<4;i++){
        bool server=i&1;
        struct r2_join_record tx={
            .sender=server?self:other,.receiver=server?other:self,
            .sender_boot=server?boot_id:client_boot,
            .receiver_boot=!i?0:server?client_boot:boot_id,
            .client_nonce=a.nonce,.server_nonce=i?b.nonce:0,
            .kind=i+1,.sequence=i/2+1,.created_us=at,.echo_us=echo,
            .name="Bench exchange"};
        struct r2_join_record rx;
        uint8_t w[R2_GROUP_JOIN_BYTES];
        if(!i)a.request_at=at;
        if(i==1)b.challenge_at=at;
        if(i==2)a.proof_at=at;
        if(r2_group_join_encode(w,&tx,test)||
           r2_group_join_decode(&rx,w,sizeof w,test)||rx.source_flags||
           r2_group_join_receive(server?&a:&b,&rx,at)||
           !r2_group_join_receive(server?&a:&b,&rx,at))return false;
        echo=rx.created_us;
    }
    return a.accepted&&b.proved;
}

/* Scope is dynamic and learned from local verified reports. The GM7
 * observer consumes actual messages but cannot reserve or activate. */
static inline struct gm7_source shadow_source(const struct shadow_map *m,uint64_t now){
    uint64_t utc=0;
    bool valid=shadow_utc(m,now,&utc);
    return (struct gm7_source){
        .sampled_us=now/16,.utc_us=utc/1000,.source_gen=m->epoch,
        .until_us=valid?(m->tick+SHADOW_TTL)/16:0,.capture_gen=1,
        .association_gen=m->epoch,.ptp_shadow=valid,.physical_ready=valid,
        .utc_available=valid,.quality={MHAT_GM_PRIORITY,2,255,MHAT_GM_PRIORITY,65535}};
}
