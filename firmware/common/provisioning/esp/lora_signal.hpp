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
     v.age_ms >= v.gap_ms || (now - v.sampled_us)/1000 >= v.gap_ms - v.age_ms) return 0;
#if defined(R2_LORA_LR62) && !defined(PTOB_HV4) && (defined(PTOB_W12_LORA_RX) || defined(TEST_W12))
 // LR2021 can report near -255 on close links. Use SNR only for the icon.
 if (v.rssi_dbm >= -255 && v.rssi_dbm <= -250 && v.snr_quarter_db >= 0)
  return 1 + (v.snr_quarter_db >= 12) + (v.snr_quarter_db >= 24) + (v.snr_quarter_db >= 36);
#endif
 if (v.rssi_dbm > 0 || v.rssi_dbm < -127) return 0;
 return 1 + (v.rssi_dbm >= -110) + (v.rssi_dbm >= -95) + (v.rssi_dbm >= -80);
}
}
