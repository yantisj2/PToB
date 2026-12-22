# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""Exercise the actual Bluetooth readiness callback with a fake HCI sink."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

APP = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(APP / 'tools'))
from ble_channels import channel_map


class Classification(unittest.TestCase):
    def test_inputs(self):
        for value in ('ffffffff1f', 'c00fc0ff1f', 'ffff1f0000'):
            self.assertEqual(channel_map(value), value)
        for value in ('', 'ffff0f0000', 'ffffffff20', 'FFFFFFFF1F',
                      'ffffffffff', 'ff ff ff ff 1f', '0xffffffff1f', None):
            with self.assertRaises(ValueError):
                channel_map(value)

    def test_cold_survey(self):
        with tempfile.TemporaryDirectory() as folder:
            test = Path(folder) / 'survey'
            subprocess.run([os.environ.get('CC', 'clang'), '-std=c11', '-Wall',
                            '-Wextra', '-Werror', '-fsanitize=address,undefined',
                            '-fno-sanitize-recover=all', '-I', APP / 'include',
                            APP / 'tests/gm7_channel_survey_test.c', '-o', test], check=True)
            subprocess.run([test], check=True)

    def test_survey_lifecycle(self):
        service = (APP / 'src/gm7_service.c').read_text()
        controller = (APP / 'src/gm7_controller.c').read_text()
        logic = service[service.index('static struct gm7_survey survey;'):
                        service.index('#endif\nstatic void cycle(struct k_work')]
        apply = controller[controller.index('static uint8_t train_map[5];'):
                           controller.index('#endif\nstatic int controller_submit')]
        source = """
#include "gm7_channel_survey.h"
#include "gm7_owner.h"
#include <errno.h>
#include <assert.h>
static struct gm7_owner owner;
static uint64_t identity = 1;
static bool takeover_preparing;
typedef int nrf_ppi_channel_t;
#define NRFX_SUCCESS 0
#define MIN(a,b) ((a)<(b)?(a):(b))
#define nrfx_ppi_channel_alloc(p) (*(p)=3,0)
#define nrfx_ppi_channel_assign(c,e,t) ((c)!=3)
#define nrfx_ppi_channel_free(c) assert((c)==3)
#define irq_lock() 0
#define irq_unlock(k) assert(!(k))
static unsigned requests, channel, counts[37];
static bool delay;
static uint64_t sampled;
static bool r2_gm7_energy_request(unsigned c, unsigned p) {
  ++requests;
  channel=c;
  return p==3;
}
static int r2_gm7_energy_collect(bool cancel, uint64_t *sample_us) {
  if (delay) return -EAGAIN;
  if (cancel) return 0;
  if (requests%37==9) return -EBUSY;
  *sample_us=sampled;
  ++counts[channel];
  return channel==8 ? 60 : 92;
}
static bool gm7_scope_equal(struct gm7_scope a,struct gm7_scope b) {
  return a.active==b.active && a.boot==b.boot && a.train==b.train;
}
#define gm7_scope_same gm7_scope_equal
static const uint8_t hot[]={192,15,192,255,31};
static bool r2_radio_service_leader_map(uint64_t id,uint64_t boot,uint32_t train,uint8_t m[5]) {
  if (id!=2 || boot!=3 || train!=4) return false;
  memcpy(m,hot,5);
  return true;
}
""" + apply + logic + """
int main(void) {
  owner.gm_capable=true;
  for(uint64_t n=1;n<=60000001;n+=2000) {
    owner.source_observing=n>20000000 && n<30000000;
    owner.source_since=owner.source_observing ? 20000001 : 0;
    sampled=n;
    survey_poll(n);
  }
  assert(!owner.eligible && !owner.serving);
  uint8_t map[5]={0};
  assert(!routed && !pending && scan.received>=3552 && scan.map_kind==1);
  uint8_t page[64];
  r2_gm7_survey_snapshot(page);
  assert(page[0]==1 && page[20]==1 && page[25]==254);
  assert(page[29]==37 && page[30]==37 && !page[31] && !page[63]);
  assert(!memcmp(page+12,&scan.received,4) && !memcmp(page+32,&scan.skipped,4));
  assert(!memcmp(page+44,scan.distribution,19));
  assert(scan.skipped && !scan.late && !scan.no_rssi);
  for (unsigned i=0;i<37;i++)
    assert(counts[i]>=scan.received/37 && counts[i]<=scan.received/37+1);
  assert(r2_gm7_train_channels(map,37)==37 && !map[0]);
  r2_gm7_train_begin(true);
  assert(r2_gm7_train_channels(map,37)==36 && map[1]==254);
  r2_gm7_train_begin(false);
  r2_gm7_relay_begin(hot);
  assert(r2_gm7_train_channels(map,37)==21 && !memcmp(map,hot,5));
  r2_gm7_relay_begin(NULL);
  memset(map,0,5);
  assert(r2_gm7_train_channels(map,37)==37 && !map[0]);
  r2_gm7_relay_begin((uint8_t[]){255,255,15,0,0});
  assert(r2_gm7_train_channels(map,37)==37 && !map[0]);
  r2_gm7_relay_begin((uint8_t[]){255,255,255,0,32});
  assert(r2_gm7_train_channels(map,37)==37 && !map[0]);
  r2_gm7_relay_begin(NULL);
  r2_gm7_train_begin(true);
  assert(r2_gm7_train_channels(map,37)==36 && map[1]==254);
  owner.source_since=60000002;
  survey_poll(owner.source_since);
  assert(!pending && scan.map_kind==1);
  survey_stop();
  survey_poll(owner.source_since);
  assert(!scan.map_kind && pending);
  unsigned count=requests;
  delay=true;
  owner.scope=(struct gm7_scope){.active=2,.boot=3,.train=4};
  owner.armed=true;
  survey_poll(60100000);
  assert(!survey.token && scan.map_kind==2);
  takeover_preparing=true;
  delay=false;
  survey_poll(60200000);
  owner.serving=true;
  survey_poll(60300000);
  assert(!routed && requests==count);
  assert(r2_gm7_train_channels(map,37)==21 && !memcmp(map,hot,5));
  owner.serving=takeover_preparing=false;
  ++owner.scope.boot;
  survey_poll(60400000);
  assert(!scan.map_kind && r2_gm7_train_channels(map,37)==37);
  survey_stop();
}
"""
        with tempfile.TemporaryDirectory() as folder:
            test = Path(folder) / 'lifecycle'
            subprocess.run([os.environ.get('CC', 'clang'), '-std=c11', '-Wall',
                            '-Wextra', '-Werror', '-fsanitize=address,undefined',
                            '-I', APP / 'include', '-I', APP / 'protocol',
                            '-x', 'c', '-', '-o', test], input=source, text=True, check=True)
            subprocess.run([test], check=True)

    def test_callback(self):
        code = (APP / 'src/platform.c').read_text()
        callback = code[code.index('static void bluetooth_ready'):code.index('static void worker')]
        source = """
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
typedef int k_spinlock_key_t;
static struct { int bt_result, bt_end; bool bt_done; } state;
static int calls, error, lock;
static int k_spin_lock(int *p) { return ++*p; }
static void k_spin_unlock(int *p, int key) { assert(*p == key); --*p; }
static int k_uptime_get(void) { return 12; }
#ifdef R2_BLE_CHANNEL_MAP
static int bt_le_set_chan_map(uint8_t *p) {
  const uint8_t expected[] = {0xc0,0x0f,0xc0,0xff,0x1f};
  assert(!lock && !state.bt_done && !memcmp(p, expected, sizeof expected));
  ++calls;
  return error;
}
#endif
""" + callback + """
int main(void) {
  bluetooth_ready(-8);
  assert(!calls && state.bt_done && state.bt_result == -8);
  state.bt_done = false;
  error = -5;
  bluetooth_ready(0);
#ifdef R2_BLE_CHANNEL_MAP
  assert(calls == 1 && state.bt_result == -5);
  state.bt_done = false;
  error = 0;
  bluetooth_ready(0);
  assert(calls == 2);
#else
  assert(!calls);
#endif
  assert(state.bt_done && !state.bt_result && !lock);
}
"""
        with tempfile.TemporaryDirectory() as folder:
            test = Path(folder) / 'check'
            for flags in ([], ['-DR2_BLE_CHANNEL_MAP=0xc00fc0ff1fULL']):
                subprocess.run([os.environ.get('CC', 'clang'), '-std=c11', '-Wall',
                                '-Werror', *flags, '-x', 'c', '-', '-o', test],
                               input=source, text=True, check=True)
                subprocess.run([test], check=True)


if __name__ == '__main__':
    unittest.main()
