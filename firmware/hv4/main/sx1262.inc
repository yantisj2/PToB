// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Adapted from firmware/n30/main/native_lora.cpp, SX1262 SPI and fixed500 RX.
// HV4 uses the W12 group 1 fine capture and leaves group 0 to physical PPS.
#ifdef R2_LORA_DUAL_PROFILE
static_assert(R2_LORA_FIXED500_EVENT_DELAY_NS == SX1262_LR_DELAY_NS);
#else
static_assert(R2_LORA_FIXED500_EVENT_DELAY_NS == 99328000);
#endif
static_assert(w12::lora_board::IrqGpio == 14);
constexpr uint16_t RxGainReg = 0x08ac;
constexpr uint8_t RxGainBoosted = 0x96;
bool status_ok(uint8_t value) {
    const auto s = (value >> 1) & 7;
    return value && value != 255 && s != 3 && s != 4 && s != 5;
}
int busy() {
    const auto deadline = now() + 30000;
    while (gpio_get_level(Busy)) {
        if (cancelled())
            return -ECANCELED;
        if (now() >= deadline)
            return -ETIMEDOUT;
        vTaskDelay(pdMS_TO_TICKS(1));
    }
    return cancelled() ? -ECANCELED : 0;
}
int transfer(size_t size) {
    if (inflight || size > sizeof tx || !size)
        return -EBUSY;
    // Permit only the exact RX configuration and FIFO commands below.
    switch (tx[0]) {
    case 0x02:
    case 0x08:
    case 0x0d:
    case 0x12:
    case 0x13:
    case 0x14:
    case 0x1d:
    case 0x1e:
    case 0x80:
    case 0x82:
    case 0x86:
    case 0x89:
    case 0x8a:
    case 0x8b:
    case 0x8c:
    case 0x8f:
    case 0x93:
    case 0x96:
    case 0x97:
    case 0x98:
    case 0x9d:
        break;
    default:
        return -EINVAL;
    }
    int result = busy();
    if (result)
        return result;
    std::memset(rx, 0, size);
    transaction = {};
    transaction.length = size * 8;
    transaction.tx_buffer = tx;
    transaction.rx_buffer = rx;
    gpio_set_level(Nss, 0);
    if (spi_device_queue_trans(spi, &transaction, pdMS_TO_TICKS(5)) != ESP_OK) {
        gpio_set_level(Nss, 1);
        inc(hardware.spi_error);
        return -EIO;
    }
    // Queue/result APIs accept finite waits. The polling-start API only permits
    // portMAX_DELAY on the pinned SDK and is deliberately not used.
    inflight = true;
    spi_transaction_t *completed = nullptr;
    if (spi_device_get_trans_result(spi, &completed, pdMS_TO_TICKS(5)) != ESP_OK ||
        completed != &transaction) {
        inc(hardware.spi_error);
        return -ETIMEDOUT;
    }
    inflight = false;
    gpio_set_level(Nss, 1);
    inc(hardware.spi_ok);
    if (cancelled())
        return -ECANCELED;
    result = busy();
    return result;
}
int command(uint8_t op, const uint8_t *args, size_t size) {
    if (size >= sizeof tx)
        return -EINVAL;
    hardware.opcode = op;
    tx[0] = op;
    if (size)
        std::memcpy(tx + 1, args, size);
    return transfer(size + 1);
}
int reg_write(uint16_t address, uint8_t value) {
    const uint8_t args[] = {uint8_t(address >> 8), uint8_t(address), value};
    return command(0x0d, args, sizeof args);
}
int reg_read(uint16_t address, uint8_t &value) {
    const uint8_t args[] = {uint8_t(address >> 8), uint8_t(address), 0, 0};
    const int rc = command(0x1d, args, sizeof args);
    if (rc)
        return rc;
    if (!status_ok(rx[3]))
        return -EIO;
    value = rx[4];
    return 0;
}
int resources_start() {
    if (resources)
        return 0;
    gpio_config_t outputs{};
    outputs.pin_bit_mask =
        (1ULL << Nss) | (1ULL << Reset) | (1ULL << FemPower) | (1ULL << FemEnable) | (1ULL << FemMode);
    outputs.mode = GPIO_MODE_INPUT_OUTPUT;
    if (gpio_set_level(FemEnable, 0) != ESP_OK || gpio_set_level(FemMode, 0) != ESP_OK ||
        gpio_set_level(FemPower, 0) != ESP_OK || gpio_set_level(Nss, 1) != ESP_OK ||
        gpio_set_level(Reset, 0) != ESP_OK || gpio_config(&outputs) != ESP_OK)
        return -EIO;
    gpio_config_t inputs{};
    inputs.pin_bit_mask = (1ULL << Busy) | (1ULL << Irq);
    inputs.mode = GPIO_MODE_INPUT;
    if (gpio_config(&inputs) != ESP_OK)
        return -EIO;
    spi_bus_config_t bus{};
    bus.mosi_io_num = 10;
    bus.miso_io_num = 11;
    bus.sclk_io_num = 9;
    bus.quadwp_io_num = bus.quadhd_io_num = -1;
    bus.max_transfer_sz = sizeof tx;
    const auto bus_result = spi_bus_initialize(SPI2_HOST, &bus, SPI_DMA_CH_AUTO);
    if (bus_result != ESP_OK)
        return -int(bus_result > 0 ? bus_result : EIO);

    spi_device_interface_config_t device{};
    device.clock_speed_hz = 2000000;
    device.spics_io_num = -1;
    device.queue_size = 1;
    const auto device_result = spi_bus_add_device(SPI2_HOST, &device, &spi);
    if (device_result != ESP_OK) {
        spi_bus_free(SPI2_HOST);
        return -int(device_result > 0 ? device_result : EIO);
    }
    portENTER_CRITICAL(&mux);
    resources = true;
    portEXIT_CRITICAL(&mux);
    return 0;
}
#ifdef R2_LORA_LR62
#include "lr62_sx1262.inc"
#endif
int rearm() {
    hardware.stage = 7;
    const uint8_t standby[] = {0}, packet[] = {0, 12, 0, 128, 1, 0},
                  mask[] = {2, 0x72, 2, 0x72, 0, 0, 0, 0}, clear[] = {0xff, 0xff},
                  continuous[] = {0xff, 0xff, 0xff};
    int rc = command(0x80, standby, sizeof standby);

#ifdef R2_LORA_LR62
    if(!rc&&LP_LR62)rc=lr_program(esp_lr_target(now()));
#endif
    if (!rc)
        rc = command(0x8c, packet, sizeof packet);
    if (!rc)
        rc = command(0x08, mask, sizeof mask);
    if (!rc)
        rc = command(0x02, clear, sizeof clear);
    if (rc)
        return rc;
    header_pending = false;
    portENTER_CRITICAL(&mux);
    latched = false;
    portEXIT_CRITICAL(&mux);
    if (gpio_get_level(Irq))
        return -EIO;
    return command(0x82, continuous, sizeof continuous);
}
W12_STACK_FRAME int start() {
    hardware.stage = 1;
    int rc = resources_start();
    if (rc)
        return rc;
    portENTER_CRITICAL(&mux);
    const bool permit = cancel_serial == active_serial && allowed;
    if (permit)
        rc = gpio_set_level(FemPower, 1) == ESP_OK && gpio_set_level(Reset, 1) == ESP_OK ? 0 : -EIO;
    else
        rc = -ECANCELED;
    portEXIT_CRITICAL(&mux);
    if (rc)
        return rc;
    vTaskDelay(pdMS_TO_TICKS(10));
    // Same passive schedule8 fixed PHY as T096. RX-only, V4 TCXO1.8V/RF switch.
    const uint8_t standby[] = {0}, tcxo[] = {2, 0, 1, 64}, cal[] = {0x7f}, image[] = {0xe1, 0xe9},
                  regulator[] = {1}, type[] = {1}, switching[] = {1}, bases[] = {0, 0},
                  freq[] = {0x39, 0xa6, 0x66, 0x66}, mod[]={
#ifdef R2_LORA_DUAL_PROFILE
 uint8_t(LP_LR62?11:LP_SF),6,uint8_t(LP_CR),
#else
 11,6,4,
#endif
 0}, fallback[] = {0x20};
#define CMD(op, args)                                                                                  \
    do {                                                                                               \
        rc = command(op, args, sizeof args);                                                           \
        if (rc)                                                                                        \
            return rc;                                                                                 \
    } while (0)
    CMD(0x80, standby);
    CMD(0x97, tcxo);
    CMD(0x89, cal);
    CMD(0x98, image);
    CMD(0x96, regulator);
    CMD(0x8a, type);
    CMD(0x9d, switching);
    CMD(0x8f, bases);
    CMD(0x86, freq);
    CMD(0x8b, mod);
    CMD(0x93, fallback);
#undef CMD
    uint8_t value = 0;
    if (!(rc = reg_write(0x08e7, 0x38)) && !(rc = reg_read(0x0736, value)))
        rc = reg_write(0x0736, value | 4u);
    // Semtech boosted RX gain; reapply on every reset and verify before RX.
    // The owner uses continuous RX/standby, never sleep or RX duty cycling.
    if (!rc)
        rc = reg_write(RxGainReg, RxGainBoosted);
    if (!rc)
        rc = reg_read(RxGainReg, value);
    if (!rc && value != RxGainBoosted)
        rc = -EIO;
    if (!rc)
        rc = reg_write(0x0740, 0x14);
    if (!rc)
        rc = reg_write(0x0741, 0x24);
    if (!rc)
        rc = reg_read(0x0740, value);
    if (!rc && value != 0x14)
        rc = -ENODEV;
    if (!rc)
        rc = reg_read(0x0741, value);
    if (!rc && value != 0x24)
        rc = -ENODEV;
    if (rc)
        return rc;
    rc = capture_start();
    if (rc)
        return rc;
    portENTER_CRITICAL(&mux);
    if (!allowed || cancel_serial != active_serial)
        rc = -ECANCELED;
    else if (gpio_set_level(FemEnable, 1) != ESP_OK)
        rc = -EIO;
    portEXIT_CRITICAL(&mux);
    if (rc)
        return rc;
    return rearm();
}
W12_STACK_FRAME int receive() {
    uint64_t raw;
    uint32_t gen, serial;
    bool have;
    portENTER_CRITICAL(&mux);
    have = latched;
    raw = raw_capture;
    gen = raw_generation;
    serial = raw_serial;
    portEXIT_CRITICAL(&mux);
    if (header_pending && now() >= header_until) {
        inc(hardware.invalid_capture);
        return rearm();
    }
    if (!have) {
#ifdef R2_LORA_LR62
        if(LP_LR62&&!header_pending&&esp_lr_target(now())!=lr_programmed)return rearm();
#endif
        return 0;
    }
    hardware.stage = 5;
    const uint8_t dummy[] = {0, 0, 0};
    int rc = command(0x12, dummy, sizeof dummy);
    if (rc)
        return rc;
    if (!status_ok(rx[1]))
        return -EIO;
    const uint16_t flags = (uint16_t(rx[2]) << 8) | rx[3];
    if (flags & 0x260) {
        inc(hardware.crc_bad);
        return rearm();
    }
    if (flags & 0x10) {
        // HeaderValid is the physical timing event; preserve it across FIFO completion.
        // A duplicate header without an intervening RX completion is ambiguous.
        if (header_pending) {
            inc(hardware.invalid_capture);
            return rearm();
        }
        header_capture = raw;
        header_generation = gen;
        header_serial = serial;
        header_until = now() + UINT64_C(1000000);
        header_pending = true;
    }
    if (!(flags & 2)) {
        if (!(flags & 0x10))
            return -EIO;
        const uint8_t clear_header[] = {0, 0x10};
        rc = command(0x02, clear_header, sizeof clear_header);
        if (rc)
            return rc;
        portENTER_CRITICAL(&mux);
        latched = gpio_get_level(Irq) != 0;
        portEXIT_CRITICAL(&mux);
        return 0;
    }
    inc(hardware.rx_done);
    rc = command(0x13, dummy, sizeof dummy);
    if (rc)
        return rc;
    if (!status_ok(rx[1]))
        return -EIO;
    const unsigned size = rx[2], offset = rx[3];
    if ((size != 112 && size != 24 && size != 32) || size > 256 - offset) {
        inc(hardware.malformed);
        return rearm();
    }
    std::memset(tx, 0, size + 3);
    tx[0] = 0x1e;
    tx[1] = offset;
    rc = transfer(size + 3);
    if (rc)
        return rc;
    if (!status_ok(rx[2]))
        return -EIO;
    // Freeze original bytes and captured edge before IRQ/FIFO reuse.
    uint8_t wire[128];
    std::memcpy(wire, rx + 3, size);
    uint64_t tick;
    const uint64_t before = now();
    const bool readable = local(tick);
    const uint64_t after = now();
    bool paired = false;
    const auto edge = header_capture;
    gen = header_generation;
    serial = header_serial;
    if (!readable || !header_pending || tick < edge || tick - edge > 20000000 ||
        gen != core_generation || serial != active_serial || cancelled() || after < before)
        inc(hardware.invalid_capture);
    else {
        const uint64_t age = (tick - edge + 19) / 20, mid = before + (after - before) / 2;
        if (age > mid || edge > UINT64_MAX / 4)
            inc(hardware.invalid_capture);
        else {
            hardware.capture_bound_ns =
                50 + uint32_t(std::min<uint64_t>((after - before) * 1000, UINT32_MAX - 50));
            // The shared passive core adds LP_FIXED_EVENT_DELAY_NS once to TX UTC.
            paired = w12_rc8_receive(wire, size, edge * 4 / 5, capture_epoch, mid - age, after, gen);
        }
    }
#ifdef R2_LORA_LR62
    // Keep the displayed LR reading tied to the accepted FOLLOW.
    if (LP_LR62 && !paired)
        return rearm();
    if (LP_LR62)
        hardware.rssi_dbm = INT16_MIN;
#endif
    rc = command(0x14, dummy, sizeof dummy);
    if (rc)
        return rc;
    if (status_ok(rx[1])) {
        hardware.rssi_dbm = -int16_t(rx[2]) / 2;
        hardware.snr_quarter_db = int8_t(rx[3]);
    }
    rc = rearm();
#ifdef LP_HF
    // Publish an accepted HF or LR62 pair with its new map in the same worker
    // pass. Never label the pre-decode tick as the activation instant.
    if (!rc && paired && (LP_HF || LP_LR62) && !cancelled() && gen == core_generation) {
        uint64_t activation;
        if (!local(activation) || activation < tick || activation > UINT64_MAX / 4)
            return -EIO;
        w12_rc8_clock(activation * 4 / 5, capture_epoch, now());
    }
#else
    (void)paired;
#endif
    return rc;
}
