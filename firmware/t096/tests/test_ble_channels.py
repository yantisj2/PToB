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
