/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "ht1_motion.h"
#include "ht1_orientation.h"
#include "ptob_device.h"
#include <stddef.h>
#include <hal/nrf_gpio.h>
#include <zephyr/kernel.h>

/* Both TWIM instances alias active SPI owners. Use bounded, preemptible
 * open-drain transfers on the dedicated sensor pins at UI priority only.
 * Neither part stretches SCL. A stuck clock or NACK fails this sample. */
enum {SDA=35,SCL=10,POWER_N=38,INT1_PIN=33,MMC=0x30};
static struct ht1_motion sample;
static struct ht1_orientation orientation;
enum {FAST_MS=100,IDLE_MS=500,BURST_MS=1200};
static uint32_t due,retry_compass,last_motion,last_read;
static bool powered,compass,tracking;
/* Display hint only. INT1 requests fast sampling, never a timer reset.
 * A tap and its rebound can produce two large deltas. Require repeated
 * acceleration over time. A steady change of resting angle alone is weak
 * evidence of travel, so compare successive samples, not the starting pose. */
static uint32_t second_mark,burst_start,last_change;
static uint8_t changes;
static uint8_t activity(struct ht1_motion *next)
{
 if(!tracking||next->ms-last_read>750){
  changes=0;
  second_mark=next->ms;
  next->quiet_s=0;
  return HT1_SETTLING;
 }
 int g2=0,delta2=0;
 for(unsigned i=0;i<3;i++){
  int mg=next->accel[i]*1000/16384;
  int delta=(next->accel[i]-sample.accel[i])*1000/16384;
  g2+=mg*mg;
  delta2+=delta*delta;
 }
 if(changes&&next->ms-last_change>300)changes=0;
 if(delta2>=65*65||g2<880*880||g2>1120*1120){
  last_change=next->ms;
  if(!changes)burst_start=next->ms;
  if(changes<4)changes++;
  if(changes==4&&next->ms-burst_start>=500){
   second_mark=next->ms;
   next->quiet_s=0;
   return HT1_MOVED;
  }
 }
 /* Keep fractional seconds across samples and the 32-bit uptime wrap. */
 next->quiet_s=sample.quiet_s;
 if(next->ms-second_mark>=1000){
  second_mark+=1000; /* Consecutive samples are at most 750 ms apart. */
  if(next->quiet_s<UINT32_MAX)next->quiet_s++;
 }
 if(next->quiet_s>=10)return HT1_STILL;
 return sample.activity;
}
static uint8_t imu;

static void drive(unsigned pin,bool high)
{
 nrf_gpio_pin_write(pin,high);
 k_busy_wait(3);
}

static bool clock_high(void)
{
 drive(SCL,true);
 return nrf_gpio_pin_read(SCL);
}

static bool start(void)
{
 drive(SDA,true);
 if(!clock_high()||!nrf_gpio_pin_read(SDA))return false;
 drive(SDA,false);
 drive(SCL,false);
 return true;
}

static bool transfer(uint8_t out,uint8_t *in,bool last)
{
 uint8_t value=0;
 for(unsigned i=0;i<8;i++){
  drive(SDA,out&128);
  if(!clock_high())return false;
  value=(value<<1)|nrf_gpio_pin_read(SDA);
  drive(SCL,false);
  out<<=1;
 }
 drive(SDA,!in||last);
 if(!clock_high())return false;
 bool ok=in||!nrf_gpio_pin_read(SDA);
 drive(SCL,false);
 if(in)*in=value;
 return ok;
}

static bool send_byte(uint8_t byte){return transfer(byte,NULL,false);}
static bool reg(uint8_t addr,uint8_t index,uint8_t data,uint8_t *out,unsigned count)
{
 bool ok=start()&&send_byte(addr<<1)&&send_byte(index);
 if(ok&&!count)ok=send_byte(data);
 else if(ok){
  ok=start()&&send_byte((addr<<1)|1);
  for(unsigned i=0;ok&&i<count;i++)ok=transfer(255,out+i,i+1==count);
 }
 drive(SCL,false);
 drive(SDA,false);
 ok=clock_high()&&ok;
 drive(SDA,true);
 return ok;
}

static bool write_reg(uint8_t addr,uint8_t index,uint8_t value)
{
 return reg(addr,index,value,NULL,0);
}

static bool identify(uint8_t addr,uint8_t index,uint8_t id)
{
 uint8_t got;
 return reg(addr,index,0,&got,1)&&got==id;
}

static void publish(struct ht1_motion next)
{
 if(!(next.flags&8))orientation.pending=false;
 next.flipped=orientation.flipped;
 next.portrait=orientation.portrait;
 unsigned key=irq_lock();
 sample=next;
 irq_unlock(key);
}

struct ht1_motion ht1_motion_snapshot(void)
{
 unsigned key=irq_lock();
 struct ht1_motion result=sample;
 irq_unlock(key);
 return result;
}

/* Use the RC clock only for indirect threshold writes. INT1 is a latched
 * level sampled by the existing UI loop, with no new GPIOTE or IRQ owner. */
