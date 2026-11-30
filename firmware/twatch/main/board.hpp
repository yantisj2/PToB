// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <cstdint>
#include "battery_gauge.hpp"
namespace watch {struct RenderCache;}
namespace watchboard {
bool power_off(); // Main owner only, after UI and radio drain completes.
bool imu_bus_open();int imu_read(uint8_t,uint8_t*,unsigned);int imu_write(uint8_t,const uint8_t*,unsigned);
bool idle();bool init();bool display_init();bool flush(const uint16_t*,const watch::RenderCache* =nullptr);bool brightness(uint8_t);bool sleep(bool);
int settings_init();
bool touch(int&,int&,bool* valid=nullptr);watch::BatteryReading battery();bool usb_power(bool&);bool settings_load(void*,unsigned);bool settings_save(const void*,unsigned);
bool power_key(bool& pressed); // UI owner only; consumes the PMU short-press latch.
bool wake_prepare(); // Sleep Out, then fresh framebuffer transfer, then sleep(false).
bool gnss_power(bool on); // UI owner only: BLDO1, preserving backup and every other rail.
}
