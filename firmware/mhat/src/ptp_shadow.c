/* Copyright 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
 * Passive PTP observer with optional operator-gated native service. */
#include "mhat_private.h"
#include "ptp_rehearsal.h"
#include "group_precision.h"
#include "role_announcement.h"
#include <zephyr/kernel.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/drivers/uart.h>
#include <zephyr/random/random.h>
#include <zephyr/usb/usb_device.h>
#include <zephyr/sys/reboot.h>
#include <zephyr/sys/ring_buffer.h>
#include <zephyr/sys/crc.h>
#include <zephyr/drivers/clock_control/nrf_clock_control.h>
#include <zephyr/sys/onoff.h>
#include <nrfx_timer.h>
#include <nrfx_gpiote.h>
#include <nrfx_ppi.h>
#include <hal/nrf_timer.h>
#include <hal/nrf_gpio.h>
#include <hal/nrf_wdt.h>
#include <stdio.h>
#include <string.h>
#ifdef MHAT_BRIDGE
#include "bridge_mode.h"
#ifdef MHAT_CONTROLLER_CHECK
#include "capture.h"
#include "bridge_permit.h"
#include <zephyr/sys/util.h>
int mhat_external_clock(void);
bool mhat_native_update(const struct shadow_map *,struct r2_capture);
bool mhat_gm_permitted(void);
bool mhat_native_serving(void);
void mhat_native_role(uint64_t *,uint64_t *,bool *,uint32_t *);
uint64_t mhat_last_exit(int *,int *);
bool mhat_continuous(void);
void mhat_native_poll(bool,uint32_t,uint64_t,int);
void mhat_native_begin(const char *,uint64_t,uint64_t,const struct shadow_map *,uint64_t,uint32_t,bool);
#endif
#elif defined(CONFIG_BT_BROADCASTER) || defined(CONFIG_BT_CONN) || defined(CONFIG_BT_PER_ADV)
#error "Shadow image must be a passive observer only"
#endif
RING_BUF_DECLARE(input_queue,512);
static atomic_t overflow_seen;
static uint64_t boot;
static char silicon[17];
static struct shadow_map map;
static uint32_t rejected,frames,codec_errors,renew_peak_us,loop_peak_us;
static int map_failure;
static void note_peak(uint32_t *peak,uint64_t delta){
    uint64_t us=delta/16;
    if(us>*peak)*peak=us>UINT32_MAX?UINT32_MAX:(uint32_t)us;
}
static const struct device *console=DEVICE_DT_GET(DT_CHOSEN(zephyr_console));
static const struct device *bus=DEVICE_DT_GET(DT_NODELABEL(uart0));
static char bus_output[8192];
static size_t bus_size,bus_at;
static atomic_t bus_busy;
static char usb_output[8192];
static atomic_t usb_busy;
static uint32_t usb_skipped,bus_skipped;
K_SEM_DEFINE(bridge_pending,0,1);
static bool usb_connected(void){
    uint32_t dtr=0;
    return device_is_ready(console)&&!uart_line_ctrl_get(console,UART_LINE_CTRL_DTR,&dtr)&&dtr;
}
/* CDC polling can take longer than the entire arm window. Only this
 * low-priority worker drains the single bounded, immutable line. */
static void usb_tx(void *a,void *b,void *c){
    for(;;){
        k_sem_take(&bridge_pending,K_FOREVER);
        if(usb_connected())
            for(const char *p=usb_output;*p;p++)uart_poll_out(console,*p);
        atomic_clear(&usb_busy);
    }
}
K_THREAD_DEFINE(bridge_usb,2048,usb_tx,NULL,NULL,NULL,12,0,0);
static int bus_error;



