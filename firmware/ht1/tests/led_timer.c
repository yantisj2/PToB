/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
 * Production LED routing and timer programming at fake peripheral boundaries. */
#include <assert.h>
#include <stdio.h>
#include "capture.h"
#include "zephyr_fake.h"

enum {NRF_TIMER_CC_CHANNEL0,NRF_TIMER_CC_CHANNEL1,NRF_TIMER_CC_CHANNEL2,
      NRF_TIMER_TASK_START,NRF_TIMER_TASK_STOP,NRF_TIMER_TASK_CLEAR,NRF_TIMER_EVENT_COMPARE1};
static uint8_t led_start=2,led_end=3,led_channel=4,led_mode;
static unsigned led_pps_event=7,epoch=12,accepting=1;
static unsigned event,fork_task,enabled,compare[2],raw,started;
#define BIT(n) (1u<<(n))
#define atomic_get(p) (*(p))
#define nrf_gpio_pin_write(pin,value) ((void)0)
#define nrf_ppi_channels_disable(p,mask) (enabled&=~(mask))
#define nrf_ppi_channels_enable(p,mask) (enabled|=(mask))
#define nrf_timer_task_trigger(p,task) (started=(task)==NRF_TIMER_TASK_START)
#define nrf_gpiote_task_trigger(p,task) ((void)0)
#define nrf_timer_cc_set(p,i,v) (compare[i]=(v))
#define nrfx_ppi_channel_assign(ch,e,task) (event=(e))
#define nrfx_ppi_channel_fork_assign(ch,t) (fork_task=(t))
#define nrf_timer_task_address_get(p,t) (t)
#define nrf_timer_event_address_get(p,e) (e)
#define nrfx_timer_capture(p,c) (raw)
static struct k_spinlock lock;
#include "led_body.inc"

int main(void){
 struct r2_capture at={.tick=UINT32_MAX-159,.epoch=12,.kind=R2_CAPTURE_NOW};
 r2_capture_pps_led(true,false);
 assert(enabled==12&&event==led_pps_event&&fork_task==NRF_TIMER_TASK_START&&compare[0]==125000);
 raw=160; /* 20 us elapsed across the 32-bit HF counter wrap. */
 ht1_led_schedule(at,10000);
 assert(enabled==12&&event==NRF_TIMER_EVENT_COMPARE1&&!fork_task&&started);
 assert(compare[1]==9980&&compare[0]==134980);
 ht1_led_schedule(at,20);assert(!enabled&&!started);
 at.epoch=11;ht1_led_schedule(at,10000);assert(!enabled&&!started);
 r2_capture_pps_led(true,false);
 assert(enabled==12&&event==led_pps_event&&fork_task==NRF_TIMER_TASK_START&&compare[0]==125000);
 r2_capture_pps_led(false,false);assert(!enabled&&!started);
 puts("PASS LED TIMER2 routing, 125 ms pulse, elapsed compensation, wrap, stale epoch and GNSS restore");
}
