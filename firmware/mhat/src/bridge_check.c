/* Copyright 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
 * Native external-clock adapter. No T096 GNSS, LoRa or retained-RAM witness. */
#ifdef MHAT_CONTROLLER_CHECK
#include "gm7_source.h"
#include "health.h"
#include "time_service.h"
#include "bridge_source.h"
#include "service_backends.h"
#include "gm7_controller.h"
#include "gm7_clock.h"
#include "capture.h"
#include "mhat_private.h"
#include <zephyr/kernel.h>
#include <zephyr/bluetooth/bluetooth.h>
#include <errno.h>
#include <string.h>
#include <zephyr/sys/reboot.h>
static struct r2_source_clock live;
static struct r2_clock external;
static atomic_t permitted;
static uint32_t source_epoch;
static uint64_t end_tick;
static struct r2_service_status status;

void r2_health_operation(unsigned lane,unsigned operation,int result){}
void r2_health_gm_witness(bool enabled){}
void r2_lora_origin(bool active,uint64_t incarnation,uint32_t epoch){}
int r2_gnss_input_error(void){return -ENODEV;}
bool mhat_gm_permitted(void){return atomic_get(&permitted)!=0;}
void r2_time_source_snapshot(struct r2_source_clock *out){*out=live;}
int gm7_source_snapshot(struct gm7_source *out,const struct r2_clock *clock,
                        const struct r2_source_clock *map,struct r2_capture at,uint64_t sampled){
    memset(out,0,sizeof *out);
    if(!mhat_gm_permitted()||clock->stopped||clock->fatal||!clock->view.source_available||
       at.kind!=R2_CAPTURE_NOW||at.epoch>UINT32_MAX||!map->count||
       map->utc_source_epoch!=source_epoch||clock->view.source_epoch!=source_epoch)return 0;
    const struct r2_source_map *last=&map->maps[(map->head+R2_SOURCE_MAP_HISTORY-1)%R2_SOURCE_MAP_HISTORY];
    int64_t utc;
    uint64_t until=last->until<end_tick?last->until:end_tick;
    if(at.tick>=until||until-at.tick<=16000||
       !r2_source_utc_read(map,at,source_epoch,&utc))return 0;
    /* Called immediately after the GM worker's fresh kernel/HF bridge.
     * Subtract 1 ms for the kernel enclosure and the 500 ppm LF clock. */
    *out=(struct gm7_source){.sampled_us=sampled,.until_us=sampled+(until-at.tick)/16-1000,
        .utc_us=(uint64_t)utc/1000,.source_gen=source_epoch,.capture_gen=(uint32_t)at.epoch,
        .association_gen=source_epoch,.quality={MHAT_GM_PRIORITY,2,255,MHAT_GM_PRIORITY,65535},
        .physical_ready=true,.utc_available=true,.ptp_shadow=true};
    return 0;
}
bool mhat_native_update(const struct shadow_map *m,struct r2_capture at){
    if(m->tick!=live.last_edge||!shadow_fresh(m,at.tick)||!m->count){
        bool ok=bridge_publish(&live,m,at);
        if(mhat_gm_permitted()){
            external.view.source_available=ok&&m->epoch==source_epoch&&at.tick<end_tick;
            external.view.source_epoch=source_epoch;
            external.view.mono_us=k_ticks_to_us_floor64(k_uptime_ticks());
            r2_normal_service_clock(&external);
        }
    }
    return live.utc_bound&&live.count&&live.utc_source_epoch==m->epoch;
}
#ifdef MHAT_COMMISSIONED_BUILD
/* Diagnostic only. Never use retained bytes as clock or election authority.
 * A bootloader or cold power cycle may discard this record. */