static void bus_irq(const struct device *dev,void *unused){
    (void)unused;
    if(!uart_irq_update(dev))return;
    if(uart_irq_rx_ready(dev)){
        uint8_t buffer[64];int len;
        while((len=uart_fifo_read(dev,buffer,sizeof buffer))>0)
            if(ring_buf_put(&input_queue,buffer,len)!=(unsigned)len)atomic_set(&overflow_seen,1);
    }
    if(!uart_irq_tx_ready(dev))return;
    int n=uart_fifo_fill(dev,(const uint8_t *)bus_output+bus_at,bus_size-bus_at);
    if(n>0)bus_at+=(size_t)n;
    if(bus_at==bus_size){uart_irq_tx_disable(dev);atomic_clear(&bus_busy);}
}
static void bus_line(const char *s){
    /* The header UART drains in interrupts. Telemetry never waits for a host
     * or holds up the PPS planner while a complete line crosses 115200 baud. */
    size_t size=strlen(s);
    if(!bus_error&&size<sizeof bus_output&&atomic_cas(&bus_busy,0,1)){
        memcpy(bus_output,s,size);bus_at=0;bus_size=size;uart_irq_tx_enable(bus);
    }else ++bus_skipped;
}
static void usb_line(const char *s){
    if(!usb_connected())return;
    size_t size=strlen(s);
    if(size<sizeof usb_output&&atomic_cas(&usb_busy,0,1)){
        memcpy(usb_output,s,size+1);k_sem_give(&bridge_pending);
    }else ++usb_skipped;
}
static void line(const char *s){bus_line(s);usb_line(s);}
static const nrfx_timer_t timer = NRFX_TIMER_INSTANCE(3);
#ifdef MHAT_CONTROLLER_CHECK
static uint64_t clock_now(void){
    struct r2_capture c;
    if(!r2_capture_now(&c))sys_reboot(SYS_REBOOT_COLD);
    return c.tick;
}
static int start_clock(void){return mhat_external_clock();}
#else
static struct onoff_client client;
static uint64_t ticks;
static uint32_t raw;
static uint64_t clock_now(void){
    uint32_t current=nrfx_timer_capture(&timer,2);
    ticks+=(uint32_t)(current-raw);raw=current;return ticks;
}
static int start_clock(void){
    struct onoff_manager *manager=z_nrf_clock_control_get_onoff(CLOCK_CONTROL_NRF_SUBSYS_HF);
    sys_notify_init_spinwait(&client.notify);
    if(onoff_request(manager,&client)<0)return -EIO;
    int result=-EAGAIN;
    for(unsigned i=0;i<25;i++) {
        if(!sys_notify_fetch_result(&client.notify,&result))break;
        k_sleep(K_MSEC(1));
    }
    if(result)return result;
    nrfx_timer_config_t config=NRFX_TIMER_DEFAULT_CONFIG(16000000);
    config.bit_width=NRF_TIMER_BIT_WIDTH_32;
    if(nrfx_timer_init(&timer,&config,NULL)!=NRFX_SUCCESS)return -EIO;
    nrfx_timer_enable(&timer);
    clock_now();return 0;
}
#endif
/* CC1 and CC5 are reserved for the controller ADDRESS and END routes.
 * CC0 is free in this direction because the M-HAT has no local GNSS PPS. */
