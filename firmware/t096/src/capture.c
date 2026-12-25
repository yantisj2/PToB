#if defined(R2_GM7_NATIVE)
#include "gm7_clock.h"
#include "gm7_controller.h"
#endif
/* SPDX-License-Identifier: Apache-2.0
 * Pinned nRF52840 capture adapter: Zephyr owns GPIOTE IRQ; nrfx allocates PPI
 * excluding the compiled controller mask. No CLOCK/RADIO task writes.
 */
#include "capture.h"
#ifndef R2_DC_PROFILE
#include "radio_capture.h"
#include "radio_nrf5_resources.h"
#endif
#include <errno.h>
#include <nrfx_gpiote.h>
#include "r2_ppi.h"
#include <nrfx_timer.h>
#ifndef R2_DC_PROFILE
#include <hal/nrf_radio.h>
#endif
#ifdef R2_USB_SOF_PROBE
#include <hal/nrf_usbd.h>
BUILD_ASSERT(NRF_TIMER_CC_CHANNEL3==3);
BUILD_ASSERT(USBD_FRAMECNTR_FRAMECNTR_Msk==0x7ffu);
static nrf_ppi_channel_t usb_channel;
static bool usb_owned;
#endif
#include <zephyr/drivers/clock_control/nrf_clock_control.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/onoff.h>
#define R2_LOCK_UNIT 4u
#include "health_lock.h"
BUILD_ASSERT(!DT_NODE_HAS_STATUS(DT_NODELABEL(timer3), okay));
BUILD_ASSERT(IS_ENABLED(CONFIG_SOC_NRF52840));
#ifndef R2_DC_PROFILE
BUILD_ASSERT(EVENT_TIMER_ID != 3);
/* Pinned non-single timer profile uses TIMER0+TIMER1. Other profiles require a
 * new resource audit before selecting this application timer. */
BUILD_ASSERT(!IS_ENABLED(CONFIG_BT_CTLR_SW_SWITCH_SINGLE_TIMER));
BUILD_ASSERT(!IS_ENABLED(CONFIG_BT_CTLR_TIFS_HW));
#endif
#ifdef __ZEPHYR__
static nrfx_timer_t timer = NRFX_TIMER_INSTANCE(NRF_TIMER3);
/* nrfx 4 stores channel ownership in the GPIO driver's instance. */
static nrfx_gpiote_t *capture_gpiote(void)
{
 return gpio_nrf_gpiote_by_port_get(DEVICE_DT_GET(DT_NODELABEL(gpio0)));
}
#else
static const nrfx_timer_t timer = NRFX_TIMER_INSTANCE(3);
static const nrfx_gpiote_t gpiote = NRFX_GPIOTE_INSTANCE(0);
static const nrfx_gpiote_t *capture_gpiote(void){return &gpiote;}
#endif
static struct onoff_client client;
static struct onoff_manager *manager;
static struct gpio_dt_spec pin;
static struct k_spinlock lock;
static nrf_ppi_channel_t channel;
#if !defined(R2_DC_PROFILE) && !defined(R2_PC_PROFILE)
static nrf_ppi_channel_t lora_channel;
static nrf_ppi_channel_group_t lora_group;
static bool lora_owned,lora_group_owned,lora_armed;
BUILD_ASSERT(TIMER3_CC_NUM >= 5);
#endif
#ifndef R2_DC_PROFILE
static nrf_ppi_channel_t radio_channel;
static bool radio_owned,radio_enabled;
#if defined(R2_GM7_NATIVE)
static nrf_ppi_channel_t gm7_end_route;
static bool gm7_end_owned,gm7_enabled;
BUILD_ASSERT(TIMER3_CC_NUM>=6);
#endif
#endif
static bool requested, timer_owned, ppi_owned, used, pending;
static atomic_t accepting, error;
static uint64_t epoch, extended;
static uint32_t previous_raw;
static int64_t request_at, previous_mono;
static void fault(int rc) {
#if defined(R2_GM7_NATIVE)
  r2_gm7_clock_invalidate();
#endif
  if (rc)
    atomic_cas(&error, 0, rc);
  atomic_clear(&accepting);
}
int r2_capture_error(void) { return atomic_get(&error); }
#ifdef R2_HT1
/* P0.16 is the active-low LED. TIMER2 belongs solely to this one-shot. */
#define HT1_LED_NODE DT_NODELABEL(gnss_pps_led)
#define HT1_LED_PIN DT_GPIO_PIN(HT1_LED_NODE,gpios)
BUILD_ASSERT(DT_SAME_NODE(DT_GPIO_CTLR(HT1_LED_NODE,gpios),DT_NODELABEL(gpio0)));
BUILD_ASSERT(DT_GPIO_FLAGS(HT1_LED_NODE,gpios)==GPIO_ACTIVE_LOW);
BUILD_ASSERT(!DT_NODE_HAS_STATUS(DT_NODELABEL(timer2),okay));
BUILD_ASSERT(EVENT_TIMER_ID!=2);
static uint32_t led_pps_event;
static uint8_t led_channel=UINT8_MAX,led_start,led_end,led_mode;

