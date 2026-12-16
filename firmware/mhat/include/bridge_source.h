/* Copyright 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include "ptp_shadow.h"
#include "precision.h"
#include <limits.h>

/* Phase slew in ppb. Damp the first 2 us over one second. Remove
 * the excess over one 200 ms marker interval. The input is already
 * bounded to 50 us. Neither gain extends the lifetime of a label. */
static inline int64_t bridge_phase_slew(int64_t error){
    int64_t excess=error>2000?error-2000:error< -2000?error+2000:0;
    return error+4*excess;
}

/* Translate fresh labels into the native radio clock. New fits start at
 * availability, never at an earlier marker or a previously captured packet.
 * Use a whole-second UTC origin and keep the measured fractional phase in
 * the relative map. There is no assumption of alignment to local GNSS PPS. */
static inline bool bridge_publish(struct r2_source_clock *s,
                                  const struct shadow_map *m,struct r2_capture at){
    uint64_t utc;
    if(!at.epoch||at.kind!=R2_CAPTURE_NOW||!m->epoch||!m->peer||
       !shadow_utc(m,at.tick,&utc)||s->generation==UINT64_MAX||
       m->tick>UINT64_MAX-SHADOW_TTL||m->rate_ppb>200000||m->rate_ppb< -200000)
        goto invalid;
    if(s->count&&(at.epoch!=s->epoch||m->epoch!=s->utc_source_epoch))
        r2_source_clock_invalidate(s);
    uint64_t anchor;
    int64_t phase=0;
    if(s->count){
        uint64_t generation;
        if(!s->utc_bound||m->tick<=s->last_edge||
           !r2_source_clock_read(s,at,&anchor,&generation))goto invalid;
        int64_t prior;
        if(!r2_source_utc_read(s,at,m->epoch,&prior))goto invalid;
        /* Preserve the previous clock at the publication tick. */
        int64_t error=prior-(int64_t)utc;
        if(error>50000||error< -50000)goto invalid;
        phase=bridge_phase_slew(error);
    }else{
        uint64_t nominal=at.tick/SHADOW_HZ;
        if(nominal>=utc/1000000000)goto invalid;
        s->utc_offset_ns=(int64_t)((utc/1000000000-nominal)*1000000000);
        anchor=utc-(uint64_t)s->utc_offset_ns;
    }
    s->epoch=at.epoch;
    s->last_edge=m->tick;
    s->utc_source_epoch=m->epoch;
    s->utc_association=0;
    s->utc_bound=s->utc_ever_bound=true;
    s->maps[s->head]=(struct r2_source_map){
        .from=at.tick,.until=m->tick+SHADOW_TTL,.anchor_ns=anchor,
        .rate_q16=SHADOW_HZ*65536,.generation=++s->generation,
        .phase_ppb=(int32_t)(phase-m->rate_ppb)};
    s->head=(s->head+1)%R2_SOURCE_MAP_HISTORY;
    if(s->count<R2_SOURCE_MAP_HISTORY)++s->count;
    return true;
invalid:
    r2_source_clock_invalidate(s);
    return false;
}
