// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "journal.hpp"
#include <cassert>
using namespace hv4::diag;
struct Memory {
    Slot slots[128];
    unsigned writes=0;
    bool torn=false, race=false;
    unsigned reads=0;
    Memory(){std::memset(slots,255,sizeof(slots));}
    bool read(unsigned i,Slot& slot){
        if(++reads==129 && race)slots[i].record.magic=1;
        slot=slots[i];
        return true;
    }
    bool write(unsigned i,const Slot& slot){
        assert(Journal::empty(slots[i]));
        ++writes;
        slots[i]=slot;
        if(torn)slots[i].record.check^=1;
        return true;
    }
};
int main(){
    Record r{};
    r.boot=7;
    r.magic=0x48563401;
    r.check=crc(r);
    Memory mem;
    Journal j{};
    j.scan(mem,r.factory,nullptr);
    assert(j.blank==128 && !mem.writes);
    for(unsigned i=0;i<128;i++){
        r.boot=i+1;
        r.check=crc(r);
        j={};j.scan(mem,r.factory,&r);
        assert(j.appended==int(i) && j.blank==127-i && mem.writes==i+1);
        j={};j.scan(mem,r.factory,&r);
        assert(j.appended==int(i) && mem.writes==i+1);
    }
    r.boot++;r.check=crc(r);
    j={};j.scan(mem,r.factory,&r);
    assert(j.error==2 && mem.writes==128);
    Memory bad;
    bad.torn=true;
    j={};j.scan(bad,r.factory,&r);
    assert(j.error==4);
    j={};j.scan(bad,r.factory,&r);
    assert(j.foreign==1 && j.error==2 && bad.writes==1);
    Memory race;
    race.race=true;
    j={};j.scan(race,r.factory,&r);
    assert(j.error==3 && !race.writes);
}