static void pps_led_attach(uint32_t event)
{
  nrf_ppi_channel_t start,end;
  uint8_t output;
  if(nrfx_gpiote_channel_alloc(capture_gpiote(),&output)!=NRFX_SUCCESS)return;
  if(nrfx_ppi_channel_alloc(&start)!=NRFX_SUCCESS)goto release_output;
  if(nrfx_ppi_channel_alloc(&end)!=NRFX_SUCCESS)goto release_start;
  nrf_timer_prescaler_set(NRF_TIMER2,4); /* 1 MHz from the capture domain. */
  nrf_timer_bit_width_set(NRF_TIMER2,NRF_TIMER_BIT_WIDTH_32);
  nrf_timer_cc_set(NRF_TIMER2,NRF_TIMER_CC_CHANNEL0,125000);
  nrf_timer_shorts_set(NRF_TIMER2,NRF_TIMER_SHORT_COMPARE0_STOP_MASK|NRF_TIMER_SHORT_COMPARE0_CLEAR_MASK);
  nrf_gpiote_task_configure(NRF_GPIOTE,output,HT1_LED_PIN,NRF_GPIOTE_POLARITY_TOGGLE,NRF_GPIOTE_INITIAL_VALUE_HIGH);
  nrf_gpiote_task_enable(NRF_GPIOTE,output);
  nrf_gpio_cfg_watcher(HT1_LED_PIN);
  /* The very same event latches TIMER3 CC0 for the primary PPS timestamp. */
  (void)nrfx_ppi_channel_assign(start,event,nrf_gpiote_task_address_get(NRF_GPIOTE,nrf_gpiote_clr_task_get(output)));
  (void)nrfx_ppi_channel_fork_assign(start,nrf_timer_task_address_get(NRF_TIMER2,NRF_TIMER_TASK_START));
  (void)nrfx_ppi_channel_assign(end,nrf_timer_event_address_get(NRF_TIMER2,NRF_TIMER_EVENT_COMPARE0),
       nrf_gpiote_task_address_get(NRF_GPIOTE,nrf_gpiote_set_task_get(output)));
  led_pps_event=event;led_start=start;led_end=end;led_channel=output;
  return;
release_start:
  (void)nrfx_ppi_channel_free(start);
release_output:
  (void)nrfx_gpiote_channel_free(capture_gpiote(),output);
}

void r2_capture_pps_led(bool pulse,bool solid)
{
  bool owned=led_channel!=UINT8_MAX;
  uint8_t mode=pulse&&owned&&atomic_get(&accepting)?1:solid?2:0;
  if(led_mode==mode)return;
  led_mode=mode;
  if(!owned){nrf_gpio_pin_write(HT1_LED_PIN,!solid);return;}
  uint32_t mask=BIT(led_start)|BIT(led_end);
  nrf_ppi_channels_disable(NRF_PPI,mask);
  nrf_timer_task_trigger(NRF_TIMER2,NRF_TIMER_TASK_STOP);
  nrf_timer_task_trigger(NRF_TIMER2,NRF_TIMER_TASK_CLEAR);
  nrf_gpiote_task_trigger(NRF_GPIOTE,mode==2?nrf_gpiote_clr_task_get(led_channel):nrf_gpiote_set_task_get(led_channel));
  if(mode==1){
    nrf_timer_cc_set(NRF_TIMER2,NRF_TIMER_CC_CHANNEL0,125000);
    (void)nrfx_ppi_channel_assign(led_start,led_pps_event,nrf_gpiote_task_address_get(NRF_GPIOTE,nrf_gpiote_clr_task_get(led_channel)));
    (void)nrfx_ppi_channel_fork_assign(led_start,nrf_timer_task_address_get(NRF_TIMER2,NRF_TIMER_TASK_START));
    nrf_ppi_channels_enable(NRF_PPI,mask);
  }
}

