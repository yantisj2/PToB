/* Copyright (c) 2026 Jonathan Yantis. MIT. Pure checked PPS planner. */
#pragma once
#include "rc_unicast.h"
#include "rc_phase_policy.h"
#include "pps_loss.h"
#include "pps_offer.h"
#include "rc_stream_quality.h"
#include <stddef.h>
#include <limits.h>
/* Re-project the latest admitted map until the edge is near. */
#define MHAT_PPS_ARM_MAX_TICKS UINT64_C(320000) /* 20 ms at 16 MHz */
#define MHAT_PPS_HOLD_US 2000000u
/* Leave one full 20 ms planning window for a retry after a map revision.
 * UTC bounds wakeup policy only. Hardware edges still use projected ticks. */
static inline bool mhat_pps_urgent(uint64_t utc_ns){
    return utc_ns%UINT64_C(1000000000)>=UINT64_C(960000000);
}
/* Match rc5_clock_capture's rounded-up age at each projected instant,
 * including the fall. A long supplied lease cannot override freshness. */
static inline bool mhat_correction_fresh(uint32_t inherited_us,uint64_t elapsed_ns) {
    return inherited_us<RC_MHAT_LOCK_US &&
           elapsed_ns<=(uint64_t)(RC_MHAT_LOCK_US-1-inherited_us)*1000;
}
static inline bool mhat_pps_commit_ready(uint64_t now,uint64_t edge) {
    return edge>now && edge-now>=48000 && edge-now<=MHAT_PPS_ARM_MAX_TICKS;
}
/* Only the leaf output may project an already locked map beyond the
 * correction-age gate. The owner offer and its strict deadline are immutable.
 * A shorter lease, noncontinuous map or upstream hold cannot be extended. */
static inline uint64_t mhat_output_deadline(const struct r2_uc_clock *o) {
    if(!o->valid||!o->estimate||!o->capture_epoch||!o->discipline_tick||
       o->discipline_tick!=o->map.effective||o->map.anchor_tick!=o->map.effective||
       !o->map.continuous||!o->map.generation||o->map.age_us>=RC_MHAT_LOCK_US||
       !o->origin.root||!o->origin.boot||!o->origin.epoch||o->origin.hold_us||o->origin.hold_ns)
        return o->until_tick;
    uint64_t strict=rc_map_hold_until(o->map.effective,o->discipline_tick,
        (RC_MHAT_LOCK_US-o->map.age_us)*16u,o->session_until);
    if(o->until_tick!=strict)return o->until_tick;
    return rc_map_hold_until(o->map.effective,o->discipline_tick,
        (MHAT_PPS_HOLD_US-o->map.age_us)*16u,o->session_until);
}
/* A repeated estimate cannot create a hold or change any field of its
 * original permission. In particular, a renewal never moves this deadline. */
static inline bool mhat_keep_map(const struct r2_uc_clock *saved,const struct r2_uc_clock *next,
                                 uint32_t gate,uint64_t tick){
    if(gate!=MHAT_EXPIRED||!saved->valid||!next||next->valid||
       tick<saved->map.effective||tick>=mhat_output_deadline(saved))return false;
    struct r2_uc_clock copy=*next;
    copy.valid=true;
    return mhat_pps_offer_same(saved,&copy);
}
static inline bool mhat_project(const struct r2_uc_clock *o,uint64_t tick,uint64_t deadline,
                                uint64_t *utc,uint32_t *age_us) {
    uint64_t ns,elapsed;
    if(!o->valid||tick>=deadline||tick>=o->session_until||tick<o->map.effective||
       !o->map.continuous||!rc5_map_project(&o->map,tick,&ns,&elapsed)||
       ns<o->origin.issued||ns>=o->origin.expires)return false;
    uint64_t age=o->map.age_us+elapsed/1000+(elapsed%1000!=0);
    if(deadline>o->until_tick ? age>=MHAT_PPS_HOLD_US : !mhat_correction_fresh(o->map.age_us,elapsed))
        return false;
    if(age_us)*age_us=(uint32_t)age;
    if(o->origin.utc_offset<0){uint64_t mag=(uint64_t)(-(o->origin.utc_offset+1))+1;if(ns<mag)return false;*utc=ns-mag;}
    else {if(ns>UINT64_MAX-(uint64_t)o->origin.utc_offset)return false;*utc=ns+(uint64_t)o->origin.utc_offset;}
    return true;
}
static inline bool mhat_utc_at(const struct r2_uc_clock *o,uint64_t tick,uint64_t *utc) {
    return mhat_project(o,tick,o->until_tick,utc,NULL);
}
/* Pin only. When a source envelope ends during an existing age hold,
 * project a local UTC anchor frozen at the original discipline. No source
 * stamp, lease, permission or time origin is created or renewed here. */
