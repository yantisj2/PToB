// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Four full rows plus a persistent action/result line. The same item
// iterator drives tap order and drawing on fitted and bare boards.
void controls(const DisplayState &s, bool gm) {
    using M = hv4::Menu;
    auto selected = M::Item(s.menu_item);
    auto first = M::start(selected);
    heading(first == M::Radio ? "BLUETOOTH" : first == M::Receiver ? "LORA" :
            first == M::Cancel ? "POWER OFF" : gm ? "GM MENU" : "RC MENU", s);
    M::Item rows[6];
    int count=0, focus=0;
    auto item=first;
    do {
        if (item==selected) focus=count;
        rows[count++]=item;
        item=M::next(item,s.lora_supported,gm,s.ble_rx_enabled);
    } while(item!=first && count<6);
    const int top=std::clamp(focus-2,0,std::max(0,count-4));
    for(int i=top;i<count && i<top+4;++i){
        const char *name="", *value="";
        const int y=13+(i-top)*10;
        switch(rows[i]){
        case M::Profile:name="SWITCH TO";value=gm?"RC":"GM";break;
        case M::Ble:name="BLUETOOTH";value=s.ble_rx_enabled?"ON >":"OFF >";break;
        case M::LoRa:name="LORA";value=s.lora_requested?"RX ON >":"RX OFF >";break;
        case M::Zone:name="CLOCK ZONE";value=s.panel.utc?"UTC":"AUTO";break;
        case M::Power:name="POWER OFF";value=">";break;
        case M::Exit:name="EXIT";break;
        case M::Radio:name=s.ble_rx_enabled?"TURN BLE OFF":"TURN BLE ON";break;
        case M::Parent:case M::Hop1:case M::Hop2:case M::Hop3:{
            const char* choices[]={"AUTO RC","MIN HOP 1","MIN HOP 2","MIN HOP 3"};
            const unsigned hop=rows[i]-M::Parent;
            name=choices[hop];
            if(hop==s.panel.min_hop)value=s.r2_mode_pending?"WAIT":"SET";
            break;
        }
        case M::Receiver:name=s.lora_requested?"TURN RX OFF":"TURN RX ON";break;
        case M::Details:name="LINK DETAILS";value=">";break;
        case M::BleBack:case M::LoRaBack:name="BACK";break;
        case M::Cancel:name="CANCEL";break;
        case M::Confirm:name="SHUT DOWN";break;
        case M::Closed:break;
        }
        text(4,y,name);
        text(121-6*int(std::strlen(value)),y,value);
        if (i==focus)invert(0,y-1,123,9);
    }
    if(count>4){
        for(int i=0;i<count;++i)line(126,13+6*i,126,15+6*i);
        line(125,13+6*focus,125,15+6*focus);
        line(127,13+6*focus,127,15+6*focus);
    }
    if(first==M::Cancel)centered(63,40,"HOLD TO CONFIRM");
    else if(first==M::Radio && (gm||!s.ble_rx_enabled))
        centered(63,40,gm?"PARENT IN RC ONLY":"BLE IS OFF");
    line(0,52,127,52);
    if(s.menu_progress){
        text(1,56,"HOLD");
        line(33,59,33+91*s.menu_progress/100,59);
        line(33,58,33+91*s.menu_progress/100,58);
        line(125,56,125,61);
    }else centered(63,56,s.panel.release?"RELEASE":*s.menu_feedback?s.menu_feedback:"TAP NEXT  HOLD SELECT");
}
