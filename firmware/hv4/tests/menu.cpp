// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "menu.hpp"
#include <cassert>
#include <cstring>
#include <initializer_list>

using M=hv4::Menu;
using A=M::Action;

struct Hand {
    M menu;
    uint64_t now=100;
    bool lora=true, gm=false, ble=true;
    A update(bool down,uint64_t delta){
        now+=delta;
        return menu.update(down,now,lora,gm,ble);
    }
    A tap(){
        assert(update(true,100)==A::None);
        assert(update(true,40001)==A::None);
        assert(update(false,60000)==A::None);
        return update(false,40001);
    }
    A hold(){
        assert(update(true,100)==A::None);
        assert(update(true,500000)==A::None);
        assert(menu.progress==25);
        const auto action=update(true,1500000);
        assert(menu.release&&!menu.progress);
        const auto selected=menu.item;
        assert(update(true,4000000)==A::None && menu.item==selected);
        assert(update(false,100)==A::None);
        assert(update(false,40001)==A::None&&!menu.release&&menu.item==selected);
        return action;
    }
};

int main(){
    for(bool lora:{false,true})for(bool ble:{false,true})for(bool gm:{false,true}){
        Hand h;
        h.lora=lora;h.ble=ble;h.gm=gm;
        h.menu.reset(true);
        h.update(true,3000000);
        h.update(false,100);h.update(false,50000);
        assert(!h.menu.busy());
        assert(h.tap()==A::Page);
        assert(h.hold()==A::None&&h.menu.item==M::first());
#ifdef PTOB_HV4_GM
        assert(h.hold()==A::Profile);
        h.menu.result(false);
        assert(h.menu.item==M::Profile&&!std::strcmp(h.menu.feedback,"UNAVAILABLE"));
        h.tap();
#endif
        assert(h.menu.item==M::Ble&&h.hold()==A::None&&h.menu.item==M::Radio);
        assert(h.hold()==A::Ble);
        h.tap();
        if(!gm&&ble){
            for(auto choice:{M::Parent,M::Hop1,M::Hop2,M::Hop3}){
                assert(h.menu.item==choice);
                assert(h.hold()==A::Parent);
                h.tap();
            }
        }
        assert(h.menu.item==M::BleBack&&h.hold()==A::None&&h.menu.item==M::Ble);
        h.tap();
        if(lora){
            assert(h.menu.item==M::LoRa&&h.hold()==A::None&&h.menu.item==M::Receiver);
            assert(h.hold()==A::LoRa);
            h.tap();h.tap();
            assert(h.menu.item==M::LoRaBack&&h.hold()==A::None);
            h.tap();
        }
        assert(h.menu.item==M::Zone&&!h.menu.utc);
        assert(h.hold()==A::None&&h.menu.utc);
        h.tap();
        assert(h.menu.item==M::Power&&h.hold()==A::None&&h.menu.item==M::Cancel);
        assert(h.hold()==A::None&&h.menu.item==M::Power);
        h.tap();
        assert(h.menu.item==M::Exit&&h.hold()==A::None&&!h.menu.busy());
        h.menu.open(h.now);
        h.update(false,M::Idle);
        assert(!h.menu.busy()&&h.menu.utc);
        h.menu.item=M::Power;
        h.hold();h.tap();
        assert(h.hold()==A::Power);
        if(lora){
            h.menu.item=M::Receiver;h.tap();
            assert(h.hold()==A::Details&&h.menu.item==M::Closed);
        }
    }
    Hand h;
    h.update(true,1);h.update(false,20000);h.update(false,50000);
    assert(!h.menu.busy());
    h.update(true,1);h.update(true,50000);h.update(false,1950001);
    assert(h.update(false,50000)==A::None&&h.menu.item==M::first());
}
