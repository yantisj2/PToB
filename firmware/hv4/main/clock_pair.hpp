// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
namespace hv4::gm {
// A preempted read must not shift the UTC intercept for the whole sample.
// Never infer a tick for a failed latch. Only the software GM projection
// uses the midpoint. TX still uses the independent fine-clock model.
struct PairStats {
    uint32_t retries, refused, worst_us, accepted_us;
};
struct Pair {
    uint64_t at, tick;
};
template<class Micros, class Ticks>
Pair paired_read(Micros micros, Ticks ticks, PairStats& stats) {
    for(unsigned i=0;i<4;i++){
        const auto before=micros();
        const auto tick=ticks();
        const auto after=micros();
        if(!tick || after<before)break;
        const auto width=after-before;
        if(width>stats.worst_us)stats.worst_us=width>UINT32_MAX?UINT32_MAX:uint32_t(width);
        if(width<=8){
            if(width>stats.accepted_us)stats.accepted_us=uint32_t(width);
            return {before+width/2,tick};
        }
        if(i<3 && stats.retries!=UINT32_MAX)++stats.retries;
    }
    if(stats.refused!=UINT32_MAX)++stats.refused;
    return {micros(),0};
}
}
