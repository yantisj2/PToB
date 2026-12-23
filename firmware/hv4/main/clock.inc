// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
void duration(int x,int y,uint32_t seconds){
    char buf[16];
    if(seconds>=360000)std::snprintf(buf,sizeof buf,"%luh",(unsigned long)(seconds/3600));
    else std::snprintf(buf,sizeof buf,"%02u:%02u:%02u",unsigned(seconds/3600),
                      unsigned(seconds/60%60),unsigned(seconds%60));
    text(x,y,buf);
}
void fix(int x,int y,const hv4::Panel& p){
    char buf[18];
    if(!p.configured)text(x,y,"GNSS OFF");
    else if(!p.fix)text(x,y,"NO FIX");
    else if(p.satellites<0)text(x,y,"FIX -- SV");
    else {
        std::snprintf(buf,sizeof buf,"%s %02d SV",p.dimension==3?"3D":p.dimension==2?"2D":"FIX",p.satellites);
        text(x,y,buf);
    }
}
void digits(int seconds){
    char buf[12]="--:--:--";
    if(seconds>=0)format_clock(buf,sizeof buf,seconds);
    int x=1;
    for(int i=0;i<8;++i){
        if(buf[i]==':'){
            for(int y:{26,27,33,34})line(x,y,x+1,y);
            x+=4;
        }else{
            char n[]={buf[i],0};
            text(x,23,n,2);
            x+=12;
        }
    }
}
void clock_base(int sec,const char* zone,const char* source){
    text(1,13,zone);
    text(79-int(std::strlen(source))*6,13,source);
    digits(sec);
    line(0,40,78,40);
}
void face(const DisplayState &s, int sec, const char *title=nullptr) {
    char buf[24];
    std::snprintf(buf,sizeof buf,"RC %.10s",s.valid?s.followed_clock:s.unit_label);
    heading(title?title:buf,s);
    const char* source=!s.valid?(s.ble_rx_enabled?"BLE":"OFF"):
        !std::strcmp(s.role,"HOLD")?"EST":s.precision_lora?"LORA":show_dial(s)?"LOCK":"BLE";
    clock_base(sec,s.panel.utc?"UTC":shown_zone(s),source);
    text(1,44,s.precision_lora?"LINK RMS":"SYNC RMS");
    metric(1,55,face_rms(s),face_rms(s)!=UINT32_MAX);
    for(int i=0;i<4;++i)for(int col=0;col<2;++col)
        line(61+i*5+col,61,61+i*5+col,61-(s.signal_bars>i?3+i*4:0));
    instrument(s,105,32,sec);
    if(s.precision_lora)centered(105,56,"30s");
    else if(s.panel.live&&s.cadence_hz){
        std::snprintf(buf,sizeof buf,"%uHz",unsigned(s.cadence_hz));
        centered(105,56,buf);
    }else centered(105,56,"--Hz");
}
#ifdef PTOB_HV4_GM
const char* gm_role(const hv4::gm::Status& g){
    return g.failed?"FAULT":g.serving?"ACTIVE":g.armed?"HOT":g.eligible?"READY":
           g.observing?"DWELL":"COLD";
}
using hv4::gm_rms;
void gm_metric(const DisplayState& s,int title_y,int value_y){
    const auto rms=gm_rms(s);
    text(1,title_y,s.panel.gm.serving?"PPS RMS":"SYNC RMS");
    metric(1,value_y,rms,rms!=UINT32_MAX);
}
bool gm_dial(const DisplayState& s){
    const auto& p=s.panel;
    if(!p.gm.serving)return s.r2_relative_lock && gm_rms(s)<=200;
    return p.gps&&p.pps&&p.fix&&p.gm.eligible&&gm_rms(s)<=200;
}
// Receiving mesh time never grants authority to originate it. Use the
// selected receiver clock until GM7 actually takes ownership.
bool mesh_face(const DisplayState& s){
    return !s.panel.gm.serving && s.valid && !s.r2_mode_pending &&
           (s.panel.live || s.precision_lora || !std::strcmp(s.role,"HOLD"));
}
void gm_face(const DisplayState& s, int mesh_sec){
    const auto& p=s.panel;
    const auto& g=p.gm;
    char buf[24];
    if(mesh_face(s)){
        const auto role=g.failed?"FAULT":g.armed&&g.eligible&&p.pps&&p.fix?"HOT":
            !std::strcmp(s.role,"HOLD")?"HOLD":"FOLLOW";
        std::snprintf(buf,sizeof buf,"GM / %s",role);
        face(s,mesh_sec,buf);
        return;
    }
    std::snprintf(buf,sizeof buf,"GM / %s",gm_role(g));
    heading(buf,s);
    const bool valid=p.gps&&p.pps&&p.fix;
    int64_t shown=int64_t(p.gps)*1000000;
    const char* zone="UTC";
#ifdef R2_TZ_WIRE
    if(!p.utc && valid)zone=v12::local_zone(r2_tz{2,hv4::central_minutes(shown)},shown,shown);
#endif
    const int sec=valid?int(shown/1000000%86400):-1;
    clock_base(sec,zone,!p.fix?"NO FIX":!p.pps?"NO PPS":"PPS");
    const bool fit=valid&&p.fit_rms!=UINT32_MAX;
    gm_metric(s,44,55);
    if(p.fix&&p.satellites>=0&&p.satellites<100){
        std::snprintf(buf,sizeof buf,"%dSV",p.satellites);
        text(79-int(std::strlen(buf))*6,55,buf);
    }
    if(gm_dial(s))
        dial(105,32,20,sec);
    else if(!g.serving&&g.eligible&&valid&&!g.failed&&!s.precision_lora)
        instrument(s,105,32,sec);
    else {
        const char* title=!p.fix?"FIX":!p.pps?"PPS":!fit?"FIT":!g.eligible?"DWELL":"SYNC";
        centered(105,16,g.failed?"FAULT":title);
        invert(83,15,45,9);
        if(g.observing&&!g.eligible){
            std::snprintf(buf,sizeof buf,"%lu/%lu",(unsigned long)g.dwell,(unsigned long)g.required);
            centered(105,29,buf);
            line(85,42,125,42);
            if(g.required)invert(85,40,int(41*std::min(g.dwell,g.required)/g.required),5);
        }else{
            centered(105,29,!p.fix?"SEARCH":!p.pps?"WAIT":"GNSS");
            centered(105,41,fit?"TRACK":"--");
        }
    }
    centered(105,56,!s.ble_rx_enabled?"BLE OFF":g.serving?(g.fallback?"HOT OK":g.nominee?"WAIT":"NO HOT"):
             g.armed?"STANDBY":p.live?"FOLLOW":"WAIT");
}
void gm_precision(const DisplayState& s){
    const auto& p=s.panel;
    const auto& g=p.gm;
    heading("GM PRECISION",s);
    line(64,12,64,63);
    text(1,13,"PPS LOCK");text(69,13,gm_role(g));
    if(g.observing)duration(1,22,g.pps_seconds);else text(1,22,"--:--:--");
    duration(69,22,g.serving||g.armed?g.role_seconds:g.dwell);
    gm_metric(s,31,40);text(69,31,g.serving?"HOT PEER":"BLE MAP");
    text(69,40,g.serving?(g.fallback?"CONFIRMED":g.nominee?"PENDING":"NONE"):(p.live?"LIVE":"WAIT"));
    line(0,51,127,51);
    fix(1,55,p);text(69,55,p.pps?"PPS LIVE":"PPS --");
}
void gm_peer(const DisplayState& s){
    const auto& p=s.panel;
    const auto& g=p.gm;
    heading("GM NETWORK",s);
    char buf[28];
    text(1,13,"ROOT");
    label(36,13,g.leader?(g.serving?s.unit_label:p.leader_name):"--",15);
    text(1,23,g.serving?"EST TX":"CTRL RX");
    std::snprintf(buf,sizeof buf,"%lu",(unsigned long)(g.serving?g.sent:g.accepted));text(66,23,buf);
    text(1,33,g.serving?"JOINS":"QUEUED");
    std::snprintf(buf,sizeof buf,"%lu",(unsigned long)(g.serving?g.clients:g.queued));text(66,33,buf);
    text(1,43,"ERRORS");
    std::snprintf(buf,sizeof buf,"%lu",(unsigned long)g.errors);text(66,43,buf);
    line(0,52,127,52);
    text(1,56,g.serving?(g.fallback?"BACKUP HOT":"NO HOT REPORT"):gm_role(g));
    text(98,56,g.serving?"16Hz":"");
}
#endif
