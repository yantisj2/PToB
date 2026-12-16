/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
 * TIMER3 compares -> PPI -> GPIOTE SET/CLR, with hardware one-shot disable.
 * The immutable RC owner offer retains its original source/session deadlines.
 */
#include "capture.h"
#include "rc_unicast.h"
#include "usb_source.h"
#include "pps_plan.h"
#include "pps_offer.h"
#include "pps_loss.h"
#include <errno.h>
#include <limits.h>
#include <string.h>
#include <zephyr/kernel.h>
#include <nrfx_gpiote.h>
#include <nrfx_ppi.h>
#include <hal/nrf_timer.h>
#include <hal/nrf_gpio.h>
static struct k_spinlock lock;
static struct r2_uc_clock offer;
static nrf_ppi_channel_t rise,fall;
static nrf_ppi_channel_group_t group;
static uint8_t channel;
static bool ready,armed;
static uint64_t scheduled_second,last_second;
static uint32_t emitted,rejected,revision;
static uint32_t last_lead_ns,last_map_age_us,armed_revision,deferred;
/* Counts are diagnostic only. A pending compare flag is not a pin witness. */
static uint32_t arms,cancelled,cancel_compare,unplanned,late,withdrawals;
static uint64_t previous_poll;
static uint32_t max_poll_ticks;
static struct mhat_health health={.gate=MHAT_NO_OFFER};
static uint64_t armed_tick;
static bool rise_seen,armed_held,armed_dip,armed_local;
static uint32_t armed_age_us;
static bool near_edge;
static const nrfx_gpiote_t gpiote=NRFX_GPIOTE_INSTANCE(0);
#define PPS_PIN 34u /* P1.02 D2/RTS -> M-HAT -> Pi GPIO16 */
static void observe_rise(void){
    ++emitted;last_second=scheduled_second;rise_seen=true;
    if(armed_dip)++health.dip_pulses;
    if(armed_local){
        ++health.local_only_pulses;
        if(armed_age_us>health.local_only_peak_us)health.local_only_peak_us=armed_age_us;
    }
    if(armed_held){
        ++health.held_pulses;
        health.last_held_tick=armed_tick;
        health.last_held_us=armed_age_us;
        if(armed_age_us>health.peak_held_us)health.peak_held_us=armed_age_us;
    }
    mhat_loss_rise(&health.loss,armed_tick,revision);
    nrf_timer_event_clear(NRF_TIMER3,NRF_TIMER_EVENT_COMPARE4);
}
static void disarm(void) {
    if(ready)nrfx_ppi_group_disable(group);
    if(armed){
        ++cancelled;
        if(nrf_timer_event_check(NRF_TIMER3,NRF_TIMER_EVENT_COMPARE4)){
            ++cancel_compare;observe_rise();
        }
        if(!rise_seen){
            ++health.loss.revoked;
            mhat_loss_note(&health.loss,armed_tick,MHAT_CANCEL|health.gate);
        }else if(!nrf_timer_event_check(NRF_TIMER3,NRF_TIMER_EVENT_COMPARE5))
            ++health.loss.cut_short;
    }
    if(ready)nrf_gpiote_task_trigger(NRF_GPIOTE,(nrf_gpiote_task_t)(NRF_GPIOTE_TASK_CLR_0+4*channel));
    armed=false;
}
int mhat_pps_init(void) {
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
       nrfx_ppi_channel_assign(fall,nrf_timer_event_address_get(NRF_TIMER3,NRF_TIMER_EVENT_COMPARE5),clr)!=NRFX_SUCCESS||
       nrfx_ppi_channels_include_in_group((1u<<rise)|(1u<<fall),group)!=NRFX_SUCCESS||
       nrfx_ppi_channel_fork_assign(fall,nrf_ppi_task_address_get(NRF_PPI,nrf_ppi_group_disable_task_get(NRF_PPI,group)))!=NRFX_SUCCESS)return -EIO;
    ready=true;disarm();return 0;
}
void r2_usb_source_withdraw(void){mhat_publish(NULL,MHAT_NO_OFFER,0,0,0);}
void r2_usb_source_begin(uint64_t activation,uint64_t epoch){(void)activation;(void)epoch;r2_usb_source_withdraw();}
void r2_usb_source_prepare(uint64_t activation,uint64_t epoch,const struct r2_uc_clock *old){
    if(old&&old->valid&&old->capture_epoch==epoch&&activation<old->until_tick)r2_usb_source_publish(old);
    else r2_usb_source_withdraw();
}
void r2_usb_source_publish(const struct r2_uc_clock *next){
    mhat_publish(next,next&&next->valid?0:MHAT_NO_OFFER,UINT32_MAX,0,0);
}
void mhat_publish(const struct r2_uc_clock *next,uint32_t gate,uint32_t windows,uint32_t total,uint64_t tick){
    k_spinlock_key_t k=k_spin_lock(&lock);
    health.gate=gate;
    if(gate==MHAT_CAPTURE&&health.loss.due)health.loss.pending|=MHAT_CAPTURE;
    if(windows!=UINT32_MAX){health.windows=windows;health.total=total;}
    /* The same frozen map can cross the rolling threshold while held.
     * A restarted listening window always fences this exception. */
    uint32_t reason=windows==RC_STREAM_WINDOW?gate&~MHAT_SETTLING:gate;
    health.tracking_dip=false;
    if(mhat_keep_map(&offer,next,reason,tick)){
        if(!health.holding)++health.hold_entries;
        health.holding=true;
        k_spin_unlock(&lock,k);return;
    }
    if(health.holding&&reason==MHAT_EXPIRED&&tick>=mhat_output_deadline(&offer))
        ++health.hard_stops;
    health.holding=false;
    struct r2_uc_clock pin;
    if(mhat_track_dip(&offer,next,gate,windows,tick,&pin)){
        next=&pin;health.tracking_dip=true;
    }
    if((gate&&!health.tracking_dip)||!next||!next->valid){
        if((offer.valid||armed)&&revision<UINT32_MAX)++revision;
        offer=(struct r2_uc_clock){0};disarm();
    }else if(!mhat_pps_offer_same(&offer,next)){
        /* Same owner map at routine polling cadence is not a mutation. Fence
         * real changes only, matching the T096 USB publisher's contract. */
        if(revision>=UINT32_MAX-1){revision=UINT32_MAX;health.gate=MHAT_RECHECK;offer=(struct r2_uc_clock){0};disarm();}
        else {
            ++revision;
            if(offer.capture_epoch!=next->capture_epoch||memcmp(offer.scope,next->scope,16)||
               offer.origin.root!=next->origin.root||offer.origin.boot!=next->origin.boot||
               offer.origin.epoch!=next->origin.epoch||offer.origin.utc_offset!=next->origin.utc_offset||
               next->until_tick<offer.until_tick||next->session_until<offer.session_until||
               next->origin.expires<offer.origin.expires){
                health.gate=MHAT_CONTEXT;disarm();health.gate=gate;
            }
            offer=*next;
        }
    }
    k_spin_unlock(&lock,k);
}
void mhat_pps_poll(void) {
    near_edge=false;
    if(!ready)return;
    struct r2_capture now;if(!r2_capture_now(&now)){
        mhat_publish(NULL,MHAT_CAPTURE,0,0,0);return;
    }
    bool stalled=previous_poll&&now.tick>previous_poll&&now.tick-previous_poll>MHAT_PPS_ARM_MAX_TICKS;
    if(previous_poll&&now.tick>=previous_poll&&now.tick-previous_poll>max_poll_ticks)
        max_poll_ticks=(uint32_t)(now.tick-previous_poll);
    previous_poll=now.tick;
    struct r2_uc_clock snapshot;uint32_t rev;uint64_t last;bool pending;
    k_spinlock_key_t k=k_spin_lock(&lock);
    if(armed&&nrf_timer_event_check(NRF_TIMER3,NRF_TIMER_EVENT_COMPARE4)) {
        observe_rise();
    }
    if(armed&&nrf_timer_event_check(NRF_TIMER3,NRF_TIMER_EVENT_COMPARE5)) {
        armed=false;nrf_timer_event_clear(NRF_TIMER3,NRF_TIMER_EVENT_COMPARE5);
    }
    snapshot=offer;rev=revision;last=last_second;pending=armed;
    mhat_loss_note(&health.loss,now.tick,(stalled?MHAT_STALL:0)|
                   (offer.valid?0:MHAT_NO_OFFER|health.gate));
    mhat_loss_check(&health.loss,now.tick,rev);
    k_spin_unlock(&lock,k);
    uint64_t utc,hi,second;
    uint64_t deadline=mhat_output_deadline(&snapshot);
    /* The owner can commit between capture and snapshot. Retry that
     * newer map on the next poll instead of revoking it using an old tick. */
    if(snapshot.valid&&snapshot.capture_epoch==now.epoch&&now.tick<snapshot.map.effective)return;
    if(snapshot.capture_epoch!=now.epoch||!mhat_pin_project(&snapshot,now.tick,deadline,&utc,NULL)){
        if(snapshot.valid)++withdrawals;
        k=k_spin_lock(&lock);
        if(revision==rev){
            if(snapshot.valid){
                health.gate=snapshot.capture_epoch!=now.epoch?MHAT_CAPTURE:MHAT_EXPIRED;
                mhat_loss_note(&health.loss,now.tick,health.gate);
                if(health.holding&&now.tick>=deadline)++health.hard_stops;
                health.holding=health.tracking_dip=false;offer=(struct r2_uc_clock){0};
                if(revision<UINT32_MAX)++revision;
            }
            disarm();
        }
        k_spin_unlock(&lock,k);return;
    }
    /* Checked projection and binary search run with interrupts enabled. */
    if(!pending&&UINT64_C(1000000000)-utc%UINT64_C(1000000000)>UINT64_C(21000000)){
        near_edge=mhat_pps_urgent(utc);
        ++deferred;return;
    }
    if(pending)return;
    near_edge=true;
    if(!mhat_pps_plan(&snapshot,now.tick,last,&hi,&second)){
        ++unplanned;
        bool too_late=UINT64_C(1000000000)-utc%UINT64_C(1000000000)<UINT64_C(3000000);
        if(too_late)++late;
        k=k_spin_lock(&lock);
        mhat_loss_note(&health.loss,now.tick,too_late?MHAT_LATE:MHAT_PLAN);
        k_spin_unlock(&lock,k);
        return;
    }
    if(!mhat_pps_commit_ready(now.tick,hi)){++deferred;return;}
    uint32_t rise_age;
    if(!mhat_pin_project(&snapshot,hi,deadline,&utc,&rise_age)){++unplanned;return;}
    /* Count a pulse as hold-assisted even when only the falling edge
     * crosses the strict age limit. Preserve its classification on re-lock. */
    bool assisted=!mhat_utc_at(&snapshot,hi+160000,&utc);
    bool local_only=assisted&&!mhat_project(&snapshot,hi+160000,deadline,&utc,NULL);
    k=k_spin_lock(&lock);
    struct r2_capture after;
    if(!mhat_pps_revision_current(rev,revision)||armed||!r2_capture_now(&after)||after.epoch!=now.epoch||hi<=after.tick+16000){
        mhat_loss_note(&health.loss,now.tick,MHAT_RECHECK);
        ++rejected;k_spin_unlock(&lock,k);return;
    }
    disarm();nrf_timer_event_clear(NRF_TIMER3,NRF_TIMER_EVENT_COMPARE4);nrf_timer_event_clear(NRF_TIMER3,NRF_TIMER_EVENT_COMPARE5);
    nrf_timer_cc_set(NRF_TIMER3,NRF_TIMER_CC_CHANNEL4,(uint32_t)hi);
    nrf_timer_cc_set(NRF_TIMER3,NRF_TIMER_CC_CHANNEL5,(uint32_t)(hi+160000));
    last_lead_ns=(uint32_t)((hi-after.tick)*125/2);
    last_map_age_us=(uint32_t)((after.tick-snapshot.map.effective)/16);
    armed_revision=rev;armed_tick=hi;rise_seen=false;
    armed_held=assisted;armed_age_us=rise_age;armed_dip=health.tracking_dip;
    armed_local=local_only;
    scheduled_second=second;armed=true;++arms;near_edge=false;nrfx_ppi_group_enable(group);
    k_spin_unlock(&lock,k);
}
unsigned mhat_pps_poll_delay_ms(void){return near_edge?1:5;}
void mhat_pps_trace(uint32_t out[7]){
    k_spinlock_key_t k=k_spin_lock(&lock);
    out[0]=arms;out[1]=cancelled;out[2]=cancel_compare;out[3]=unplanned;
    out[4]=late;out[5]=withdrawals;out[6]=max_poll_ticks;max_poll_ticks=0;
    k_spin_unlock(&lock,k);
}
void mhat_pps_stats(uint32_t out[4],struct mhat_health *out_health){
    k_spinlock_key_t k=k_spin_lock(&lock);
    out[0]=emitted;out[1]=rejected;out[2]=armed;out[3]=offer.valid&&!health.gate;
    *out_health=health;
    k_spin_unlock(&lock,k);
}
void mhat_pps_debug(uint32_t out[5]){k_spinlock_key_t k=k_spin_lock(&lock);out[0]=last_lead_ns;out[1]=last_map_age_us;out[2]=revision;out[3]=armed_revision;out[4]=deferred;k_spin_unlock(&lock,k);}
