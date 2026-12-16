/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>
#include <stdbool.h>

/* Observation only. Expected slots are local TIMER3 ticks after a witnessed
 * compare. They never feed the UTC planner or grant output permission. */
#define MHAT_SLOT UINT64_C(16000000)
#define MHAT_TOLERANCE UINT64_C(800000) /* 50 ms */
enum mhat_loss_bit {
    MHAT_NO_OFFER=1, MHAT_SETTLING=2, MHAT_RF=4, MHAT_CONTEXT=8,
    MHAT_EXPIRED=16, MHAT_FIT=32, MHAT_PLAN=64, MHAT_LATE=128,
    MHAT_RECHECK=256, MHAT_CANCEL=512, MHAT_STALL=1024, MHAT_CAPTURE=2048,
    MHAT_UNKNOWN=4096
};
struct mhat_loss {
    uint64_t due,last_due,last_rise;
    uint32_t pending,missed,run,longest,last_flags,last_revision;
    uint32_t revoked,cut_short;
};
static inline void mhat_loss_note(struct mhat_loss *s,uint64_t now,uint32_t flags){
    if(s->due && (now>=s->due || s->due-now<=MHAT_TOLERANCE))s->pending|=flags;
}
static inline void mhat_loss_check(struct mhat_loss *s,uint64_t now,uint32_t revision){
    if(!s->due || now<=s->due || now-s->due<=MHAT_TOLERANCE)return;
    /* Bounded work even for a long main-loop stall. */
    uint64_t count=1+(now-s->due-MHAT_TOLERANCE-1)/MHAT_SLOT;
    s->last_due=s->due+(count-1)*MHAT_SLOT;
    s->last_flags=s->pending?s->pending:MHAT_UNKNOWN;
    s->last_revision=revision;
    s->pending=0;
    s->missed+=(uint32_t)count;
    s->run+=(uint32_t)count;
    if(s->run>s->longest)s->longest=s->run;
    s->due=s->last_due<=UINT64_MAX-MHAT_SLOT?s->last_due+MHAT_SLOT:0;
}
static inline void mhat_loss_rise(struct mhat_loss *s,uint64_t tick,uint32_t revision){
    mhat_loss_check(s,tick,revision);
    s->last_rise=tick;
    s->due=tick<=UINT64_MAX-MHAT_SLOT?tick+MHAT_SLOT:0;
    s->run=s->pending=0;
}
struct r2_uc_clock;
void mhat_publish(const struct r2_uc_clock *,uint32_t gate,uint32_t windows,uint32_t total,uint64_t tick);
struct mhat_health {
    struct mhat_loss loss;
    uint32_t gate,windows,total;
    uint32_t held_pulses,last_held_us,peak_held_us,hold_entries,hard_stops;
    uint64_t last_held_tick;
    uint32_t dip_pulses,local_only_pulses,local_only_peak_us;
    bool holding,tracking_dip;
};
