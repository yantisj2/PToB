/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdbool.h>
#include <stdint.h>

#define R2_HT1_PROXIMITY_HOLD_MS UINT64_C(90000)
#define R2_HT1_PEERS 4u
#define R2_HT1_PEER_FRESH_MS 8192u
#define R2_HT1_PEER_CACHE_MS 16384u

enum { R2_HT1_PEER_RELAY=1, R2_HT1_PEER_PUBLISHING=2 };
struct r2_ht1_peer {
 uint64_t id;
 uint32_t seen_ms;
 int8_t rssi_dbm;
 uint8_t depth,flags;
};
struct r2_ht1_peers {
 struct r2_ht1_peer peers[R2_HT1_PEERS];
};
/* The array belongs to the optional render scratch. Published UI models
 * carry only the selected route, signal and presentation history. */
struct r2_ht1_proximity {
 uint64_t root,parent,map_after_ms;
 struct r2_ht1_peers *peers;
 int8_t rssi_dbm;
 uint8_t relay_depth;
 bool rssi_valid;
};
