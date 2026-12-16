/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "mhat_private.h"
#include "pps_loss.h"
#include "pps_plan.h"
#include <zephyr/kernel.h>
#include "ble_service.h"
#include "rc_dynamic_service.h"
#include "rc_age_shadow.h"
#include "capture.h"
#include "radio_capture.h"
#include "usb_source.h"
#include "timing_events.h"
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/random/random.h>
#include <zephyr/usb/usb_device.h>
#include <zephyr/sys/reboot.h>
#include <hal/nrf_gpio.h>
#include <hal/nrf_wdt.h>
#include <hal/nrf_power.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef MHAT_BRIDGE
#include "bridge_mode.h"
void mhat_mesh_stop(void);
bool mhat_mesh_quiescent(void);
#include <zephyr/sys/ring_buffer.h>
RING_BUF_DECLARE(mode_input,128);
static uint64_t mode_nonce;
static bool mode_drain;
static void mode_poll(uint64_t boot){
    static uint8_t data[52];
    static size_t n;
    static int64_t since,deadline;
    if(!n)since=k_uptime_get();
    if(n&&k_uptime_get()-since>120)n=0;
    n+=ring_buf_get(&mode_input,data+n,sizeof data-n);
    if(n==sizeof data){
        if(!mode_drain&&mhat_mode_frame(data,"SWP1",boot,mode_nonce)){
            mode_drain=true;deadline=k_uptime_get()+3000;
            mhat_mesh_stop();
        }
        n=0;
    }
    if(mode_drain&&(mhat_mesh_quiescent()||k_uptime_get()>=deadline)){
        r2_usb_source_withdraw();(void)r2_capture_stop();
        sys_reboot(SYS_REBOOT_COLD);
    }
}
#endif
int mhat_clock_start(uint64_t);
int mhat_pps_init(void);
void mhat_pps_poll(void);
void mhat_pps_stats(uint32_t[4],struct mhat_health *);
void mhat_pps_debug(uint32_t[5]);
void mhat_pps_trace(uint32_t[7]);
unsigned mhat_pps_poll_delay_ms(void);
int mhat_mesh_start(const struct r2_identity *);
int mhat_mesh_poll(void);
void mhat_mesh_stop(void);
bool mhat_mesh_quiescent(void);
void mhat_mesh_stats(uint32_t[6]);
int mhat_mesh_json(char *,size_t);
static const struct device *console=DEVICE_DT_GET(DT_CHOSEN(zephyr_console));
static const struct device *bus=DEVICE_DT_GET(DT_NODELABEL(uart0));
static char bus_output[8192];
static size_t bus_size,bus_at;
static atomic_t bus_busy;
static char usb_output[8192];
static atomic_t usb_busy;
static uint32_t usb_skipped,bus_skipped;
K_SEM_DEFINE(usb_pending,0,1);
static bool usb_connected(void){
    uint32_t dtr=0;
    return device_is_ready(console)&&!uart_line_ctrl_get(console,UART_LINE_CTRL_DTR,&dtr)&&dtr;
}
/* CDC polling can take longer than the entire arm window. Only this
 * low-priority worker drains the single bounded, immutable line. */
