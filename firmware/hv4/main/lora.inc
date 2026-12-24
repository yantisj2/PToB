// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
void lora(const DisplayState& s){
#ifdef R2_LORA_DUAL_PROFILE
    heading(s.lora_hf?"HF / 1Hz":s.lora_sr?"SR / 5s":s.lora_mr?"MR / 15s":"LR / 30s",s);
#else
    heading("LORA / RX",s);
#endif
    char buf[32];
    label(1,13,w12::lora_ui_label(s.lora_ui_phase),21);
    line(0,22,127,22);
    text(1,25,"SOURCE");label(55,25,s.lora_emitter,12);
    text(1,35,"LINK RMS");
    metric(55,35,s.lora_link_rms_ns,s.lora_time_valid&&s.lora_link_rms_ns!=UINT32_MAX);
    text(1,45,"PAIR AGE");
    std::snprintf(buf,sizeof buf,"%lus",(unsigned long)(s.lora_pair_age_ms/1000));
    text(55,45,s.lora_requested&&s.lora_pair_age_ms!=UINT32_MAX?buf:"--");
    std::snprintf(buf,sizeof buf,"RX %lu  CRC %lu",(unsigned long)s.lora_rx_done,(unsigned long)s.lora_crc);
    label(1,56,buf,21);
}
