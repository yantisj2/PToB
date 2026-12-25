// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <stdint.h>

// Display evidence only. A fresh authenticated pair can supply signal
// strength during acquisition without conferring clock authority.
namespace ptob {
template<class View>
inline uint8_t lora_bars(const View& v, uint64_t now) {
 if (!v.active || !v.requested || v.fault || !v.edge_tick || !v.accepted ||
     now < v.sampled_us || now - v.sampled_us >= 250000 ||
     v.age_ms >= v.gap_ms || (now - v.sampled_us)/1000 >= v.gap_ms - v.age_ms ||
     v.rssi_dbm >= 0 || v.rssi_dbm < -127) return 0;
 return 1 + (v.rssi_dbm >= -110) + (v.rssi_dbm >= -95) + (v.rssi_dbm >= -80);
}
}
