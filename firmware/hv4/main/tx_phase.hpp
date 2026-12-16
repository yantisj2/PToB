// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>

namespace hv4::gm {
// The local 20 MHz timer and the programmed BLE half-slots share a crystal.
// Average their phase difference, never the packet times. Only a verified
// current event can enter. No PPS error or receiver feedback is used.
class TxPhase {
    static constexpr unsigned Capacity=32;
    static constexpr uint32_t Mask=0x0fffffff;
    uint64_t last=0;
    uint32_t slot=0, train=0;
    uint16_t event=0;
    unsigned head=0, count=0;
    int16_t phase[Capacity]{};
    int32_t sum=0, position=0;
public:
    void reset(){head=count=0;sum=position=0;}
    unsigned samples() const {return count;}
    int32_t update(uint32_t scope,uint16_t id,uint32_t cookie,uint64_t tick){
        if(!scope || cookie>Mask || !tick){reset();return 0;}
        const auto events=uint16_t(id-event);
        const uint32_t slots=(cookie-slot)&Mask;
        // 50 x 1.25 ms per event. Do not bridge a discontinuity or a long
        // gap. Both hardware counters may wrap independently.
        if(!count || scope!=train || !events || events>4 || slots!=200u*events ||
           tick<=last || tick-last>5000010){
            reset();
        }else{
            const auto delta=int32_t(tick-last)-int32_t(slots*6250u);
            // Reacquire rather than smoothing a step exceeding 500 ns.
            const auto next=position+delta;
            const auto n=int32_t(count);
            if(next < -16000 || next > 16000 || next*n-sum < -10*n || next*n-sum > 10*n)
                reset();
            else position=next;
        }
        last=tick;slot=cookie;train=scope;event=id;
        if(count==Capacity)sum-=phase[head];
        else ++count;
        phase[head]=int16_t(position);sum+=position;
        head=(head+1)%Capacity;
        const auto n=int32_t(count);
        const auto ns=(sum-position*n)*50;
        return (ns+(ns<0?-n/2:n/2))/n;
    }
};
}
