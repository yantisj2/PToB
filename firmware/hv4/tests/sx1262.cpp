// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Actual owner and DMA adapter with deterministic SDK/SX1262 call boundaries.
#include "driver/spi_master.h"
#include "freertos/task.h"
#include "lora_core.h"
#include "native_lora.hpp"
#include <array>
#include <cassert>
#include <cstdlib>
#include <cstring>
uint32_t test_irq = 0;
uint64_t edge16 = 0;
unsigned clock_reads = 0;
uint8_t regs[65536];
uint8_t packet_size = 24;
namespace fake {
uint64_t us = 1000000;
std::array<int, 50> gpio{}, modes{};
unsigned starts = 0, ends = 0, inputs = 0, fine_reads = 0, lora_reads = 0;
bool capture = false;
spi_transaction_t *pending = nullptr;
uint32_t gen = 0;
} // namespace fake
int64_t esp_timer_get_time() { return int64_t(fake::us); }
void vTaskDelay(TickType_t t) { fake::us += uint64_t(t) * 1000; }
uint32_t ulTaskNotifyTake(BaseType_t, TickType_t) { return 0; }
void xTaskNotifyGive(TaskHandle_t) {}
void vTaskNotifyGiveFromISR(TaskHandle_t, BaseType_t *) {}
unsigned uxTaskGetStackHighWaterMark(TaskHandle_t) { return 6144; }
BaseType_t xTaskCreatePinnedToCore(void (*)(void *), const char *, uint32_t s, void *, unsigned p,
                                   TaskHandle_t *o, int c) {
    assert(s == 8192 && p == 1 && c == 1);
    *o = (void *)1;
    return pdPASS;
}
esp_err_t gpio_config(const gpio_config_t *c) {
    assert(!(c->pin_bit_mask & ((1ULL << 39) | (1ULL << 41) | (1ULL << 48) | (1ULL << 16))));
    for (unsigned p = 0; p < fake::modes.size(); p++)
        if (c->pin_bit_mask & (1ULL << p))
            fake::modes[p] = c->mode;
    return 0;
}
esp_err_t gpio_set_level(gpio_num_t p, int v) {
    assert(p == 2 || p == 7 || p == (HV4_FEM == 42 ? 46 : 5) || p == 8 || p == 12);
    fake::gpio[p] = v;
    return 0;
}
// The pinned SDK returns zero when the pad's input path is disabled.
int gpio_get_level(gpio_num_t p) {
    assert(p == 2 || p == 7 || p == 14 || p == 13 || p == 12 || p == 8);
    if (!(fake::modes[p] & GPIO_MODE_INPUT))
        return 0;
    return p == 14 ? test_irq != 0 : fake::gpio[p];
}
int gpio_set_direction(gpio_num_t p, int mode) {
    assert(p == 2 || p == 7 || p == 14 || p == 13 || p == 12 || p == 8);
    fake::modes[p] = mode;
    return 0;
}
esp_err_t spi_bus_initialize(int h, const spi_bus_config_t *c, int) {
    assert(h == 2 && c->sclk_io_num == 9 && c->mosi_io_num == 10 && c->miso_io_num == 11);
    return 0;
}
esp_err_t spi_bus_add_device(int, const spi_device_interface_config_t *, spi_device_handle_t *o) {
    *o = (void *)1;
    return 0;
}
esp_err_t spi_device_queue_trans(spi_device_handle_t, spi_transaction_t *t, TickType_t wait) {
    assert(wait == 5 && !fake::pending);
    fake::pending = t;
    ++fake::starts;
    return 0;
}
int spi_bus_free(int) { return 0; }
esp_err_t spi_device_get_trans_result(spi_device_handle_t, spi_transaction_t **o, TickType_t wait) {
    assert(wait == 5 && fake::pending);
    *o = fake::pending;
    fake::pending = nullptr;
    auto tx = static_cast<const uint8_t *>((*o)->tx_buffer);
    auto rx = static_cast<uint8_t *>((*o)->rx_buffer);
    auto address = [&] { return (tx[1] << 8) | tx[2]; };
    switch (tx[0]) {
    case 0x83:
        assert(false);
        break;
    case 0x0d:
        regs[address()] = tx[3];
        break;
    case 0x1d:
        rx[3] = 0x24;
        rx[4] = regs[address()];
        break;
    case 0x12:
        rx[1] = 0x24;
        rx[2] = test_irq >> 8;
        rx[3] = test_irq;
        break;
    case 0x02:
        test_irq &= ~address();
        break;
    case 0x13:
        rx[1] = 0x24;
        rx[2] = packet_size;
        break;
    case 0x1e:
        rx[2] = 0x24;
        break;
    case 0x14:
        rx[1] = 0x24;
        break;
    }
    ++fake::ends;
    return 0;
}
extern "C" bool clock_reference_read(uint64_t *t) {
    ++fake::fine_reads;
    fake::us += 50;
    *t = 9000000 + fake::us * 20;
    return true;
}
bool w12_fine_lora_current(uint64_t *t) {
    ++fake::lora_reads;
    *t = fake::us * 20;
    return true;
}
bool w12_fine_lora_start(bool (*)(uint64_t, uint64_t), uint64_t, uint64_t &origin) {
    origin = 1;
    fake::capture = true;
    return true;
}
bool w12_fine_fault() { return false; }
bool w12_fine_lora_stop() {
    fake::capture = false;
    return true;
}

