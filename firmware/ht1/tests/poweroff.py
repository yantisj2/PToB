"""Compile the board shutdown function against GPIO doubles for HT1 and T096."""
# MIT © 2026 Jonathan Yantis
import os
from pathlib import Path
import subprocess
import tempfile

app = Path(__file__).resolve().parents[2] / 't096'
source = (app / 'src/board.c').read_text()
body = source[source.index('int r2_board_poweroff(void)'):]
stub = r"""
#include <assert.h>
#include <errno.h>
#define DT_NODELABEL(x) x
#define GPIO_DT_SPEC_GET(x,y) {x}
#define GPIO_INT_LEVEL_ACTIVE 1
enum {tft_button=1, tft_button_aux, vext_enable};
struct gpio_dt_spec {int pin;};
static int level[4], wake, power, usb, off;
static int gpio_pin_get_dt(const struct gpio_dt_spec *p){return level[p->pin];}
static int gpio_pin_set_dt(const struct gpio_dt_spec *p,int v){
 assert(p->pin==vext_enable && !v);power++;return 0;
}
static int gpio_pin_interrupt_configure_dt(const struct gpio_dt_spec *p,int mode){
 assert(!wake && mode==GPIO_INT_LEVEL_ACTIVE);wake=p->pin;return 0;
}
static int usb_disable(void){usb++;return 0;}
static void sys_poweroff(void){off++;}
"""
test = r"""
int main(void){
#ifdef R2_HT1
 const int target=tft_button_aux;
#else
 const int target=tft_button;
#endif
 for(int pin=1;pin<=target;pin++){
  level[pin]=1;
  assert(r2_board_poweroff()==-EAGAIN);
  level[pin]=-ENODEV;
  assert(r2_board_poweroff()==-ENODEV);
  level[pin]=0;
  assert(!wake && !power && !usb && !off);
 }
 assert(r2_board_poweroff()==-EIO); /* fake sys_poweroff returns */
 assert(wake==target && power==1 && usb==1 && off==1);
}
"""
with tempfile.TemporaryDirectory() as directory:
    path = Path(directory)
    (path/'test.c').write_text(stub + body + test)
    for flags in ([], ['-DR2_HT1=1']):
        subprocess.run([os.getenv('CC', 'cc'), '-std=c11', '-Wall', '-Wextra', '-Werror',
                        *flags, 'test.c', '-o', 'test'], cwd=path, check=True)
        subprocess.run([path/'test'], check=True)
print('PASS HT1 lower-button wake, release guards and T096 primary wake')