static nrf_ppi_channel_t rise,fall;
static nrf_ppi_channel_group_t group;
static uint8_t channel;
static const nrfx_gpiote_t gpiote=NRFX_GPIOTE_INSTANCE(0);
#define PPS_PIN 34u
static int start_markers(void){
    if(!nrfx_gpiote_init_check(&gpiote))return -ENODEV;
    if(nrfx_gpiote_channel_alloc(&gpiote,&channel)!=NRFX_SUCCESS||
       nrfx_ppi_channel_alloc(&rise)!=NRFX_SUCCESS||nrfx_ppi_channel_alloc(&fall)!=NRFX_SUCCESS||
       nrfx_ppi_group_alloc(&group)!=NRFX_SUCCESS)return -ENOMEM;
    nrf_gpio_cfg_output(PPS_PIN);nrf_gpio_pin_clear(PPS_PIN);
    nrf_gpiote_task_configure(NRF_GPIOTE,channel,PPS_PIN,NRF_GPIOTE_POLARITY_TOGGLE,NRF_GPIOTE_INITIAL_VALUE_LOW);
    nrf_gpiote_task_enable(NRF_GPIOTE,channel);
    uint32_t set=nrf_gpiote_task_address_get(NRF_GPIOTE,(nrf_gpiote_task_t)(NRF_GPIOTE_TASK_SET_0+4*channel));
    uint32_t clr=nrf_gpiote_task_address_get(NRF_GPIOTE,(nrf_gpiote_task_t)(NRF_GPIOTE_TASK_CLR_0+4*channel));
    if(nrfx_ppi_channel_assign(rise,nrf_timer_event_address_get(NRF_TIMER3,NRF_TIMER_EVENT_COMPARE4),set)!=NRFX_SUCCESS||
       nrfx_ppi_channel_assign(fall,nrf_timer_event_address_get(NRF_TIMER3,NRF_TIMER_EVENT_COMPARE0),clr)!=NRFX_SUCCESS||
       nrfx_ppi_channels_include_in_group((1u<<rise)|(1u<<fall),group)!=NRFX_SUCCESS||
       nrfx_ppi_channel_fork_assign(fall,nrf_ppi_task_address_get(NRF_PPI,nrf_ppi_group_disable_task_get(NRF_PPI,group)))!=NRFX_SUCCESS)return -EIO;
    return 0;
}
static bool pins_ready;
static void drain(void){
    if(!pins_ready)return;
    nrfx_ppi_group_disable(group);
    nrf_gpiote_task_trigger(NRF_GPIOTE,(nrf_gpiote_task_t)(NRF_GPIOTE_TASK_CLR_0+4*channel));
}
static void marker(uint64_t hi){
    drain();nrf_timer_event_clear(NRF_TIMER3,NRF_TIMER_EVENT_COMPARE4);
    nrf_timer_event_clear(NRF_TIMER3,NRF_TIMER_EVENT_COMPARE0);
    nrf_timer_cc_set(NRF_TIMER3,NRF_TIMER_CC_CHANNEL4,(uint32_t)hi);
    nrf_timer_cc_set(NRF_TIMER3,NRF_TIMER_CC_CHANNEL0,(uint32_t)(hi+160000));
    nrfx_ppi_group_enable(group);
}
/* Signed GS observations select no runtime authority. Only the current
 * ambient context is displayed. Never persist or reuse a mesh admission. */
static struct k_spinlock gs_lock;
static bool pending;
static struct gm7_owner owner;
static uint8_t control[GM7_MAX_AD_BYTES];
static size_t control_len;
static uint32_t control_raw,observations,announcements,joins;
static uint64_t owner_at;
static uint64_t ids[4],next_slot;
static struct r2_group_config test_group;
static uint8_t gs[R2_ROLE_AD_BYTES];
static uint64_t context,incumbent,incarnation,last_role;
static uint32_t gs_sequence,roles;
static bool parse(struct bt_data *d,void *ignored){
    if(d->type==BT_DATA_MANUFACTURER_DATA&&d->data_len>=40&&
       d->data_len<=sizeof control-2&&!memcmp(d->data,"\xff\xffG7V4",6)){
        k_spinlock_key_t key=k_spin_lock(&gs_lock);
        control_raw=nrfx_timer_capture(&timer,3);
        control_len=d->data_len+2;control[0]=control_len-1;control[1]=0xff;
        memcpy(control+2,d->data,d->data_len);
        k_spin_unlock(&gs_lock,key);return false;
    }
    if(d->type!=BT_DATA_MANUFACTURER_DATA||d->data_len!=sizeof gs-2||
       memcmp(d->data,"\xff\xffGS",4))return true;
    k_spinlock_key_t k=k_spin_lock(&gs_lock);
    gs[0]=sizeof gs-1;gs[1]=0xff;memcpy(gs+2,d->data,sizeof gs-2);
    pending=true;k_spin_unlock(&gs_lock,k);return false;
}
static void received(const struct bt_le_scan_recv_info *info,struct net_buf_simple *ad){
    bt_data_parse(ad,parse,NULL);
}
static struct bt_le_scan_cb callbacks={.recv=received};
static void observe_role(uint64_t now){
    uint8_t w[sizeof gs];
    k_spinlock_key_t k=k_spin_lock(&gs_lock);
    bool ready=pending;
    if(ready){memcpy(w,gs,sizeof w);pending=false;}
    k_spin_unlock(&gs_lock,k);
    if(!ready)return;
    struct r2_group_config g={.id=r2_group_get(w+8,8),.epoch=MHAT_KEY_EPOCH,.psk=MHAT_PSK};
    struct r2_role_record r;
    if(r2_role_decode(&r,w,sizeof w,&g))return;
    if(context==g.id&&incumbent==r.root&&incarnation==r.root_boot&&r.sequence<=gs_sequence)return;
    if(context!=g.id){
        shadow_drop(&map);
        if(gm7_owner_init(&owner,&g,ids[0],boot,true,now/16)){++codec_errors;return;}
        owner_at=0;
    }
    context=g.id;incumbent=r.root;incarnation=r.root_boot;gs_sequence=r.sequence;
    last_role=now;++roles;
}
/* Private in-RAM codec loopback, with independent ephemeral material.
 * A passive observer has no RADIO TX ADDRESS. Never fabricate one. */
