/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "ht1_battery.h"
#include <hal/nrf_power.h>
#include <hal/nrf_saadc.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>

enum {SETTLE_MS=10, ADC_TIMEOUT_MS=250, SAMPLE_MS=5000, USB_RELEASE_MS=2000};
enum battery_phase {IDLE, SETTLING, CALIBRATING, STARTING, READING, STOPPING};
BUILD_ASSERT(!DT_NODE_HAS_STATUS(DT_NODELABEL(adc),okay),"HT1 battery worker owns SAADC");
static const struct gpio_dt_spec enable=GPIO_DT_SPEC_GET(DT_NODELABEL(battery_sense_enable),gpios);
/* The optional UI worker owns SAADC without an IRQ, PPI or external timer.
 * Static RAM remains valid for EasyDMA through STOP and worker shutdown. */
static struct {
 struct ht1_battery_filter filter;
 int16_t samples[HT1_BATTERY_SAMPLES];
 uint32_t due;
 uint8_t phase;
 bool ready,usb;
} battery;

static void battery_finish(uint32_t now)
{
 if(battery.ready)(void)gpio_pin_set_dt(&enable,0);
 if(battery.phase==SETTLING){battery.phase=IDLE;return;}
 if(battery.phase==STOPPING)return;
 nrf_saadc_event_clear(NRF_SAADC,NRF_SAADC_EVENT_STOPPED);
 nrf_saadc_task_trigger(NRF_SAADC,NRF_SAADC_TASK_STOP);
 battery.phase=STOPPING;battery.due=now+ADC_TIMEOUT_MS;
}

void r2_ht1_battery_stop(void)
{
 if(battery.phase==IDLE)return;
 battery_finish(0);
 if(battery.phase!=STOPPING)return;
 /* Shutdown has no future UI tick. Allow one acquisition to retire. */
 for(unsigned i=0;i<100&&!nrf_saadc_event_check(NRF_SAADC,NRF_SAADC_EVENT_STOPPED);i++)k_busy_wait(1);
 nrf_saadc_disable(NRF_SAADC);
 battery.phase=IDLE;
}

static bool battery_start(void)
{
 if(!battery.ready){
  if(!gpio_is_ready_dt(&enable)||gpio_pin_configure_dt(&enable,GPIO_OUTPUT_INACTIVE))return false;
  battery.ready=true;
  static const nrf_saadc_channel_config_t channel={
   .gain=NRF_SAADC_GAIN1_2,.reference=NRF_SAADC_REFERENCE_INTERNAL,
   .acq_time=NRF_SAADC_ACQTIME_40US,.mode=NRF_SAADC_MODE_SINGLE_ENDED,
  };
  /* Pin P0.05 is BAT_ADC on the T1 v1.0 schematic. Disconnect unused inputs. */
  for(unsigned i=1;i<8;i++)nrf_saadc_channel_input_set(NRF_SAADC,i,NRF_SAADC_INPUT_DISABLED,NRF_SAADC_INPUT_DISABLED);
  nrf_saadc_channel_init(NRF_SAADC,0,&channel);
  nrf_saadc_channel_input_set(NRF_SAADC,0,NRF_SAADC_INPUT_AIN3,NRF_SAADC_INPUT_DISABLED);
  nrf_saadc_resolution_set(NRF_SAADC,NRF_SAADC_RESOLUTION_12BIT);
  nrf_saadc_oversample_set(NRF_SAADC,NRF_SAADC_OVERSAMPLE_DISABLED);
  /* 16 MHz / 2000 gives 125 us between conversions, above 40 us + tCONV. */
  nrf_saadc_continuous_mode_enable(NRF_SAADC,2000);
 }
 return !gpio_pin_set_dt(&enable,1);
}

uint8_t r2_ht1_battery_tick(uint32_t now)
{
 bool usb=nrf_power_usbregstatus_vbusdet_get(NRF_POWER);
 if(usb&&!battery.usb){
  battery.filter=(struct ht1_battery_filter){0};
  if(battery.phase!=IDLE)battery_finish(now);
 }else if(!usb&&battery.usb&&battery.phase==IDLE)battery.due=now+USB_RELEASE_MS;
 battery.usb=usb;

 bool due=(int32_t)(now-battery.due)>=0;
 if(!ht1_battery_recent(&battery.filter,now))battery.filter=(struct ht1_battery_filter){0};
 if(due&&battery.phase>=CALIBRATING&&battery.phase<=READING){
  battery.filter.pending=0;
  battery_finish(now);
  due=false;
 }
 switch(battery.phase){
 case IDLE:
  if(!usb&&due){
   if(battery_start()){battery.phase=SETTLING;battery.due=now+SETTLE_MS;}
   else battery.due=now+SAMPLE_MS;
  }
  break;
 case SETTLING:
  if(due){
   nrf_saadc_enable(NRF_SAADC);
   nrf_saadc_event_clear(NRF_SAADC,NRF_SAADC_EVENT_CALIBRATEDONE);
   nrf_saadc_task_trigger(NRF_SAADC,NRF_SAADC_TASK_CALIBRATEOFFSET);
   battery.phase=CALIBRATING;battery.due=now+ADC_TIMEOUT_MS;
  }
  break;
 case CALIBRATING:
  if(nrf_saadc_event_check(NRF_SAADC,NRF_SAADC_EVENT_CALIBRATEDONE)){
   nrf_saadc_buffer_init(NRF_SAADC,battery.samples,HT1_BATTERY_SAMPLES);
   nrf_saadc_event_clear(NRF_SAADC,NRF_SAADC_EVENT_STARTED);
   nrf_saadc_task_trigger(NRF_SAADC,NRF_SAADC_TASK_START);
   battery.phase=STARTING;
  }
  break;
 case STARTING:
  if(nrf_saadc_event_check(NRF_SAADC,NRF_SAADC_EVENT_STARTED)){
   nrf_saadc_event_clear(NRF_SAADC,NRF_SAADC_EVENT_END);
   nrf_saadc_task_trigger(NRF_SAADC,NRF_SAADC_TASK_SAMPLE);
   battery.phase=READING;
  }
  break;
 case READING:
  if(nrf_saadc_event_check(NRF_SAADC,NRF_SAADC_EVENT_END)){
   unsigned mv=nrf_saadc_amount_get(NRF_SAADC)==HT1_BATTERY_SAMPLES?ht1_battery_mv(battery.samples):0;
   ht1_battery_observe(&battery.filter,mv,now);
   battery_finish(now);
  }
  break;
 case STOPPING:
  if(due||nrf_saadc_event_check(NRF_SAADC,NRF_SAADC_EVENT_STOPPED)){
   nrf_saadc_disable(NRF_SAADC);
   battery.phase=IDLE;battery.due=now+SAMPLE_MS;
  }
  break;
 }
 return usb?HT1_BATTERY_USB:ht1_battery_recent(&battery.filter,now);
}