extern "C" bool w12_rc8_init(uint64_t f, uint64_t t, uint64_t, uint32_t, const uint8_t *) {
    return f == 2 && t == 0;
}
extern "C" uint32_t w12_rc8_switch(bool) { return ++fake::gen; }
extern "C" void w12_rc8_clock(uint64_t t, uint64_t e, uint64_t n) { assert(t && e && n); ++clock_reads; }
extern "C" bool w12_rc8_receive(const uint8_t *, size_t n, uint64_t t, uint64_t e, uint64_t l,
                                uint64_t now, uint32_t g) {
    assert((n == 24 || n == 32 || n == 112) && t && e && g && l <= now);
    edge16 = t;
    ++fake::inputs;
    return n == 32;
}
extern "C" void w12_rc8_snapshot(w12_lora_view *o, uint64_t n) {
    *o = {};
    o->sampled_us = n;
}
#include "../../w12/main/w12_lora_radio.cpp"
unsigned wired_edges = 0;
void irq(uint32_t flags) {
    const bool high = gpio_get_level(14);
    test_irq |= flags;
    if (!high && gpio_get_level(14)) {
        ++wired_edges;
        on_edge(fake::us * 20, capture_epoch);
    }
}
void step(bool locked, uint64_t advance = 2000) {
    fake::us += advance;
    w12_lora_control(locked, fake::us, true);
    worker_step(true);
}
int main() {
    assert(configured_receiver());
    step(false, 0);
    assert(owned.enabled && fake::capture && fake::gpio[7] && fake::gpio[2] && !fake::gpio[FemMode]);
    const auto header = fake::us;
    irq(16);
    step(false);
    fake::us += 100000;
    irq(2);
    step(false);
    assert(fake::inputs == 1 && edge16 == header * 16 && wired_edges == 2);
    irq(2);
    step(false);
    irq(16);
    step(false);
    irq(0x42);
    step(false);
    irq(16);
    step(false);
    step(false, 1000001);
    irq(2);
    step(false);
    assert(fake::inputs == 1 && hardware.invalid_capture && hardware.crc_bad);
    for (auto size : {32, 112}) {
        packet_size = size;
        const auto at = fake::us;
        irq(16);
        step(false);
        fake::us += size == 112 ? 700000 : 100000;
        irq(2);
        const auto before = clock_reads;
        step(false);
        assert(edge16 == at * 16);
#ifdef LP_HF
        assert(clock_reads == before + (size == 32 && LP_HF ? 2 : 1));
#else
        assert(clock_reads == before + 1);
#endif
    }
    assert(fake::inputs == 3);
    assert(v12::lora_request(false, 0));
    worker_step(true);
    assert(!fake::capture && !fake::gpio[7] && !fake::gpio[2] && !fake::gpio[12] &&
           fake::starts == fake::ends);
}
