/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "boot.h"
#include "setup_restart.h"
#include "esp_attr.h"
#include "esp_setup.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdio.h>
#if defined(PTOB_N30) && !defined(PTOB_TWATCH) && !defined(PTOB_CORESE)
#include <fcntl.h>
#include "driver/uart.h"
#else
#include "driver/usb_serial_jtag.h"
#endif
#include <string.h>
#include <unistd.h>

/* No flash mutation or ROM strap. Only an intentional software restart
 * consumes this one-shot request. Ordinary boots keep the two-second window. */
#define SETUP_MAGIC UINT64_C(0x5034534554555031)
static RTC_NOINIT_ATTR volatile uint64_t setup_once;
static struct ptob_restart restart;
static portMUX_TYPE restart_lock = portMUX_INITIALIZER_UNLOCKED;

void ptob_setup_prepared(void)
{
    portENTER_CRITICAL(&restart_lock);
    restart.prepared = true;
    portEXIT_CRITICAL(&restart_lock);
}

bool ptob_setup_request(uint64_t nonce, uint64_t now, bool ready)
{
    portENTER_CRITICAL(&restart_lock);
    bool ok = ptob_restart_request(&restart, nonce, now, ready);
    portEXIT_CRITICAL(&restart_lock);
    return ok;
}

bool ptob_setup_pending(void)
{
    portENTER_CRITICAL(&restart_lock);
    bool pending = restart.nonce != 0;
    portEXIT_CRITICAL(&restart_lock);
    return pending;
}

void ptob_setup_frame(uint64_t nonce, uint64_t request)
{
    portENTER_CRITICAL(&restart_lock);
    ptob_restart_frame(&restart, nonce, request);
    portEXIT_CRITICAL(&restart_lock);
}

void ptob_setup_poll(uint64_t now, bool ready)
{
    if (!ptob_setup_pending()) return;
    portENTER_CRITICAL(&restart_lock);
    bool completed = restart.completed;
    portEXIT_CRITICAL(&restart_lock);
#if defined(PTOB_N30) && !defined(PTOB_TWATCH) && !defined(PTOB_CORESE)
    bool drained = completed && uart_wait_tx_done(UART_NUM_0, 0) == ESP_OK;
#else
    bool drained = completed && usb_serial_jtag_wait_tx_done(0) == ESP_OK;
#endif
    portENTER_CRITICAL(&restart_lock);
    bool reboot = ptob_restart_poll(&restart, now, ready, drained);
    portEXIT_CRITICAL(&restart_lock);
    if (reboot) {
        setup_once = SETUP_MAGIC;
        esp_restart();
    }
}

struct ptob_config ptob_node;
static struct ps_esp owner;
static struct ps_runtime settings;
static union {
    struct ps_setup setup;
    char aliases[PS_ROWS][25];
} scratch;

static uint64_t millis(void){return esp_timer_get_time()/1000;}
/* Factory UART has no disconnect indication. Bind transfers to one
 * short setup boot and a single sequence space across host reconnects. */
static uint32_t connection(void){return 1;}

