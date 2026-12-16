// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>

namespace hv4 {
// Each list is shared by the renderer and button dispatcher. Hidden rows
// never consume a tap. Releasing a selection never activates its child.
struct Menu {
    enum Item : uint8_t { Profile, Ble, LoRa, Zone, Power, Exit, Radio, Parent, Hop1, Hop2, Hop3,
                          BleBack, Receiver, Details, LoRaBack, Cancel, Confirm, Closed=255 };
    enum class Action : uint8_t { None, Page, Profile, Ble, LoRa, Parent, Power, Details };
    static constexpr uint64_t Hold = 2000000, Idle = 15000000;
    Item item=Closed;
    uint8_t progress=0;
    bool utc=false, release=false;
    const char* feedback="";

    static constexpr Item first(){
#ifdef PTOB_HV4_GM
        return Profile;
#else
        return Ble;
#endif
    }
    static Item start(Item i){
        return i>=Cancel ? Cancel : i>=Receiver ? Receiver : i>=Radio ? Radio : first();
    }
    static Item next(Item i,bool lora,bool gm,bool ble){
        if(i==Exit||i==Closed)return first();
        if(i==BleBack)return Radio;
        if(i==LoRaBack)return Receiver;
        if(i==Confirm)return Cancel;
        if(i==Ble&&!lora)return Zone;
        if(i==Radio&&(gm||!ble))return BleBack;
        return Item(i+1);
    }
    bool busy() const {return raw||stable||item!=Closed;}
    void reset(bool pressed){*this={};raw=stable=blocked=pressed;}
    void cancel(){item=Closed;progress=0;release=false;feedback="";blocked=raw||stable;}
    void open(uint64_t now){item=first();activity=now;feedback="";}
    void result(bool ok){
        feedback=ok?"REQUESTED":"UNAVAILABLE";
        if(item==Profile&&ok)item=Closed;
    }
    Action update(bool pressed,uint64_t now,bool lora,bool gm=false,bool ble=true){
        if(item>=Parent&&item<=Hop3&&(gm||!ble))item=BleBack;
        if(pressed!=raw){raw=pressed;edge=now;}
        if(stable!=raw&&now>=edge&&now-edge>=40000){
            stable=raw;
            activity=now;
            if(stable){down=edge;feedback="";}
            else{
                release=false;progress=0;
                if(blocked){blocked=false;return Action::None;}
                if(edge>=down&&edge-down>=Hold)return select();
                if(item==Closed)return Action::Page;
                item=next(item,lora,gm,ble);
            }
        }
        if(raw&&stable&&!blocked&&now>=down){
            auto elapsed=now-down;
            if(elapsed>=Hold){
                blocked=true;
                release=true;
                progress=0;
                return select();
            }
            progress=uint8_t(elapsed/100000*5);
        }
        if(item!=Closed&&!raw&&!stable&&now>=activity&&now-activity>=Idle)cancel();
        return Action::None;
    }
private:
    bool raw=false,stable=false,blocked=false;
    uint64_t edge=0,down=0,activity=0;
    Action select(){
        switch(item){
        case Closed:item=first();break;
        case Profile:return Action::Profile;
        case Ble:item=Radio;break;
        case Radio:return Action::Ble;
        case Parent:case Hop1:case Hop2:case Hop3:return Action::Parent;
        case BleBack:item=Ble;break;
        case LoRa:item=Receiver;break;
        case Receiver:return Action::LoRa;
        case Details:item=Closed;return Action::Details;
        case LoRaBack:item=LoRa;break;
        case Zone:utc=!utc;feedback=utc?"SHOW UTC":"AUTO ZONE";break;
        case Power:item=Cancel;break;
        case Cancel:item=Power;break;
        case Confirm:return Action::Power;
        case Exit:item=Closed;break;
        }
        return Action::None;
    }
};
}
