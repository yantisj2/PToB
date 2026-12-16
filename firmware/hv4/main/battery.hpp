// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_adc/adc_cali_scheme.h"
#include <algorithm>

namespace hv4 {
// Main task only. Enable the divider one paint before conversion so neither
// the receiver nor the UI needs to sleep waiting for it to settle.
inline int battery(uint64_t now) {
    static adc_oneshot_unit_handle_t adc;
    static adc_cali_handle_t cal;
    static bool attempted;
    static uint64_t enabled, next, sampled;
    static int level;
    if (!attempted) {
        attempted = true;
        adc_oneshot_unit_init_cfg_t init{};
        init.unit_id = ADC_UNIT_1;
        adc_oneshot_chan_cfg_t channel{};
        channel.bitwidth = ADC_BITWIDTH_12;
        channel.atten = ADC_ATTEN_DB_2_5;
        adc_cali_curve_fitting_config_t cfg{};
        cfg.unit_id = init.unit_id;
        cfg.chan = ADC_CHANNEL_0;
        cfg.atten = channel.atten;
        cfg.bitwidth = channel.bitwidth;
        if (adc_oneshot_new_unit(&init, &adc) != ESP_OK ||
            adc_oneshot_config_channel(adc, ADC_CHANNEL_0, &channel) != ESP_OK ||
            adc_cali_create_scheme_curve_fitting(&cfg, &cal) != ESP_OK)
            return 0;
    }
    if (!cal)
        return 0;
    if (!enabled && now >= next) {
        next = now + 5000000;
        if (gpio_set_level(GPIO_NUM_37, 1) == ESP_OK)
            enabled = now;
    } else if (enabled && now >= enabled + 20000) {
        int raw[8]{}, mv = 0;
        bool valid = true;
        for (auto &v : raw)
            if (adc_oneshot_read(adc, ADC_CHANNEL_0, &v) != ESP_OK)
                valid = false;
        if (gpio_set_level(GPIO_NUM_37, 0) != ESP_OK)
            return 0;
        enabled = 0;
        std::sort(raw + 1, raw + 8);
        if (valid && adc_cali_raw_to_voltage(cal, raw[4], &mv) == ESP_OK) {
            level = bands((mv * 49 + 5) / 10);
            sampled = now;
        }
    }
    return now >= sampled && now - sampled < 20000000 ? level : 0;
}
} // namespace hv4