static void observe_owner(uint64_t now){
    if(!context)return;
    uint8_t wire[GM7_MAX_AD_BYTES];
    k_spinlock_key_t k=k_spin_lock(&gs_lock);
    size_t n=control_len;uint32_t raw_rx=control_raw;
    if(n){memcpy(wire,control,n);control_len=0;}
    k_spin_unlock(&gs_lock,k);
    /* Callback age is only an observation. No physical radio phase claim. */
    uint32_t age=(uint32_t)now-raw_rx;
    if(n&&age<1600000&&now>=age&&
       !gm7_owner_receive(&owner,wire,n,NULL,(now-age)/16,now/16)){
        ++observations;
        if(wire[9]==GM7_ANNOUNCE)++announcements;
    }
    if(now<owner_at)return;
    owner_at=now+160000;
    struct gm7_source source=shadow_source(&map,now);
    struct gm7_preparation prep={0};
    gm7_owner_update(&owner,&source,&prep,now/16);
    if(owner.serving||owner.armed||owner.reserved||gm7_owner_output(&owner,now/16)){
        ++codec_errors;shadow_drop(&map);
    }
}
static uint32_t publication;
static void rehearse(uint64_t now){
    uint64_t utc;
    if(!shadow_utc(&map,now,&utc)){next_slot=0;return;}
    if(now<next_slot)return;
    next_slot=(next_slot&&now-next_slot<1000000?next_slot:now)+1000000;
    uint64_t created=now*125/2;
    if(publication==UINT32_MAX){++codec_errors;shadow_drop(&map);return;}
    struct r2_relay_packet p={
        .origin={.root=0,.relay=1,.boot=boot,.source_epoch=map.epoch,
            .created_ns=created,.expires_ns=(map.tick+SHADOW_TTL)*125/2,
            .frame_ns=created,.utc_offset_ns=(int64_t)(utc-created)},
        .route={.boot=boot,.train=map.epoch,.publication=++publication,
            .capture_epoch=1,.map_generation=1,.bound_ns=UINT32_MAX}};
    uint8_t proof[32],ad[R2_RELAY_AD_BYTES];
    struct r2_relay_packet decoded;
    if(r2_group_origin_sign3(proof,&p.origin,&test_group,ids)||
       r2_group_relay_encode3(ad,&p,proof,&test_group,ids)||
       r2_group_relay_decode3(&decoded,ad,sizeof ad,&test_group,ids)||
       decoded.route.publication!=p.route.publication||decoded.origin.boot!=boot||decoded.count||
       decoded.origin.created_ns+decoded.origin.utc_offset_ns!=utc||
       decoded.origin.expires_ns!=p.origin.expires_ns){
        ++codec_errors;shadow_drop(&map);return;
    }
    ad[40]^=1;
    if(!r2_group_relay_decode3(&decoded,ad,sizeof ad,&test_group,ids)){
        ++codec_errors;shadow_drop(&map);return;
    }
    if(!(frames%16)){
        if(!shadow_join(&test_group,ids[0],boot,now/16)){
            ++codec_errors;shadow_drop(&map);return;
        }
        ++joins;
    }
    ++frames;
}
static uint64_t nonce,edge,request_at;
static uint32_t seq,accepted;
static bool armed,waiting;
static void challenge(void){
    do{sys_rand_get(&nonce,sizeof nonce);}while(!nonce);
}
static void deny(int cause){
    map_failure=cause;
    shadow_drop(&map);waiting=false;armed=false;drain();challenge();++rejected;
}
/* Isolated internal UART. Little-endian boot, single-use challenge, sequence,
 * echoed compare, PHC TAI and peer. CRC detects corruption, not identity. */
