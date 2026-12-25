// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "lora_signal.hpp"
#include "lora_view.h"
#include <cassert>

int main() {
#if defined(PTOB_HV4) || defined(TEST_W12)
 w12_lora_view radio{};
#else
 n30_lora_view radio{};
#endif
 constexpr uint64_t at = 1000000;
 radio.sampled_us = at;
 radio.active = radio.requested = true;
 radio.gap_ms = 69510;
 radio.edge_tick = 1;
 radio.rssi_dbm = -111;
 assert(!ptob::lora_bars(radio, at));
 radio.accepted = 1;
 assert(ptob::lora_bars(radio, at) == 1);
 radio.rssi_dbm = -110;
 assert(ptob::lora_bars(radio, at) == 2);
 radio.rssi_dbm = -95;
 assert(ptob::lora_bars(radio, at) == 3);
 radio.rssi_dbm = -80;
 assert(ptob::lora_bars(radio, at) == 4);
 assert(!ptob::lora_bars(radio, at - 1));
 assert(!ptob::lora_bars(radio, at + 250000));
 radio.age_ms = radio.gap_ms - 1;
 assert(ptob::lora_bars(radio, at + 999) == 4);
 assert(!ptob::lora_bars(radio, at + 1000));
 radio.fault = true;
 assert(!ptob::lora_bars(radio, at));
 radio.fault = false;
 radio.rssi_dbm = 0; // Saturated packet RSSI is valid, including in a close bench setup.
 assert(ptob::lora_bars(radio, at) == 4);
 radio.rssi_dbm = -255;
 radio.snr_quarter_db = 40;
#if defined(TEST_W12) && !defined(PTOB_HV4)
 assert(ptob::lora_bars(radio, at) == 4);
 assert(!ptob::lora_bars(radio, at + 1000));
 radio.snr_quarter_db = -1;
#endif
 assert(!ptob::lora_bars(radio, at));
 radio.rssi_dbm = INT16_MIN;
 assert(!ptob::lora_bars(radio, at));
}