/* TIMER2 is private to the lamp. Reuse the same two PPI channels for
 * compare-to-clear and compare-to-set, with no CPU wake at the boundary. */
void ht1_led_schedule(struct r2_capture at,uint32_t delay_us){
  r2_capture_pps_led(false,false);
  if(!delay_us||led_channel==UINT8_MAX)return;
  (void)nrfx_ppi_channel_fork_assign(led_start,0);
  (void)nrfx_ppi_channel_assign(led_start,nrf_timer_event_address_get(NRF_TIMER2,NRF_TIMER_EVENT_COMPARE1),
       nrf_gpiote_task_address_get(NRF_GPIOTE,nrf_gpiote_clr_task_get(led_channel)));
  k_spinlock_key_t key=k_spin_lock(&lock);
  if(atomic_get(&accepting)&&at.epoch==epoch){
    uint32_t age=(nrfx_timer_capture(&timer,NRF_TIMER_CC_CHANNEL2)-(uint32_t)at.tick)/16;
    if(age<delay_us){
      uint32_t start=delay_us-age;
      nrf_timer_cc_set(NRF_TIMER2,NRF_TIMER_CC_CHANNEL1,start);
      nrf_timer_cc_set(NRF_TIMER2,NRF_TIMER_CC_CHANNEL0,start+125000);
      led_mode=3;
      nrf_ppi_channels_enable(NRF_PPI,BIT(led_start)|BIT(led_end));
      nrf_timer_task_trigger(NRF_TIMER2,NRF_TIMER_TASK_START);
    }
  }
  k_spin_unlock(&lock,key);
}

bool r2_capture_pps_led_active(void)
{
  return led_channel==UINT8_MAX?led_mode==2:!nrf_gpio_pin_read(HT1_LED_PIN);
}
bool r2_capture_pps_led_available(void){return led_channel!=UINT8_MAX;}

static void pps_led_release(void)
{
  r2_capture_pps_led(false,false);
  if(led_channel==UINT8_MAX)return;
  (void)nrfx_ppi_channel_fork_assign(led_start,0);
  (void)nrfx_ppi_channel_free(led_end);
  (void)nrfx_ppi_channel_free(led_start);
  nrf_gpio_pin_set(HT1_LED_PIN);
  nrf_gpiote_task_disable(NRF_GPIOTE,led_channel);
  (void)nrfx_gpiote_channel_free(capture_gpiote(),led_channel);
  led_channel=UINT8_MAX;
}
#endif
/* IRQ and thread reads share this lock; kernel time only detects lost counter
 * continuity. The event value itself always comes from hardware CC0. */