static void command(const uint8_t *b,uint64_t now){
    uint64_t token=r2_group_get(b+12,8),tick=r2_group_get(b+24,8);
    uint64_t tai=r2_group_get(b+32,8),peer=r2_group_get(b+40,8);
    uint32_t n=r2_group_get(b+20,4);
    if(r2_group_get(b+4,8)!=boot||token!=nonce||!n||crc32_ieee(b,48)!=r2_group_get(b+48,4)){
        deny(1);return;
    }
#ifdef MHAT_BRIDGE
    if(!armed&&!waiting&&!map.count&&mhat_mode_frame(b,"SWP1",boot,nonce)){
        drain();shadow_drop(&map);bt_le_scan_stop();sys_reboot(SYS_REBOOT_COLD);
    }
#endif
    if(!memcmp(b,"PRB1",4)&&!armed&&!waiting&&!tick&&!tai&&!peer&&n>seq&&
       now-request_at>SHADOW_HZ/10){
        request_at=now;seq=n;edge=now+SHADOW_HZ/25;
        marker(edge);armed=true;return;
    }
    if(!memcmp(b,"TAI1",4)&&waiting&&n==seq&&tick==edge){
        if(map.count&&now>=map.tick)note_peak(&renew_peak_us,now-map.tick);
        if(!shadow_observe(&map,tick,now,tai,peer)){deny(2);return;}
        map_failure=0;
        waiting=false;++accepted;challenge();return;
    }
    deny(3);
}
static void process(uint64_t now){
    static uint8_t b[52];static unsigned at;
    static uint64_t first;
    if(atomic_cas(&overflow_seen,1,0)||(at&&now-first>SHADOW_HZ/20)){
        at=0;deny(4);
    }
    for(unsigned i=0;i<128&&ring_buf_get(&input_queue,b+at,1)==1;i++){
        if(!at)first=now;
        if(++at==sizeof b){command(b,clock_now());at=0;}
    }
    if(armed&&now>=edge+160000){
        if(!nrf_timer_event_check(NRF_TIMER3,NRF_TIMER_EVENT_COMPARE4)||
           !nrf_timer_event_check(NRF_TIMER3,NRF_TIMER_EVENT_COMPARE0)||
           now-edge>SHADOW_HZ/20||atomic_get(&bus_busy)){deny(5);return;}
        armed=false;waiting=true;
        char msg[144];
        snprintf(msg,sizeof msg,"{\"edge\":%llu,\"seq\":%u,\"nonce\":\"%016llx\"}\n",edge,seq,nonce);
        line(msg);
    }
    if(waiting&&now-edge>=SHADOW_HZ/8)deny(6);
}
static void watchdog(void){for(unsigned i=0;i<8;i++)if(NRF_WDT->RREN&(1u<<i))NRF_WDT->RR[i]=0x6e524635;}
static void commands(uint64_t boot){
    static char input[192];static size_t at;static bool overflow;
    unsigned char c;
    /* USB possession is the control boundary. No UART or BLE DFU handler.
     * Every request binds exact factory ID, full installed source and boot. */
    for(unsigned i=0;i<256&&!uart_poll_in(console,&c);i++){
        if(c=='\r')continue;
        if(c!='\n'){if(at+1<sizeof input)input[at++]=(char)c;else overflow=true;continue;}
        input[at]=0;char expected[180];
        snprintf(expected,sizeof expected,"dfu %s %s %016llx",MHAT_PARTICLE_ID,MHAT_SOURCE_SHA,(unsigned long long)boot);
#ifdef MHAT_COMMISSIONED_BUILD
        /* The UART parser has no path here. No credentials are printed. */
        if(!overflow&&(at==151||at==183)&&!memcmp(input,"permit ",7)&&!armed&&!waiting&&
           !mhat_gm_permitted()&&owner.eligible&&!owner.failed&&!owner.stopped){
            const struct r2_group_config operator={.id=ids[0],.epoch=1,.psk=MHAT_OPERATOR_KEY};
            uint8_t wire[88];uint32_t bound;bool continuous;
            uint64_t now=clock_now();
            bool quiet=owner.initial_due&&!owner.incumbent&&last_role&&now>=last_role&&
                       now-last_role>=SHADOW_HZ*30;
            bool current=owner.incumbent&&!owner.initial_due&&last_role&&now>=last_role&&
                         now-last_role<SHADOW_HZ*5&&now/16<owner.selected_until&&
                         owner.selected.active==incumbent&&owner.selected.active_boot==incarnation;
            if(hex2bin(input+7,at-7,wire,sizeof wire)==(at-7)/2&&
               (at==151?bridge_permit(wire,&operator,&map,now,ids[0],boot,context,quiet,&bound,&continuous):
                        bridge_join(wire,&operator,&map,now,ids[0],boot,context,incumbent,incarnation,current,&bound,&continuous))){
                bt_le_scan_cb_unregister(&callbacks);
                mhat_native_begin(silicon,boot,context,&map,now,bound,continuous);
            }
        }
#endif
        if(!overflow&&!strcmp(input,expected)){
            drain();shadow_drop(&map);
            *(volatile uint32_t *)0x2003f380u=0xedfau;
            __DSB();sys_reboot(SYS_REBOOT_COLD);
        }
        at=0;overflow=false;
    }
}
static void report(int rc,uint64_t now){
    static char out[1536];
    uint64_t leader=0,publication_boot=0;
    bool hot=false;
    uint32_t refusal=0;
    int why=0,detail=0;
    uint64_t exit_boot=0;
#ifdef MHAT_COMMISSIONED_BUILD
    exit_boot=mhat_last_exit(&why,&detail);
#endif
    uint64_t utc=0;
    bool valid=!rc&&shadow_utc(&map,now,&utc);
    bool live=false,serving=false,continuous=false;
#ifdef MHAT_CONTROLLER_CHECK
    live=mhat_gm_permitted();continuous=mhat_continuous();
    serving=mhat_native_serving();
    mhat_native_role(&leader,&publication_boot,&hot,&refusal);
#endif
    /* A single field list defines both the named USB report and the compact
     * MH7 UART acknowledgment. Keep the timing path independent of USB. */
#define MH_FIELDS(F) \
        F(target,"\"mhat-b504e\"") "," \
        F(device_id,"\"%s\"") "," \
        F(particle_id,"\"%s\"") "," \
        F(boot,"\"%016llx\"") "," \
        F(source,"\"%s\"") "," \
        F(version,"\"" MHAT_VERSION "\"") "," \
        F(dfu_status,"0") "," \
        F(mode,"\"%s\"") "," \
        F(gm,"%s") "," \
        F(ble_tx,"%s") "," \
        F(error,"%d") "," \
        F(nonce,"\"%016llx\"") "," \
        F(seq,"%u") "," \
        F(accepted,"%u") "," \
        F(rejected,"%u") "," \
        F(count,"%u") "," \
        F(epoch,"%u") "," \
        F(ready,"%s") "," \
        F(tick,"%llu") "," \
        F(utc_ns,"%llu") "," \
        F(edge_tick,"%llu") "," \
        F(tai_ns,"%llu") "," \
        F(peer,"\"%016llx\"") "," \
        F(rate_ppb,"%lld") "," \
        F(residual_ns,"%lld") "," \
        F(codec_ok,"%u") "," \
        F(codec_fail,"%u") "," \
        F(gs_seen,"%u") "," \
        F(gs_age_ms,"%lld") "," \
        F(root,"\"%016llx\"") "," \
        F(context,"\"%016llx\"") "," \
        F(test_joins,"%u") "," \
        F(gm7_rx,"%u") "," \
        F(ann_rx,"%u") "," \
        F(incumbent,"%s") "," \
        F(source_dwell,"%s") "," \
        F(blockers,"%u") "," \
        F(armed,"%s") "," \
        F(serving,"%s") "," \
        F(continuous,"%s") "," \
        F(uart_skipped,"%u") "," \
        F(utc_traceable,"false") "," \
        F(unit,"\"" MHAT_UNIT "\"") "," \
        F(priority1,"%u") "," \
        F(observed_boot,"\"%016llx\"") "," \
        F(leader,"\"%016llx\"") "," \
        F(leader_boot,"\"%016llx\"") "," \
        F(hot,"%s") "," \
        F(hot_refusal,"%u") "," \
        F(last_exit,"[\"%016llx\",%d,%d]") "," \
        F(renew_peak_us,"%u") "," \
        F(loop_peak_us,"%u")
#define MH_NAMED(k,v) "\"" #k "\":" v
#define MH_VALUE(k,v) v
#define MH_REPORT(format) snprintf(out,sizeof out,format, \
        silicon,MHAT_PARTICLE_ID,boot,MHAT_SOURCE_SHA,live?"gm-trial":"ptp-shadow",serving?"true":"false",live?"true":"false",rc,nonce,seq,accepted,rejected, \
        map.count,map.epoch,valid?"true":"false",now,utc,map.tick,map.tai,map.peer, \
        map.rate_ppb,map.residual,frames,codec_errors,roles, \
        last_role?(int64_t)((now-last_role)/16000):-1LL,incumbent,context,joins,observations,announcements, \
        owner.incumbent?"true":"false",valid&&owner.eligible?"true":"false",owner.blockers, \
        owner.armed?"true":"false",serving||owner.serving?"true":"false",continuous?"true":"false",bus_skipped, \
        MHAT_GM_PRIORITY,incarnation,leader,publication_boot,hot?"true":"false",refusal,exit_boot,why,detail, \
        renew_peak_us,loop_peak_us)
    if(live){
        int size=MH_REPORT("{\"mh7\":[" MH_FIELDS(MH_VALUE) "]}\n");
        if(size<=0||(size_t)size>=sizeof out){++bus_skipped;return;}
        bus_line(out);
        if(!usb_connected())return;
    }
    int n=MH_REPORT("{" MH_FIELDS(MH_NAMED) "}\n");
    if(n>0&&(size_t)n<sizeof out){
        if(!live)bus_line(out);
        usb_line(out);
    }