static bool configure(uint8_t addr)
{
 uint8_t clock;
 if(!identify(addr,0x75,0x60)||!write_reg(addr,0x1f,0x10)||
    !write_reg(addr,0x27,0)||!write_reg(addr,0x2b,0)||
    !write_reg(addr,0x06,7)||!write_reg(addr,0x35,0x10)||
    !write_reg(addr,0x21,0x6b)||!write_reg(addr,0x24,1)||
    !reg(addr,0,0,&clock,1)||!(clock&8)||!write_reg(addr,0x79,0))return false;
 /* MREG1 X/Y/Z, 12/256 g per sample. Two consecutive changes on any
  * axis start fast reads. The independent gravity/dwell gate decides flips. */
 for(unsigned axis=0;axis<3;axis++){
  if(!write_reg(addr,0x7a,0x4b+axis)||!write_reg(addr,0x7b,12))return false;
  k_busy_wait(10);
 }
 /* ±2 g, 25 Hz, 2x average, wake oscillator. Gyroscope remains off. */
 if(!write_reg(addr,0x2c,7)||!write_reg(addr,0x27,0x0b)||!write_reg(addr,0x1f,2))return false;
 k_busy_wait(200);
 return identify(addr,0x1f,2)&&identify(addr,0x24,1)&&identify(addr,0x27,0x0b);
}

static void power_down(void)
{
 nrf_gpio_cfg_default(INT1_PIN);
 nrf_gpio_cfg_default(SDA);
 nrf_gpio_cfg_default(SCL);
 nrf_gpio_pin_set(POWER_N);
 powered=compass=tracking=false;
 imu=0;
 publish((struct ht1_motion){0});
}

/* Each chart tick consumes the previous conversion and requests just one
 * more. The MMC returns to standby on its own even if UI work is delayed. */
static void compass_tick(struct ht1_motion *next,uint32_t now)
{
 if(!compass&&(int32_t)(now-retry_compass)<0)return;
 uint8_t raw[6];
 if(!compass){
  if(!identify(MMC,0x2f,0x30)||!write_reg(MMC,0x0a,3))goto fail;
 }else if(now-last_read<=250){
  if(!reg(MMC,0,0,raw,6))goto fail;
  for(int i=0;i<3;i++)next->mag[i]=raw[2*i]*256+raw[2*i+1]-32768;
  next->flags|=16;
 }
 if(!write_reg(MMC,9,0x21))goto fail; /* Auto set/reset, single measurement. */
 compass=true;
 next->flags|=4;
 return;
fail:
 compass=false;
 next->flags&=~16u;
 retry_compass=now+2000;
}

void ht1_motion_tick(uint32_t now,bool enabled,bool compass_visible)
{
 if(!enabled){
  if(powered)power_down();
  due=now;
  return;
 }
 if(!powered){
  if((int32_t)(now-due)<0)return;
  nrf_gpio_pin_clear(POWER_N);
  nrf_gpio_cfg_output(POWER_N);
  powered=true;
  due=now+100;
  publish((struct ht1_motion){.flags=1});
  return;
 }
 if(!imu){
  if((int32_t)(now-due)<0)return;
  nrf_gpio_cfg_input(INT1_PIN,NRF_GPIO_PIN_NOPULL);
  for(int i=0;i<2;i++){
   unsigned pin=i?SDA:SCL;
   nrf_gpio_pin_set(pin);
   nrf_gpio_cfg(pin,NRF_GPIO_PIN_DIR_OUTPUT,NRF_GPIO_PIN_INPUT_CONNECT,
                NRF_GPIO_PIN_PULLUP,NRF_GPIO_PIN_S0D1,NRF_GPIO_PIN_NOSENSE);
  }
  for(uint8_t addr=0x68;addr<=0x69;addr++){
   if(configure(addr)){imu=addr;break;}
  }
  if(!imu)goto fail;
  retry_compass=last_motion=last_read=now;
  due=now+120;
  publish((struct ht1_motion){.ms=now,.flags=35});
  return;
 }
 if(!compass_visible&&compass){
  compass=false;
  struct ht1_motion cleared=sample;
  cleared.flags&=~(4u|16u);
  cleared.heading=0;
  for(unsigned i=0;i<3;i++)cleared.mag[i]=0;
  publish(cleared);
 }
 bool alert=nrf_gpio_pin_read(INT1_PIN);
 if((int32_t)(now-due)<0&&(!tracking||now-last_read<FAST_MS||(!alert&&!compass_visible)))return;
 uint8_t raw[6],events=0;
 if(alert&&!reg(imu,0x3b,0,&events,1))goto fail;
 if(!reg(imu,0x0b,0,raw,6))goto fail;
 struct ht1_motion next={.ms=now,.flags=43};
 for(int i=0;i<3;i++)next.accel[i]=(int16_t)(raw[2*i]*256+raw[2*i+1]);
 if(events&7){last_motion=now;next.flags|=128;}
 next.activity=activity(&next);
 if(compass_visible)compass_tick(&next,now);
 static const int16_t bias[3]={HT1_MAG_OFFSET_X,HT1_MAG_OFFSET_Y,HT1_MAG_OFFSET_Z};
 next.heading=ht1_update_pose(&orientation,now,next.accel,next.mag,next.flags&16,bias);
 bool fast=compass_visible||changes||orientation.pending||now-last_motion<BURST_MS;
 if(fast)next.flags|=64;
 tracking=true;
 last_read=now;
 due=now+(fast?FAST_MS:IDLE_MS);
 publish(next);
 return;
fail:
 /* A failed setup must not leave the RC oscillator running. */
 power_down();
 due=now+1000;
}
