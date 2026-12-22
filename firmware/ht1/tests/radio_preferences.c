/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "ui_menu.h"
#include "lora_ram_fixture.h"
static unsigned saved;
unsigned ht1_setting(unsigned field){assert(field==HT1_RADIO);return saved;}
void ht1_save_setting(unsigned field,unsigned value){assert(field==HT1_RADIO);saved=value;}
int main(void){
 saved=HT1_RADIO_OFF;init(true);
 assert(!transmitter&&!(flags&REQUESTED));
 assert(!r2_lora_mode_request(false)&&saved==HT1_RX&&(flags&REQUESTED));
 assert(!r2_lora_mode_request(false)&&saved==HT1_RADIO_OFF&&!(flags&REQUESTED));
 r2_lora_control(true,true,RC8_SELECT_NONE);
 assert(r2_lora_mode_request(true)==-EACCES&&saved==HT1_RADIO_OFF);
 r2_lora_control(false,true,RC8_SELECT_NONE);
 assert(!r2_lora_mode_request(true)&&saved==HT1_TX);
 apply_mode_request();assert(transmitter&&(flags&REQUESTED));
 assert(!r2_lora_mode_request(true)&&saved==HT1_RADIO_OFF&&!(flags&REQUESTED));
 saved=HT1_TX;init(true);
 assert(transmitter&&(flags&REQUESTED));
 r2_lora_control(true,true,RC8_SELECT_NONE);
 assert(!r2_lora_source_needed()&&saved==HT1_TX);
 puts("PASS LoRa saved OFF/RX/TX and RC transmission fence");
}