#undef MH_REPORT
#undef MH_VALUE
#undef MH_NAMED
#undef MH_FIELDS
}
#ifdef MHAT_BRIDGE
/* One reset per direction change. Never inherit a controller, map, USB
 * session or PPS timer. An unattended boot can only enter passive mode. */
static bool select_receiver(void){
    int64_t until=k_uptime_get()+3000;
    int64_t next=0;
    char out[512];
    uint8_t b[52];size_t n=0;
    while(k_uptime_get()<until){
        watchdog();
        if(k_uptime_get()>=next){
            int size=snprintf(out,sizeof out,
                "{\"target\":\"mhat-b504e\",\"mode\":\"select\",\"version\":\"" MHAT_VERSION "\","
                "\"source\":\"%s\",\"particle_id\":\"%s\",\"device_id\":\"%s\","
                "\"boot\":\"%016llx\",\"nonce\":\"%016llx\",\"gm\":false,\"ble_tx\":false}\n",
                MHAT_SOURCE_SHA,MHAT_PARTICLE_ID,silicon,boot,nonce);
            if(size>0&&(size_t)size<sizeof out)line(out);
            next=k_uptime_get()+300;
        }
        n+=ring_buf_get(&input_queue,b+n,sizeof b-n);
        if(n==sizeof b){
            if(!atomic_get(&overflow_seen)&&mhat_mode_frame(b,"RCV1",boot,nonce)){
                uart_irq_rx_disable(bus);
                return true;
            }
            n=0;
        }
        k_sleep(K_MSEC(2));
    }
    challenge();
    return false;
}
int mhat_bridge_start(void){
#else
int main(void){
#endif
    if(NRF_FICR->DEVICEID[0]!=MHAT_FICR0||NRF_FICR->DEVICEID[1]!=MHAT_FICR1)return -EACCES;
    nrf_gpio_cfg_output(34);nrf_gpio_pin_clear(34);
    nrf_gpio_cfg_output(3);nrf_gpio_pin_set(3);
    if(!NRF_WDT->RUNSTATUS){NRF_WDT->CONFIG=1;NRF_WDT->CRV=5*32768;NRF_WDT->RREN=1;NRF_WDT->TASKS_START=1;}
    uint8_t hw[8];if(hwinfo_get_device_id(hw,sizeof hw)!=sizeof hw)return -ENODEV;
    for(unsigned i=0;i<8;i++)snprintf(silicon+2*i,3,"%02x",hw[i]);
    ids[0]=((uint64_t)MHAT_FICR1<<32)|MHAT_FICR0;
    do{sys_rand_get(&boot,sizeof boot);}while(!boot);
    challenge();test_group.epoch=1;test_group.id=boot;
    sys_rand_get(test_group.psk,sizeof test_group.psk);
    bus_error=device_is_ready(bus)?uart_irq_callback_user_data_set(bus,bus_irq,NULL):-ENODEV;
    if(!bus_error){uart_irq_tx_disable(bus);uart_irq_rx_enable(bus);}
#ifdef MHAT_BRIDGE
    if(!bus_error&&select_receiver())return 1;
#endif
#ifdef MHAT_COMMISSIONED_BUILD
    /* Only in the bridge direction. Keep the source pump ahead of the
     * precision (8) and GM (9) queues but below supervision (5). */
    k_thread_priority_set(k_current_get(),7);
#endif
    int rc=bus_error?bus_error:start_clock();
    if(!rc){rc=start_markers();pins_ready=!rc;}
    if(!rc)rc=bt_enable(NULL);
    if(!rc){
        bt_le_scan_cb_register(&callbacks);
        struct bt_le_scan_param scan={.type=BT_LE_SCAN_TYPE_PASSIVE,.interval=32,.window=16};
        rc=bt_le_scan_start(&scan,NULL);
    }
    (void)usb_enable(NULL);
    uint64_t last_nonce=0,last_poll=0;int64_t next=0;bool was_valid=false;
    for(;;){
        watchdog();
        if(device_is_ready(console))commands(boot);
        uint64_t now=rc?0:clock_now();
        if(!rc){
            observe_role(now);process(now);now=clock_now();
            if(last_poll&&now>=last_poll)note_peak(&loop_peak_us,now-last_poll);
            last_poll=now;
            if(map.count&&!shadow_fresh(&map,now)){
                map_failure=waiting?7:armed?8:9;
                shadow_drop(&map);
            }
#ifdef MHAT_CONTROLLER_CHECK
            bool mapped=mhat_native_update(&map,(struct r2_capture){now,1,R2_CAPTURE_NOW});
#ifdef MHAT_COMMISSIONED_BUILD
            mhat_native_poll(mapped,map.epoch,now,map_failure?map_failure:10);
#endif
            if(map.count>=SHADOW_MIN&&!mapped){++codec_errors;shadow_drop(&map);}
            if(!mhat_gm_permitted())
#endif
            {observe_owner(now);rehearse(now);}
        }
        bool valid=map.count>=SHADOW_MIN;
        if(!armed&&!waiting&&!atomic_get(&bus_busy)&&
           (nonce!=last_nonce||k_uptime_get()>=next||valid!=was_valid)){
            report(rc,now);last_nonce=nonce;next=k_uptime_get()+500;was_valid=valid;
        }
        k_sleep(K_MSEC(1));
    }
}