static void usb_tx(void *a,void *b,void *c){
    for(;;){
        k_sem_take(&usb_pending,K_FOREVER);
        if(usb_connected())
            for(const char *p=usb_output;*p;p++)uart_poll_out(console,*p);
        atomic_clear(&usb_busy);
    }
}
K_THREAD_DEFINE(mhat_usb,2048,usb_tx,NULL,NULL,NULL,12,0,0);
static int bus_error;
static bool dfu_requested;
static int dfu_status;
static int64_t dfu_deadline;
static void bus_irq(const struct device *dev,void *unused){
    (void)unused;
    if(!uart_irq_update(dev))return;
#ifdef MHAT_BRIDGE
    if(uart_irq_rx_ready(dev)){
        uint8_t b[64];int n;
        while((n=uart_fifo_read(dev,b,sizeof b))>0)ring_buf_put(&mode_input,b,n);
    }
#endif
    if(!uart_irq_tx_ready(dev))return;
    int n=uart_fifo_fill(dev,(const uint8_t *)bus_output+bus_at,bus_size-bus_at);
    if(n>0)bus_at+=(size_t)n;
    if(bus_at==bus_size){uart_irq_tx_disable(dev);atomic_clear(&bus_busy);}
}
static void line(const char *s){
    /* The header UART drains in interrupts. Telemetry never waits for a host
     * or holds up the PPS planner while a complete line crosses 115200 baud. */
    size_t size=strlen(s);
    if(!bus_error&&size<sizeof bus_output&&atomic_cas(&bus_busy,0,1)){
        memcpy(bus_output,s,size);bus_at=0;bus_size=size;uart_irq_tx_enable(bus);
    }else ++bus_skipped;
    if(!usb_connected())return;
    if(size<sizeof usb_output&&atomic_cas(&usb_busy,0,1)){
        memcpy(usb_output,s,size+1);k_sem_give(&usb_pending);
    }else ++usb_skipped;
}
static bool array(char *out,size_t cap,size_t *at,const char *name,const uint32_t *values,size_t count){
    int n=snprintf(out+*at,cap-*at,",\"%s\":[",name);
    if(n<0||(size_t)n>=cap-*at)return false;
    *at+=(size_t)n;
    for(size_t i=0;i<count;i++){
        n=snprintf(out+*at,cap-*at,"%s%u",i?",":"",values[i]);
        if(n<0||(size_t)n>=cap-*at)return false;
        *at+=(size_t)n;
    }
    if(*at+2>=cap)return false;
    out[(*at)++]=']';out[*at]=0;return true;
}
static void watchdog(void){for(unsigned i=0;i<8;i++)if(NRF_WDT->RREN&(1u<<i))NRF_WDT->RR[i]=0x6e524635;}
static void commands(uint64_t boot){
    static char input[180];static size_t at;static bool overflow;
    unsigned char c;
    /* USB possession is the control boundary. No UART or BLE command handler.
     * Every request binds exact factory ID, full installed source and boot. */
    for(unsigned i=0;i<256&&!uart_poll_in(console,&c);i++){
        if(c=='\r')continue;
        if(c!='\n'){if(at+1<sizeof input)input[at++]=(char)c;else overflow=true;continue;}
        input[at]=0;char expected[180];
        snprintf(expected,sizeof expected,"dfu %s %s %016llx",MHAT_PARTICLE_ID,MHAT_SOURCE_SHA,(unsigned long long)boot);
        if(!overflow&&!strcmp(input,expected)&&!dfu_requested){
            dfu_requested=true;dfu_status=1;dfu_deadline=k_uptime_get()+3000;
            mhat_mesh_stop();
        }
        at=0;overflow=false;
    }
    if(dfu_status==1){
        if(mhat_mesh_quiescent()){
            r2_usb_source_withdraw();(void)r2_capture_stop();
            /* Device OS 5.8.2 platform_ram.ld: BKP_DR_01 at 0x2003f380.
             * bootloader main.c consumes ENTER_DFU_APP_REQUEST (0xEDFA).
             * Retained RAM only: no UICR, flash, PMIC or protection change. */
            *(volatile uint32_t *)0x2003f380u=0xedfau;
            __DSB();sys_reboot(SYS_REBOOT_COLD);
        }else if(k_uptime_get()>dfu_deadline)dfu_status=-ETIMEDOUT;
    }
}
int main(void){
    /* Binding uses Particle's USB ID -> exact FICR words; no alias selects HW. */
    if(NRF_FICR->DEVICEID[0]!=MHAT_FICR0||NRF_FICR->DEVICEID[1]!=MHAT_FICR1)return -EACCES;
#ifdef MHAT_BRIDGE
    int selected=mhat_bridge_start();
    if(selected!=1)return selected;
    do{sys_rand_get(&mode_nonce,sizeof mode_nonce);}while(!mode_nonce);
#endif
    /* Pi power pins D8/P1.03, A3/P0.29 and PMIC are never configured here. */
    nrf_gpio_cfg_output(34);nrf_gpio_pin_clear(34); /* PPS low before bus connect */
    nrf_gpio_cfg_output(3);nrf_gpio_pin_set(3); /* A0/SEL: connect UART/PPS switch */
    bus_error=device_is_ready(bus)?uart_irq_callback_user_data_set(bus,bus_irq,NULL):-ENODEV;
    if(!bus_error){uart_irq_rx_disable(bus);uart_irq_tx_disable(bus);}
#ifdef MHAT_BRIDGE
    if(!bus_error)uart_irq_rx_enable(bus);
#endif
    if(!NRF_WDT->RUNSTATUS){NRF_WDT->CONFIG=1;NRF_WDT->CRV=5*32768;NRF_WDT->RREN=1;NRF_WDT->TASKS_START=1;}
    struct r2_identity id={.battery=-1};
    uint8_t hw[8];if(hwinfo_get_device_id(hw,sizeof hw)!=sizeof hw)return -ENODEV;
    for(unsigned i=0;i<8;i++)snprintf(id.silicon+2*i,3,"%02x",hw[i]);
    strcpy(id.unit,MHAT_UNIT);sys_rand_get(&id.boot,sizeof id.boot);if(!id.boot)id.boot=1;
    bt_addr_le_t address={.type=BT_ADDR_LE_RANDOM};sys_rand_get(address.a.val,6);address.a.val[5]|=0xc0;
    int rc=bt_id_create(&address,NULL);
    if(rc==0)rc=mhat_clock_start((uint32_t)id.boot?(uint32_t)id.boot:1);
    if(!rc)rc=mhat_pps_init();
    if(!rc)rc=bt_enable(NULL);
    (void)usb_enable(NULL);
    if(!rc)rc=mhat_mesh_start(&id);
    static char output[8192];uint64_t next=0;static struct r2_service_status status;
    static uint64_t source_root,source_parent,source_boot,source_seen;
    static uint32_t source_epoch;
    for(;;){
        watchdog();r2_capture_poll(k_ticks_to_us_floor64(k_uptime_ticks()));
#ifdef MHAT_BRIDGE
        if(!dfu_requested)mode_poll(id.boot);
        if(!rc){rc=mhat_mesh_poll();if(!dfu_requested&&!mode_drain)mhat_pps_poll();}
#else
        if(!rc){rc=mhat_mesh_poll();if(!dfu_requested)mhat_pps_poll();}
#endif
        if(device_is_ready(console))commands(id.boot);
        uint64_t now=k_uptime_get();
        /* Once armed PPI owns the edge. Until then defer JSON formatting
         * during the short high-cadence window, including arm retries. */
        if(now>=next&&(rc||dfu_requested||mhat_pps_poll_delay_ms()!=1)){
            memset(&status,0,sizeof status);r2_dynamic_service_snapshot(&status);
            struct mhat_health health;uint32_t pps[4];mhat_pps_stats(pps,&health);
            r2_timing_sample(&status,now);
            bool authorized=status.follower_clock_valid&&status.precision.locked&&pps[3];
            int n=snprintf(output,sizeof output,"{\"target\":\"mhat-b504e\",\"version\":\"" MHAT_VERSION "\",\"source\":\"%s\",\"device_id\":\"%s\",\"particle_id\":\"%s\",\"boot\":\"%016llx\",\"uptime_ms\":%llu,\"error\":%d,\"receiver_error\":%d,\"capture_error\":%d,\"uart_error\":%d,\"dfu_status\":%d,\"cycles\":%u,\"active\":%s,\"rx\":%u,\"authenticated\":%u,\"rejected\":%u,\"following\":%s,\"clock_valid\":%s,\"pps_emitted\":%u,\"pps_rejected\":%u,\"pps_armed\":%u,\"offer_valid\":%u,\"pps_pin\":\"P1.02\",\"pi_gpio\":16,\"utc_accuracy_qualified\":false",MHAT_SOURCE_SHA,id.silicon,MHAT_PARTICLE_ID,(unsigned long long)id.boot,(unsigned long long)now,rc,status.error,r2_capture_error(),bus_error,dfu_status,status.cycles,status.active?"true":"false",status.rx,status.authenticated,status.rejected,status.follower?"true":"false",authorized?"true":"false",pps[0],pps[1],pps[2],pps[3]);
#ifdef MHAT_BRIDGE
            if(n>0&&(size_t)n<sizeof output){
                int more=snprintf(output+n,sizeof output-n,
                    ",\"mode\":\"receive\",\"gm\":false,\"nonce\":\"%016llx\"",mode_nonce);
                if(more<0)goto sample_done;
                n+=more;
            }
#endif
            struct rc_age_stats age={0};
            r2_dynamic_age_snapshot((uint8_t *)&age,true);
            uint32_t trace[7];mhat_pps_trace(trace);
            const struct mhat_loss *loss=&health.loss;
            uint32_t transport[13],acquisition[20],admission[7],connection[20],mesh[6],plan[5];mhat_mesh_stats(mesh);mhat_pps_debug(plan);
            r2_dynamic_service_transport_snapshot(transport);r2_dynamic_service_acquisition_snapshot(acquisition);
            r2_dynamic_service_gm_admission_snapshot(admission);r2_dynamic_service_connection_snapshot(connection);
            struct r2_radio_capture_stats radio;r2_radio_capture_stats(&radio);
            uint32_t captures[]={radio.completed,radio.aborted,radio.invalid,radio.overflow,
                radio.rx.armed,radio.rx.completed,radio.rx.aborted,radio.rx.no_done,radio.rx.no_address,radio.rx.bad_crc};
            size_t at=n>0?(size_t)n:sizeof output;
            if(at<sizeof output&&array(output,sizeof output,&at,"transport",transport,13)&&
                array(output,sizeof output,&at,"acquisition",acquisition,20)&&
                array(output,sizeof output,&at,"admission",admission,7)&&
                array(output,sizeof output,&at,"connection",connection,20)&&
                array(output,sizeof output,&at,"mesh",mesh,6)&&
                array(output,sizeof output,&at,"radio",captures,10)&&
                array(output,sizeof output,&at,"pps_plan",plan,5)&&
                array(output,sizeof output,&at,"pps_trace",trace,7)){
                n=snprintf(output+at,sizeof output-at,
                    ",\"pps_loss\":{\"missed\":%u,\"run\":%u,\"longest\":%u,\"last_flags\":%u,"
                    "\"last_due_tick\":%llu,\"last_rise_tick\":%llu,\"last_revision\":%u,"
                    "\"revoked\":%u,\"cut_short\":%u,\"gate\":%u,\"windows\":%u,\"total\":%u,"
                    "\"usb_skipped\":%u,\"uart_skipped\":%u,"
                    "\"hold\":{\"active\":%s,\"limit_us\":%u,\"entries\":%u,\"pulses\":%u,"
                    "\"last_tick\":%llu,\"last_age_us\":%u,\"peak_age_us\":%u,\"hard_stops\":%u,"
                    "\"tracking_dip\":%s,\"dip_pulses\":%u,"
                    "\"local_only_pulses\":%u,\"local_only_peak_us\":%u}},"
                    "\"age_policy\":{\"limit_us\":%u,\"control_us\":%u,\"sample_us\":%u,"
                    "\"observed_us\":%u,\"live_us\":%u,\"control_live_us\":%u,\"skipped\":%u},"
                    "\"path\":[\"%016llx\",\"%016llx\",\"%016llx\",\"%016llx\"],"
                    "\"fit\":{\"locked\":%s,\"samples\":%u,\"rms_valid\":%s,\"rms_ns\":%u,"
                    "\"drift_valid\":%s,\"drift_ppb\":%d,\"age_valid\":%s,\"age_ms\":%u}",
                    loss->missed,loss->run,loss->longest,loss->last_flags,
                    (unsigned long long)loss->last_due,(unsigned long long)loss->last_rise,loss->last_revision,
                    loss->revoked,loss->cut_short,health.gate,health.windows,health.total,usb_skipped,bus_skipped,
                    health.holding?"true":"false",MHAT_PPS_HOLD_US,health.hold_entries,health.held_pulses,
                    (unsigned long long)health.last_held_tick,health.last_held_us,health.peak_held_us,health.hard_stops,
                    health.tracking_dip?"true":"false",health.dip_pulses,
                    health.local_only_pulses,health.local_only_peak_us,
                    age.live_limit,age.shadow_limit,age.age_us,age.observed_us,age.live_us,age.shadow_us,age.skipped,
                    (unsigned long long)status.identities[0],(unsigned long long)status.identities[1],
                    (unsigned long long)status.identities[2],(unsigned long long)status.identities[3],
                    status.precision.locked?"true":"false",status.precision.samples,
                    status.precision.rms_valid?"true":"false",status.precision.rms_ns,
                    status.precision.drift_valid?"true":"false",status.precision.drift_ppb,
                    status.precision.correction_age_valid?"true":"false",status.precision.correction_age_ms);
                if(n>0&&(size_t)n<sizeof output-at){
                    at+=(size_t)n;
                    if(authorized&&status.relay.root_identity){
                        source_root=status.relay.root_identity;source_parent=status.relay.parent_identity;
                        source_boot=status.root_boot;source_epoch=status.source_epoch;source_seen=now;
                    }
                    n=snprintf(output+at,sizeof output-at,",\"clock_source\":{\"valid\":%s,"
                        "\"root\":\"%016llx\",\"parent\":\"%016llx\",\"root_boot\":\"%016llx\","
                        "\"epoch\":%u,\"last_valid_ms\":%llu}",authorized?"true":"false",
                        (unsigned long long)source_root,(unsigned long long)source_parent,
                        (unsigned long long)source_boot,source_epoch,(unsigned long long)source_seen);
                    if(n<0||(size_t)n>=sizeof output-at)goto sample_done;
                    at+=(size_t)n;n=mhat_mesh_json(output+at,sizeof output-at);
                    if(n<0)goto sample_done;
                    at+=(size_t)n;static char event[768];static uint32_t cursor;
                    int count=r2_timing_json(event,sizeof event,id.boot,cursor);
                    if(count>0&&at+(size_t)count+24<sizeof output){
                        n=snprintf(output+at,sizeof output-at,",\"timing_event\":%s",event);at+=(size_t)n;
                        char *sequence=strstr(event,"\"sequence\":");
                        if(sequence){uint32_t seq=(uint32_t)strtoul(sequence+11,NULL,10);if(seq>cursor)cursor=seq;}
                    }
                    if(at+4<sizeof output){memcpy(output+at,"}\r\n",4);line(output);}
                }
            }
sample_done:next=now+1000;
        }
        k_sleep(K_MSEC(mhat_pps_poll_delay_ms()));
    }
}