static bool extend(uint32_t raw, int64_t now) {
  if (now < previous_mono || now - previous_mono > 1000000) {
    fault(-ESTALE);
    return false;
  }
  uint32_t delta = raw - previous_raw;
  if (delta >= UINT32_C(0x80000000) || extended > UINT64_MAX - delta) {
    fault(-ERANGE);
    return false;
  }
  extended += delta;
  previous_raw = raw;
  previous_mono = now;
#if defined(R2_GM7_NATIVE)
  r2_gm7_clock_publish(extended,raw,epoch,true);
#endif
  return true;
}
#ifdef R2_HT1
#define R2_PPS_PIN 9
#define R2_LORA_BUSY_PIN 29
#define R2_LORA_DIO_PIN 31
#else
#define R2_PPS_PIN 11
#define R2_LORA_BUSY_PIN 19
#define R2_LORA_DIO_PIN 21
#endif
int r2_capture_start(const struct gpio_dt_spec *pps, int64_t now) {
  if (used)
    return -EALREADY;
  used = true;
  pin = *pps;
  /* Only the selected board PPS endpoint may own the capture route. */
  if (pin.port != DEVICE_DT_GET(DT_NODELABEL(gpio1)) || pin.pin != R2_PPS_PIN)
    return -EINVAL;
  manager = z_nrf_clock_control_get_onoff(CLOCK_CONTROL_NRF_SUBSYS_HF);
  sys_notify_init_spinwait(&client.notify);
  int rc = onoff_request(manager, &client);
  if (rc < 0) {
    fault(rc);
    return rc;
  }
  requested = pending = true;
  request_at = now;
  return 0;
}
void r2_capture_poll(int64_t now) {
  if (pending) {
    int result = -EAGAIN;
    if (now < request_at || now - request_at >= 20000) {
      fault(-ETIMEDOUT);
      pending = false;
      (void)r2_capture_stop();
      return;
    }
    if (sys_notify_fetch_result(&client.notify, &result))
      return;
    pending = false;
    if (result) {
      fault(result);
      (void)r2_capture_stop();
      return;
    }
    nrfx_timer_config_t config = NRFX_TIMER_DEFAULT_CONFIG(16000000);
    config.bit_width = NRF_TIMER_BIT_WIDTH_32;
    config.mode = NRF_TIMER_MODE_TIMER;
    int rc = nrfx_timer_init(&timer, &config, NULL) == NRFX_SUCCESS ? 0 : -EIO;
    if (!rc)
      timer_owned = true;
    if (!rc) {
      rc = nrfx_ppi_channel_alloc(&channel) == NRFX_SUCCESS ? 0 : -ENOMEM;
      if (!rc)
        ppi_owned = true;
    }
#ifndef R2_DC_PROFILE
    if (!rc) {
      rc = nrfx_ppi_channel_alloc(&radio_channel) == NRFX_SUCCESS ? 0 : -ENOMEM;
      if (!rc) radio_owned = true;
    }
    if (!rc && nrfx_ppi_channel_assign(radio_channel,
          nrf_radio_event_address_get(NRF_RADIO,NRF_RADIO_EVENT_ADDRESS),
          nrfx_timer_capture_task_address_get(&timer,1)) != NRFX_SUCCESS)
      rc = -EIO;
#endif
#if defined(R2_GM7_NATIVE)
    if(!rc){rc=nrfx_ppi_channel_alloc(&gm7_end_route)==NRFX_SUCCESS?0:-ENOMEM;if(!rc)gm7_end_owned=true;}
    if(!rc&&nrfx_ppi_channel_assign(gm7_end_route,
      nrf_radio_event_address_get(NRF_RADIO,NRF_RADIO_EVENT_END),
      nrfx_timer_capture_task_address_get(&timer,5))!=NRFX_SUCCESS)rc=-EIO;
#endif
    /* Disable retains the GPIO driver's allocated IN channel. Re-enable clears
     * stale event state before its event and IRQ are enabled in the pinned
     * driver. */
    if (!rc)
      rc = gpio_pin_interrupt_configure_dt(&pin, GPIO_INT_DISABLE);
    uint8_t gchannel = 0;
    if (!rc && nrfx_gpiote_channel_get(capture_gpiote(), NRF_GPIO_PIN_MAP(1, R2_PPS_PIN),
                                       &gchannel) != NRFX_SUCCESS)
      rc = -ENOTSUP;
    uint32_t event = 0;
    if (!rc) {
      event =
          nrfx_gpiote_in_event_address_get(capture_gpiote(), NRF_GPIO_PIN_MAP(1, R2_PPS_PIN));
      if (event != nrf_gpiote_event_address_get(
                       capture_gpiote()->p_reg, nrf_gpiote_in_event_get(gchannel)))
        rc = -ENOTSUP;
    }
    if (!rc && nrfx_ppi_channel_assign(channel, event,
                                       nrfx_timer_capture_task_address_get(
                                           &timer, 0)) != NRFX_SUCCESS)
      rc = -EIO;
#ifdef R2_USB_SOF_PROBE
    if(!rc){
      rc=nrfx_ppi_channel_alloc(&usb_channel)==NRFX_SUCCESS?0:-ENOMEM;
      if(!rc)usb_owned=true;
    }
    if(!rc&&nrfx_ppi_channel_assign(usb_channel,
          nrf_usbd_event_address_get(NRF_USBD,NRF_USBD_EVENT_SOF),
          nrfx_timer_capture_task_address_get(&timer,3))!=NRFX_SUCCESS)rc=-EIO;
#endif
    if (!rc) {
      nrfx_timer_enable(&timer);
      previous_raw = nrfx_timer_capture(&timer, NRF_TIMER_CC_CHANNEL2);
      extended = previous_raw;
      previous_mono = now;
      ++epoch;
#ifndef R2_DC_PROFILE
      rc = r2_radio_capture_enable((uint32_t)epoch,radio_channel);
      if (!rc) radio_enabled = true;
#if defined(R2_GM7_NATIVE)
      if(!rc){rc=r2_gm7_capture_enable((uint32_t)epoch,radio_channel,gm7_end_route);if(!rc)gm7_enabled=true;}
#endif
#endif
      if (!rc && nrfx_ppi_channel_enable(channel) != NRFX_SUCCESS)
        rc = -EIO;
#ifdef R2_USB_SOF_PROBE
      if(!rc&&nrfx_ppi_channel_enable(usb_channel)!=NRFX_SUCCESS)rc=-EIO;
#endif
      if (!rc){
        atomic_set(&accepting, 1);
#if defined(R2_GM7_NATIVE)
        k_spinlock_key_t gm7_key=k_spin_lock(&lock);
        r2_gm7_clock_begin((uint32_t)epoch);
        r2_gm7_clock_publish(extended,previous_raw,epoch,true);
        k_spin_unlock(&lock,gm7_key);
#endif
      }
    }
    int gpio_rc =
        gpio_pin_interrupt_configure_dt(&pin, GPIO_INT_EDGE_TO_ACTIVE);
    if (!rc)
      rc = gpio_rc;
    uint8_t after = 255;
    if (!rc && (nrfx_gpiote_channel_get(capture_gpiote(), NRF_GPIO_PIN_MAP(1, R2_PPS_PIN),
                                        &after) != NRFX_SUCCESS ||
                after != gchannel))
      rc = -EFAULT;
    if (rc) {
      fault(rc);
      (void)r2_capture_stop();
      return;
    }
#ifdef R2_HT1
    pps_led_attach(event);
#endif
  }
  if (atomic_get(&accepting)) {
    k_spinlock_key_t key = k_spin_lock(&lock);
    (void)extend(nrfx_timer_capture(&timer, NRF_TIMER_CC_CHANNEL2),
                 k_ticks_to_us_floor64(k_uptime_ticks()));
    k_spin_unlock(&lock, key);
  }
}
bool r2_capture_pps(struct r2_capture *edge, int64_t now) {
  (void)now; /* Callback arrival is not the serialized counter-read time. */
  bool valid = false;
  k_spinlock_key_t key = k_spin_lock(&lock);
  if (atomic_get(&accepting)) {
    uint32_t raw = nrfx_timer_capture_get(&timer, NRF_TIMER_CC_CHANNEL0);
    uint32_t current = nrfx_timer_capture(&timer, NRF_TIMER_CC_CHANNEL2);
    uint32_t age = current - raw;
    /* Another reader may have extended the shared timer since IRQ entry.
     * Test continuity at this locked hardware read, not at old arrival time.
     * A stale PPS CC value rejects only this input; it cannot invalidate a
     * healthy timer used by BLE. Real extension faults remain latched. */
    if (extend(current, k_ticks_to_us_floor64(k_uptime_ticks())) &&
        age <= 4000000 && extended >= age) {
      *edge = (struct r2_capture){extended - age, epoch, R2_CAPTURE_PPS};
      valid = true;
    }
  }
  k_spin_unlock(&lock, key);
  return valid;
}
int r2_capture_stop(void) {
#ifdef R2_HT1
  pps_led_release();
#endif
#if defined(R2_GM7_NATIVE)
  r2_gm7_clock_invalidate();
#endif
  k_spinlock_key_t key = k_spin_lock(&lock);
#if !defined(R2_DC_PROFILE) && !defined(R2_PC_PROFILE)
  /* LoRa must acknowledge its independent route release before this common
   * timer/HFXO owner can close. Do not break healthy BLE on a local fault. */
  if(lora_owned){k_spin_unlock(&lock,key);return -EBUSY;}
#endif
  atomic_clear(&accepting);
  pending = false;
  int rc = 0;
#ifdef R2_USB_SOF_PROBE
  if(usb_owned){
    if(nrfx_ppi_channel_disable(usb_channel)!=NRFX_SUCCESS||
       nrfx_ppi_channel_free(usb_channel)!=NRFX_SUCCESS)rc=-EIO;
    else usb_owned=false;
  }
#endif
#ifndef R2_DC_PROFILE
#if defined(R2_GM7_NATIVE)
  if(!rc&&gm7_enabled){rc=r2_gm7_capture_disable();if(!rc)gm7_enabled=false;}
  if(!rc&&gm7_end_owned){
   if(nrfx_ppi_channel_disable(gm7_end_route)!=NRFX_SUCCESS||nrfx_ppi_channel_free(gm7_end_route)!=NRFX_SUCCESS)rc=-EIO;
   else gm7_end_owned=false;
  }
#endif
  if (!rc && radio_enabled) {
    rc = r2_radio_capture_disable();
    if (!rc) radio_enabled = false;
  }
  if (!rc && radio_owned) {
    if (nrfx_ppi_channel_disable(radio_channel) != NRFX_SUCCESS ||
        nrfx_ppi_channel_free(radio_channel) != NRFX_SUCCESS) rc = -EIO;
    else radio_owned = false;
  }
#endif
  if (!rc && ppi_owned) {
    if (nrfx_ppi_channel_disable(channel) != NRFX_SUCCESS)
      rc = -EIO;
    if (!rc) {
      if (nrfx_ppi_channel_free(channel) != NRFX_SUCCESS)
        rc = -EIO;
      else
        ppi_owned = false;
    }
  }
  if (!rc && timer_owned) {
    nrfx_timer_disable(&timer);
    nrfx_timer_uninit(&timer);
    timer_owned = false;
  }
  k_spin_unlock(&lock, key);
  if (!rc && requested) {
    rc = onoff_cancel_or_release(manager, &client);
    if (rc >= 0) {
      requested = false;
      rc = 0;
    }
  }
  if (rc)
    fault(rc);
  return rc;
}
#if defined(R2_T096_TIMING_TRIAL) && defined(__ZEPHYR__)
/* Caller holds the final IRQ fence. CC2 is the capture owner's scratch
 * channel. Never touch a PPI endpoint. Stop even if the timer stalls.
 * Unsigned subtraction spans TIMER3 wrap. No deadline is extended. */
