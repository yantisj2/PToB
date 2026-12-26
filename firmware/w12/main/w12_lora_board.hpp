// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
namespace w12::lora_board {
// W12 schematic U7: DIO8->GPIO14; DIO11 is GC1109 CSD, never IRQ.
constexpr unsigned IrqGpio=14,IrqDio=8;
constexpr uint8_t SwitchDios[]={5,6,9,10,11};
constexpr uint8_t RxSwitchDio=11; // CSD high, CTX/CPS low; both2.4GHz enables low.
// Zero selects wide META. Targets 1..64 select narrow channels 0..63.
constexpr float lr_mhz(unsigned target,int trim_hz){
 return target?902.4f+(target-1)*0.4f+trim_hz/1000000.f:922.4f;
}
}