static __noinit volatile struct {
    uint64_t boot;
    int32_t reason,detail;
    uint32_t check;
} last_exit;
static uint64_t authorized_boot;
static uint32_t exit_check(uint64_t boot,int32_t why,int32_t detail){
    return 0x4d483735u^(uint32_t)boot^(uint32_t)(boot>>32)^
           (uint32_t)why^((uint32_t)detail*31u);
}
uint64_t mhat_last_exit(int *why,int *detail){
    if(!last_exit.boot||!last_exit.check||
       last_exit.check!=exit_check(last_exit.boot,last_exit.reason,last_exit.detail))return 0;
    *why=last_exit.reason;*detail=last_exit.detail;
    return last_exit.boot;
}
static void reset_passive(int why,int detail){
    atomic_clear(&permitted);
    last_exit.check=0;
    last_exit.boot=authorized_boot;last_exit.reason=why;last_exit.detail=detail;
    last_exit.check=exit_check(authorized_boot,why,detail);
    __DSB();
    r2_gm7_controller_source(0,false);r2_gm7_controller_cancel(0);
    r2_normal_service_stop();
    sys_reboot(SYS_REBOOT_COLD);
}
void mhat_native_begin(const char *silicon,uint64_t boot,uint64_t context,
                       const struct shadow_map *m,uint64_t tick,uint32_t bound,bool continuous){
    struct r2_identity id={.battery=-1,.boot=boot};
    struct r2_enrollment e={.group={.id=context,.epoch=MHAT_KEY_EPOCH,.psk=MHAT_PSK},
                            .local_capabilities=3,.map_bound_us=bound};
    if(!live.utc_bound||!live.count||live.utc_source_epoch!=m->epoch||
       !shadow_fresh(m,tick)||!bound||bound>50000||!context||mhat_gm_permitted())return;
    strcpy(id.silicon,silicon);
    strcpy(id.unit,MHAT_UNIT);
    source_epoch=m->epoch;
    authorized_boot=boot;
    /* GM02 stays within this map epoch. Each wired map still expires
     * independently after 300 ms. Only a new USB grant can restart. */
    end_tick=continuous?UINT64_MAX:tick+SHADOW_HZ*600;
    if(bt_le_scan_stop()||bt_disable())sys_reboot(SYS_REBOOT_COLD);
    if(r2_normal_service_configure(&id,&e)||r2_normal_service_name(id.unit)||
       bt_enable(NULL))sys_reboot(SYS_REBOOT_COLD);
    struct r2_capture now;
    if(!r2_capture_now(&now)||!shadow_fresh(m,now.tick))sys_reboot(SYS_REBOOT_COLD);
    atomic_set(&permitted,1);
    external.view.source_available=true;
    external.view.source_epoch=source_epoch;
    external.view.mono_us=k_ticks_to_us_floor64(k_uptime_ticks());
    r2_normal_service_clock(&external);
    int rc=r2_normal_service_run(k_uptime_get());
    if(rc)reset_passive(1,rc);
}
void mhat_native_poll(bool valid,uint32_t epoch,uint64_t tick,int map_detail){
    if(!mhat_gm_permitted())return;
    int fault=r2_capture_error();
    if(!valid||epoch!=source_epoch||tick>=end_tick||fault){
        reset_passive(fault?5:epoch!=source_epoch?3:tick>=end_tick?4:2,
                      fault||epoch!=source_epoch||tick>=end_tick?fault:map_detail);
        return;
    }
    static uint64_t due;
    if(tick>=due){
        due=tick+SHADOW_HZ/20;
        r2_normal_service_snapshot(&status);
        if(status.error||status.closed)reset_passive(status.error?6:7,status.error);
    }
}
#endif
bool mhat_continuous(void){return mhat_gm_permitted()&&end_tick==UINT64_MAX;}
bool mhat_native_serving(void){return mhat_gm_permitted()&&status.serving;}
void mhat_native_role(uint64_t *root,uint64_t *boot,bool *hot,uint32_t *refusal){
    if(!mhat_gm_permitted())return;
    *root=status.root==1?status.identities[1]:status.serving?status.identities[0]:0;
    *boot=status.root_boot;
    *hot=status.hot_ready&&!status.serving;
    *refusal=status.hot_refusal;
}
#endif