static inline uint32_t sr_sample(void){
  nrf_timer_task_trigger(NRF_TIMER3,NRF_TIMER_TASK_CAPTURE2);
  return nrf_timer_cc_get(NRF_TIMER3,NRF_TIMER_CC_CHANNEL2);
}
/* Keep the trim branch at the same flash line boundary across relinks.
 * The two halfwords precede the first timer sample and do not consume
 * the measured slot. Verify the linked loop and the CC2 histogram. */
__attribute__((noinline,aligned(32)))
uint32_t r2_capture_sr_align_locked(uint32_t phase){
  __asm__ volatile("nop\n nop" ::: "memory");
  uint32_t first=sr_sample(),now=first;
  uint32_t delta=(phase-first-12u)&127u;
  for(unsigned i=0;i<64&&now-first<delta;i++)now=sr_sample();
  /* The coarse poll crosses its target by up to one loop iteration.
   * On the 64 MHz M4, trim the residual with a bounded decrement loop.
   * Observe the resulting phase with CC2. Never spin on a missed slot. */
  uint32_t left=delta+12u-(now-first);
  if(left&&left<=12u){
    __asm__ volatile("1: nop\n subs %0, %0, #1\n bne 1b" : "+l"(left) :: "cc","memory");
  }
  return sr_sample(); /* last timer sample before GPIO write, not BUSY */
}
#endif
bool r2_capture_now_at(struct r2_capture *current,uint64_t *sampled_us) {
  bool valid=false;
  k_spinlock_key_t key=k_spin_lock(&lock);
  if(atomic_get(&accepting)){
    uint32_t raw=nrfx_timer_capture(&timer,NRF_TIMER_CC_CHANNEL2);
    int64_t mono=k_ticks_to_us_floor64(k_uptime_ticks());
    if(extend(raw,mono)){
      *current=(struct r2_capture){extended,epoch,R2_CAPTURE_NOW};
      if(sampled_us)*sampled_us=(uint64_t)mono;
      valid=true;
    }
  }
  k_spin_unlock(&lock,key);return valid;
}
bool r2_capture_now(struct r2_capture *current){return r2_capture_now_at(current,NULL);}
bool r2_capture_radio(uint32_t raw,uint32_t event_epoch,struct r2_capture *event)
{
  bool valid=false;
  k_spinlock_key_t key=k_spin_lock(&lock);
  if(atomic_get(&accepting)&&epoch==event_epoch){
    uint32_t current=nrfx_timer_capture(&timer,NRF_TIMER_CC_CHANNEL2);
    uint32_t age=current-raw;
    if(extend(current,k_ticks_to_us_floor64(k_uptime_ticks()))&&age<=4000000&&extended>=age){
      *event=(struct r2_capture){extended-age,epoch,R2_CAPTURE_RADIO};valid=true;
    }
  }
  k_spin_unlock(&lock,key);return valid;
}
#if !defined(R2_DC_PROFILE) && !defined(R2_PC_PROFILE)
/* One hardware capture per operation. Its fork disables its own allocated
 * PPI group; later BUSY transitions (including the chip's internal IRQ) cannot
 * overwrite TX_START while BLE delays the worker. No ISR supplies the tick. */
