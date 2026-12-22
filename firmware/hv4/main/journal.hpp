// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include "events.hpp"
#include "console_protocol.hpp"
#include <cstring>
#include <cstddef>
namespace hv4::diag {
struct Record {
    uint32_t magic, reset;
    uint64_t boot, at, main, host;
    char factory[18], build[65], source[41];
    uint32_t watchdog;
    struct {uint32_t total, resets, losses, max_sample, max_poll;} stats;
    gm::Event last, interruption;
    uint32_t check;
};
static_assert(sizeof(Record)<=512);
inline uint32_t crc(const Record& r) {
    return v12::console_crc(&r,offsetof(Record,check));
}
inline bool valid(const Record& r, const char* factory) {
    return r.magic==0x48563401 && r.boot && r.check==crc(r) &&
        !std::memcmp(r.factory,factory,18) && !r.source[40] && !r.build[64];
}
struct Slot {
    Record record;
    uint8_t padding[512-sizeof(Record)];
};
static_assert(sizeof(Slot)==512);
struct Journal {
    Slot buffer;
    unsigned blank, used, foreign, error;
    int appended;
    static bool empty(const Slot& b) {
        const auto* p=reinterpret_cast<const unsigned char*>(&b);
        for(unsigned i=0;i<512;i++) if(p[i]!=255)return false;
        return true;
    }
    // Called once before radio startup. No erase or overwrite, even after torn writes.
    template<class Storage>
    void scan(Storage& flash, const char* factory, const Record* pending) {
        appended=-1;
        int free=-1;
        for(int i=0;i<128;i++) {
            if(!flash.read(i,buffer)){error=1;return;}
            if(empty(buffer)){++blank;if(free<0)free=i;}
            else if(valid(buffer.record,factory)) {
                ++used;
                if(pending && buffer.record.boot==pending->boot) appended=i;
            } else ++foreign;
        }
        if(!pending || appended>=0)return;
        if(!valid(*pending,factory) || foreign || free<0){error=2;return;}
        if(!flash.read(free,buffer) || !empty(buffer)){error=3;return;}
        std::memcpy(&buffer.record,pending,sizeof(Record));
        if(!flash.write(free,buffer) || !flash.read(free,buffer) ||
           std::memcmp(&buffer.record,pending,sizeof(Record))){error=4;return;}
        appended=free;
        --blank;
        ++used;
    }
};
}