static inline bool mhat_pin_project(const struct r2_uc_clock *o,uint64_t tick,uint64_t deadline,
                                    uint64_t *utc,uint32_t *age_us){
    if(mhat_project(o,tick,deadline,utc,age_us))return true;
    if(!o->valid||tick<o->until_tick||deadline<=o->until_tick||
       tick>=deadline||tick>=o->session_until||deadline!=mhat_output_deadline(o))return false;
    uint64_t anchor,ns,elapsed;
    /* No transition from a source that already expired before hold entry. */
    if(!mhat_utc_at(o,o->map.effective,&anchor)||
       !rc5_map_project(&o->map,o->until_tick,&ns,&elapsed)||ns>=o->origin.expires||
       !rc5_map_project(&o->map,tick,&ns,&elapsed)||ns<o->origin.expires)return false;
    struct rc5_map frozen=o->map;
    frozen.anchor_ns=anchor;
    if(!rc5_map_project(&frozen,tick,utc,&elapsed))return false;
    uint64_t age=frozen.age_us+elapsed/1000+(elapsed%1000!=0);
    if(age>=MHAT_PPS_HOLD_US)return false;
    if(age_us)*age_us=(uint32_t)age;
    return true;
}
/* Once the pin has qualified, a rolling score alone is insufficient to
 * break continuity. This cannot seed a map after startup, loss of listening,
 * a discontinuity or an expired local projection. The owner has checked
 * precision_current_at for a score-only veto. Never republish this copy. */
static inline bool mhat_track_dip(const struct r2_uc_clock *saved,const struct r2_uc_clock *next,
                                  uint32_t gate,uint32_t windows,uint64_t tick,
                                  struct r2_uc_clock *pin){
    if(gate!=MHAT_SETTLING||windows!=RC_STREAM_WINDOW||!saved->valid||
       !next||next->valid||!next->estimate||!next->map.continuous||
       tick>=next->until_tick||tick>=next->session_until||tick<next->map.effective||
       next->capture_epoch!=saved->capture_epoch||next->depth!=saved->depth||
       memcmp(saved->scope,next->scope,sizeof saved->scope)||
       next->origin.root!=saved->origin.root||next->origin.boot!=saved->origin.boot||
       next->origin.epoch!=saved->origin.epoch||next->origin.utc_offset!=saved->origin.utc_offset||
       next->session_until!=saved->session_until||next->origin.expires<saved->origin.expires||
       next->origin.hold_us||next->origin.hold_ns||next->map.age_us>=RC_MHAT_LOCK_US||
       next->discipline_tick!=next->map.effective||next->map.anchor_tick!=next->map.effective||
       tick>=mhat_output_deadline(saved))return false;
    *pin=*next;pin->valid=true;
    if(next->map.generation==saved->map.generation)return mhat_pps_offer_same(saved,pin);
    if(next->map.generation<saved->map.generation||next->map.effective<=saved->map.effective)return false;
    uint64_t utc;
    return mhat_pin_project(saved,tick,mhat_output_deadline(saved),&utc,NULL)&&mhat_utc_at(pin,tick,&utc);
}
static inline bool mhat_pps_plan(const struct r2_uc_clock *o,uint64_t now,uint64_t last,uint64_t *edge,uint64_t *second) {
    uint64_t utc,value;
    uint64_t deadline=mhat_output_deadline(o);
    if(now>UINT64_MAX-UINT64_C(16000000)||!mhat_pin_project(o,now,deadline,&utc,NULL))return false;
    uint64_t s=utc/1000000000+1;
    if(s<=last||s>UINT64_MAX/1000000000)return false;
    uint64_t target=s*UINT64_C(1000000000),lo=now,hi=now+UINT64_C(16000000);
    if(hi>=deadline)hi=deadline-1;
    if(hi>=o->session_until)hi=o->session_until-1;
    if(hi<=lo)return false;
    /* The source's projected expiry can precede the local/session deadline.
     * An invalid far endpoint does not make an earlier pulse invalid. Search
     * for the target OR the first invalid tick, then require a valid crossing
     * and the complete pulse below. This never extends any permission. */
    while(hi-lo>1){uint64_t mid=lo+(hi-lo)/2;
        if(!mhat_pin_project(o,mid,deadline,&value,NULL)||value>=target)hi=mid;else lo=mid;}
    /* Nearest attainable edge, rather than always rounding late. Fractional
     * phase remains in the disciplined map; output alone is quantized. */
    uint64_t lower,upper;
    if(!mhat_pin_project(o,lo,deadline,&lower,NULL)||!mhat_pin_project(o,hi,deadline,&upper,NULL)||lower>target||upper<target)return false;
    if(target-lower<upper-target)hi=lo;
    if(hi-now<48000||hi>UINT64_MAX-160000||!mhat_pin_project(o,hi+160000,deadline,&value,NULL))return false;
    *edge=hi;*second=s;return true;
}