int r2_capture_lora_attach(const struct gpio_dt_spec *dio)
{
  if(!dio||dio->port!=DEVICE_DT_GET(DT_NODELABEL(gpio0))||dio->pin!=R2_LORA_DIO_PIN)return -EINVAL;
  k_spinlock_key_t key=k_spin_lock(&lock);
  int rc=0;uint8_t gchannel;
  if(!atomic_get(&accepting))rc=-EAGAIN;
  else if(lora_owned||lora_group_owned)rc=-EALREADY;
  else if(nrfx_gpiote_channel_get(capture_gpiote(),NRF_GPIO_PIN_MAP(0,R2_LORA_DIO_PIN),&gchannel)!=NRFX_SUCCESS)rc=-ENOTSUP;
  else if(nrfx_ppi_channel_alloc(&lora_channel)!=NRFX_SUCCESS)rc=-ENOMEM;
  else {
    lora_owned=true;
    if(nrfx_ppi_group_alloc(&lora_group)!=NRFX_SUCCESS)rc=-ENOMEM;
    else {
      lora_group_owned=true;
      if(nrfx_ppi_channel_include_in_group(lora_channel,lora_group)!=NRFX_SUCCESS||
         nrfx_ppi_channel_fork_assign(lora_channel,nrfx_ppi_task_address_get(
           nrf_ppi_group_disable_task_get(NRF_PPI,lora_group)))!=NRFX_SUCCESS)rc=-EIO;
    }
    if(rc){
      if(lora_group_owned&&nrfx_ppi_group_clear(lora_group)==NRFX_SUCCESS&&
         nrfx_ppi_group_free(lora_group)==NRFX_SUCCESS)lora_group_owned=false;
      if(!lora_group_owned&&nrfx_ppi_channel_disable(lora_channel)==NRFX_SUCCESS&&
         nrfx_ppi_channel_fork_assign(lora_channel,0)==NRFX_SUCCESS&&
         nrfx_ppi_channel_free(lora_channel)==NRFX_SUCCESS)lora_owned=false;
    }
  }
  k_spin_unlock(&lock,key);return rc;
}
int r2_capture_lora_arm(bool transmit)
{
  k_spinlock_key_t key=k_spin_lock(&lock);
  int rc=0;uint8_t ch;unsigned pin=NRF_GPIO_PIN_MAP(0,transmit?R2_LORA_BUSY_PIN:R2_LORA_DIO_PIN);
  lora_armed=false;
  if(!lora_owned||!lora_group_owned||!atomic_get(&accepting))rc=-EAGAIN;
  else if(nrfx_ppi_channel_disable(lora_channel)!=NRFX_SUCCESS)rc=-EIO;
  else if(nrfx_gpiote_channel_get(capture_gpiote(),pin,&ch)!=NRFX_SUCCESS)rc=-ENOTSUP;
  else {
    uint32_t event=nrfx_gpiote_in_event_address_get(capture_gpiote(),pin);
    if(event!=nrf_gpiote_event_address_get(capture_gpiote()->p_reg,nrf_gpiote_in_event_get(ch)))rc=-ENOTSUP;
    else if(nrfx_ppi_channel_assign(lora_channel,event,
             nrfx_timer_capture_task_address_get(&timer,4))!=NRFX_SUCCESS)rc=-EIO;
    else {
      lora_armed=true;
      if(nrfx_ppi_channel_enable(lora_channel)!=NRFX_SUCCESS){lora_armed=false;rc=-EIO;}
    }
  }
  k_spin_unlock(&lock,key);return rc;
}
bool r2_capture_lora(struct r2_capture *event)
{
  bool valid=false;k_spinlock_key_t key=k_spin_lock(&lock);
  if(lora_owned&&lora_armed&&atomic_get(&accepting)&&
     !(NRF_PPI->CHEN&(1u<<lora_channel))){
    uint32_t raw=nrfx_timer_capture_get(&timer,NRF_TIMER_CC_CHANNEL4);
    uint32_t current=nrfx_timer_capture(&timer,NRF_TIMER_CC_CHANNEL2),age=current-raw;
    /* IRQ arrival is not the event time. A delayed/stale CC only rejects
     * LoRa; it must never fault an otherwise continuous BLE capture clock. */
    if(extend(current,k_ticks_to_us_floor64(k_uptime_ticks()))&&age<=8u*R2_CAPTURE_HZ&&extended>=age){
      *event=(struct r2_capture){extended-age,epoch,R2_CAPTURE_LORA};valid=true;
    }
  }
  k_spin_unlock(&lock,key);return valid;
}
int r2_capture_lora_detach(void)
{
  int rc=0;k_spinlock_key_t key=k_spin_lock(&lock);
  lora_armed=false;
  if(lora_group_owned){
    if(nrfx_ppi_group_disable(lora_group)!=NRFX_SUCCESS||
       nrfx_ppi_group_clear(lora_group)!=NRFX_SUCCESS||
       nrfx_ppi_group_free(lora_group)!=NRFX_SUCCESS)rc=-EIO;
    else lora_group_owned=false;
  }
  if(lora_owned&&!lora_group_owned){
    if(nrfx_ppi_channel_disable(lora_channel)!=NRFX_SUCCESS||
       nrfx_ppi_channel_fork_assign(lora_channel,0)!=NRFX_SUCCESS||
       nrfx_ppi_channel_free(lora_channel)!=NRFX_SUCCESS)rc=-EIO;
    else lora_owned=false;
  }
  k_spin_unlock(&lock,key);return rc;
}
#endif
#ifdef R2_USB_SOF_PROBE
bool r2_capture_usb_sample(struct r2_usb_sof_snapshot *out)
{
  bool valid=false;
  k_spinlock_key_t key=k_spin_lock(&lock);
  /* The USB class additionally requires its configured, nonsuspended epoch.
   * No USBD event is cleared and no peripheral task is triggered here. */
  if(atomic_get(&accepting)&&usb_owned&&epoch<=UINT32_MAX&&
     NRF_USBD->ENABLE==USBD_ENABLE_ENABLE_Enabled&&!NRF_USBD->LOWPOWER){
    uint16_t before=(uint16_t)nrf_usbd_framecntr_get(NRF_USBD);
    uint32_t first=nrfx_timer_capture_get(&timer,NRF_TIMER_CC_CHANNEL3);
    uint32_t current=nrfx_timer_capture(&timer,NRF_TIMER_CC_CHANNEL2);
    uint32_t last=nrfx_timer_capture_get(&timer,NRF_TIMER_CC_CHANNEL3);
    uint16_t after=(uint16_t)nrf_usbd_framecntr_get(NRF_USBD);
    if(extend(current,k_ticks_to_us_floor64(k_uptime_ticks()))){
      *out=(struct r2_usb_sof_snapshot){.current_tick=extended,.cc_before=first,
        .cc_after=last,.frame_before=before,.frame_after=after,.capture_epoch=(uint32_t)epoch};
      valid=true;
    }
  }
  k_spin_unlock(&lock,key);return valid;
}
#endif