static bool setup(const char *source, bool enrolled)
{
    struct ps_setup *s = &scratch.setup;
    s->backend=&owner;
    s->next=1;
    s->millis=millis;
    s->connection=connection;
    esp_fill_random(&s->boot,sizeof s->boot);
    if(!s->boot)return false;
    const uint64_t start=millis();
    bool active=!enrolled || (esp_reset_reason()==ESP_RST_SW && setup_once==SETUP_MAGIC);
    setup_once=0;
    char line[180],reply[512];
    unsigned used=0;
    while(active || millis()-start<2000){
        if(active && millis()-start>=180000)esp_restart();
        if(s->action && millis()>=s->expires)ps_setup_cancel(s);
        char ch;
#if defined(PTOB_N30) && !defined(PTOB_TWATCH) && !defined(PTOB_CORESE)
        if(read(STDIN_FILENO,&ch,1)!=1){vTaskDelay(1);continue;}
#else
        // Same RX ring as the native console. The uninstalled VFS has
        // no buffered data to report in nonblocking mode.
        if(usb_serial_jtag_read_bytes(&ch,1,1)!=1)continue;
#endif
        if(used<sizeof line)line[used++]=ch;
        if(ch!='\n')continue;
        if(used==9 && !memcmp(line,"identify\n",9))active=true;
        int n=active ? ps_setup_line(s,source,line,used,reply,sizeof reply) : 0;
        memset(line,0,sizeof line);
        used=0;
        if(n>0){
#if defined(PTOB_N30) && !defined(PTOB_TWATCH) && !defined(PTOB_CORESE)
            if(fwrite(reply,1,n,stdout)!=(size_t)n || fflush(stdout))return false;
#else
            if(usb_serial_jtag_write_bytes(reply,n,pdMS_TO_TICKS(500))!=n)return false;
#endif
            if(strstr(reply," REBOOT\n")){
                vTaskDelay(pdMS_TO_TICKS(100));
                esp_restart();
            }
        }
    }
    ps_setup_cancel(s);
    return true;
}

static uint64_t row_id(unsigned i)
{
    uint64_t id;
    memcpy(&id,settings.rows+i*PS_ROW,sizeof id);
    return id;
}

const char *ptob_registry_name(uint64_t id)
{
    unsigned first=0,last=settings.count;
    while(first<last){
        unsigned i=(first+last)/2;
        uint64_t key=row_id(i);
        if(key==id)return scratch.aliases[i];
        if(key<id)first=i+1;
        else last=i;
    }
    return NULL;
}

bool ptob_boot(const char *source)
{
#if defined(PTOB_N30) && !defined(PTOB_TWATCH) && !defined(PTOB_CORESE)
    const enum ps_target target=PS_N30;
#elif defined(PTOB_SS3)
    const enum ps_target target=PS_SS3;
#elif defined(PTOB_CORESE)
    const enum ps_target target=PS_CORESE;
#elif defined(PTOB_TWATCH)
    const enum ps_target target=PS_TWATCH;
#elif defined(PTOB_HV4)
    const enum ps_target target=PS_HV4;
#else
    const enum ps_target target=PS_W12;
#endif
    if(!ps_esp_open(&owner,target))return false;
#if defined(PTOB_N30) && !defined(PTOB_TWATCH) && !defined(PTOB_CORESE)
    int flags=fcntl(STDIN_FILENO,F_GETFL,0);
    if(flags<0 || fcntl(STDIN_FILENO,F_SETFL,flags|O_NONBLOCK)<0)return false;
    bool ready=setup(source,ps_scan(&owner.store,PS_ENROLL).state==PS_ACTIVE);
    if(fcntl(STDIN_FILENO,F_SETFL,flags)<0 || !ready)return false;
#else
    if(!setup(source,ps_scan(&owner.store,PS_ENROLL).state==PS_ACTIVE))return false;
#endif
    struct ps_keys keys={ptob_node.secret,&ptob_node.group,&ptob_node.epoch};
    if(ps_boot(&owner.store,&settings,keys)!=PS_ACTIVE)return false;
#ifdef PTOB_HV4_GM
    ptob_node.gm=settings.role==1;
#else
    if(settings.role!=2)return false;
#endif
    ptob_node.id=owner.store.device;
    for(unsigned i=0;i<6;i++)ptob_node.factory[i]=ptob_node.id>>(8*(5-i));
    ptob_node.clockwise=settings.clockwise;
    ptob_node.lora=settings.lora;
    ptob_node.lora_profile=settings.lora_profile;
    memcpy(ptob_node.name,settings.name,sizeof ptob_node.name);
    for(unsigned i=0;i<settings.count;i++)
        if(!ps_alias(&settings,row_id(i),scratch.aliases[i]))return false;
    return true;
}
