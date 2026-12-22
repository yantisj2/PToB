"""Run the HT1 power state machine with register and GPIO test doubles."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import os
from pathlib import Path
import subprocess
import tempfile

app = Path(__file__).resolve().parents[2] / 't096'
source = (app/'src/ht1_motion.c').read_text()
start = source.index('static void drive(')
end = source.index('static bool write_reg(')
fake = r'''
#include <assert.h>
#include <string.h>
static unsigned pins[48],samples,shots,accesses;
static unsigned char regs[256];
static bool flipped,fault;
#define nrf_gpio_pin_set(p) (pins[p]=1)
#define nrf_gpio_pin_clear(p) (pins[p]=0)
#define nrf_gpio_cfg_default(p) (pins[p]=2)
#define nrf_gpio_pin_read(p) (pins[p])
#define nrf_gpio_cfg_input(p,...) (pins[p]=0)
#define nrf_gpio_cfg_output(p) ((void)(p))
#define nrf_gpio_cfg(p,...) ((void)(p))
#define k_busy_wait(t) ((void)(t))
#define irq_lock() 0u
#define irq_unlock(k) ((void)k)
static bool reg(uint8_t addr,uint8_t index,uint8_t data,uint8_t *out,unsigned count)
{
 if(fault)return false;
 if(addr==MMC){
  accesses++;
  if(count==1){assert(index==0x2f);*out=0x30;}
  else if(count==6){memset(out,0,6);out[0]=out[2]=out[4]=128;}
  else if(index==9){assert(data==0x21);shots++;}
  else assert(index==10&&data==3);
  return true;
 }
 assert(addr==0x68);
 if(!count)regs[index]=data;
 else if(index==0x0b){
  samples++;memset(out,0,6);out[0]=flipped?64:192;
 }else if(index==0x3b){*out=4;pins[INT1_PIN]=0;}
 else *out=regs[index];
 return true;
}
'''
test = r'''
static void observe(unsigned ms,int x,int y,int z,bool interrupt)
{
 struct ht1_motion next={.ms=last_read+ms,.accel={x,y,z},.flags=interrupt?171:43};
 next.activity=activity(&next);
 last_read=next.ms;
 publish(next);
}
int main(void){
 regs[0x75]=0x60;regs[0]=8;
 for(unsigned t=0;t<=2000;t+=20)ht1_motion_tick(t,true,false);
 assert(regs[0x1f]==2&&regs[0x24]==1&&regs[0x21]==0x6b&&regs[0x27]==11);
 assert(!accesses&&sample.flags==43&&!sample.flipped);
 assert(sample.activity==HT1_SETTLING);
 unsigned previous=samples;
 for(unsigned t=2020;t<=3020;t+=20)ht1_motion_tick(t,true,false);
 assert(samples==previous+2);
 flipped=true;pins[INT1_PIN]=1;
 ht1_motion_tick(3040,true,false);
 assert((sample.flags&128)&&sample.activity==HT1_SETTLING);
 for(unsigned t=3060;t<3540;t+=20)ht1_motion_tick(t,true,false);
 assert(!sample.flipped&&!accesses);
 ht1_motion_tick(3540,true,false);
 assert(sample.flipped);
 for(unsigned t=3560;t<=4040;t+=20)ht1_motion_tick(t,true,true);
 assert(shots==5&&(sample.flags&20)==20);
 unsigned used=accesses;
 ht1_motion_tick(4060,true,false);
 assert(!(sample.flags&20)&&!sample.heading);
 ht1_motion_tick(4080,false,false);
 assert(!sample.flags&&pins[POWER_N]==1&&pins[INT1_PIN]==2);
 ht1_motion_tick(4100,true,false);
 assert(sample.flipped&&accesses==used);
 fault=true;ht1_motion_tick(4200,true,false);
 assert(!sample.flags&&pins[POWER_N]==1&&!sample.activity);
 fault=false;
 for(unsigned t=5200;t<=15200;t+=20)ht1_motion_tick(t,true,false);
 assert(sample.activity==HT1_SETTLING);
 for(unsigned t=15220;t<=16000;t+=20)ht1_motion_tick(t,true,false);
 assert(sample.activity==HT1_STILL&&sample.quiet_s==10);
 for(unsigned t=16020;t<=17000;t+=20)ht1_motion_tick(t,true,false);
 assert(sample.activity==HT1_STILL&&sample.quiet_s==11);
 /* Compass page -> saver -> panel sleep -> wake. Same sensor owner, no
  * compass traffic or lost seconds through 45 minutes of idle polling. */
 for(unsigned t=17020;t<=18000;t+=20)ht1_motion_tick(t,true,true);
 assert(sample.activity==HT1_STILL&&(sample.flags&16));
 used=accesses;
 previous=samples;
 for(unsigned t=18020;t<=2718000;t+=20)ht1_motion_tick(t,true,false);
 assert(samples-previous>=5400&&samples-previous<=5402);
 assert(!pins[POWER_N]&&accesses==used&&!(sample.flags&20));
 assert(sample.activity==HT1_STILL&&sample.quiet_s>=2712);
 assert(ht1_motion_fresh(&sample,sample.ms+750));
 assert(!ht1_motion_fresh(&sample,sample.ms+751));
 for(unsigned t=2718020;t<=2718500;t+=20)ht1_motion_tick(t,true,true);
 assert(sample.activity==HT1_STILL&&sample.quiet_s>=2712&&(sample.flags&16));
 ht1_motion_tick(2718520,true,false);
 unsigned before=sample.quiet_s;
 /* Button interrupt, impact, rebound, then a small permanent tilt. */
 observe(100,16384,0,0,true);
 observe(100,19600,2200,0,true);
 observe(100,13700,-1800,0,true);
 for(int i=0;i<12;i++)observe(100,16350,950,0,false);
 assert(sample.activity==HT1_STILL&&sample.quiet_s>=before+1);
 /* Repeated interrupts with no corroborating acceleration. */
 for(int i=0;i<12;i++)observe(100,16350,950,0,true);
 assert(sample.activity==HT1_STILL&&sample.quiet_s>=before+2);
 /* Sustained horizontal acceleration changes during handling. */
 for(int i=0;i<5;i++)observe(100,16384,i%2?1800:-1800,0,false);
 assert(sample.activity==HT1_STILL);
 observe(100,16384,1800,0,false);
 assert(sample.activity==HT1_MOVED&&!sample.quiet_s);
 ht1_motion_tick(last_read+1000,true,false);
 assert(sample.activity==HT1_SETTLING&&!sample.quiet_s);
 last_read=second_mark=UINT32_MAX-599;
 for(unsigned i=0;i<20;i++){
  struct ht1_motion next=sample;
  next.ms=last_read+500;
  next.activity=activity(&next);
  last_read=next.ms;
  publish(next);
 }
 assert(sample.activity==HT1_STILL&&sample.quiet_s==10);
 for(int i=0;i<6;i++)observe(100,20100,0,0,false);
 assert(sample.activity==HT1_MOVED&&sample.quiet_s==0);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    for name in ('hal/nrf_gpio.h', 'zephyr/kernel.h', 'ptob_device.h'):
        path = root/name
        path.parent.mkdir(exist_ok=True)
        path.touch()
    (root/'ptob_device.h').write_text(''.join(f'#define HT1_MAG_OFFSET_{a} 0\n' for a in 'XYZ'))
    (root/'test.c').write_text(source[:start]+fake+source[end:]+test)
    subprocess.run([os.environ.get('CC','cc'),'-std=c11','-Wall','-Wextra','-Werror',
                    '-I',app/'include','-I',root,root/'test.c','-o',root/'test'], check=True)
    subprocess.run([root/'test'],check=True)
