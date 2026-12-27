#!/bin/sh
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
# Run at repository root with IDF_PATH pointing to the pinned ESP-IDF checkout.
set -eu
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
esp=firmware/common/provisioning/esp
w12=firmware/w12/main
crypto=${IDF_PATH:?}/components/bt/host/nimble/nimble/ext/tinycrypt
for board in hv4 twatch w12 n30; do
    delay=102500000
    if [ "$board" = hv4 ]; then
        set -- -DPTOB_HV4=1 -I"$w12" -I"$w12/rc8"
        core=$w12/lora_core.c
        observer=$w12/esp_lora/lora_receiver_watch.c
    elif [ "$board" = w12 ]; then
        delay=100678680
        set -- -DTEST_W12=1 -I"$w12" -I"$w12/rc8" -DPTOB_W12_LORA_RX=1 \
            -DW12_COPY_BOARD_PROFILE=2 -DPTOB_W12_LR_TRIM_HZ=20000
        core=$w12/lora_core.c
        observer=$w12/esp_lora/lora_receiver_watch.c
    elif [ "$board" = n30 ]; then
        set -- -Ifirmware/n30/main
        core=firmware/n30/main/lora_core.c
        observer=firmware/n30/main/lora_thermal.c
    else
        set -- -DPTOB_TWATCH=1 -Ifirmware/twatch/main -Ifirmware/n30/main
        core=firmware/twatch/main/lora_core.c
        observer=firmware/n30/main/lora_thermal.c
    fi
    set -- "$@" -O1 -g -Wall -Wextra -Werror -I"$esp" \
        -fsanitize=address,undefined -fno-sanitize-recover=all \
        -DPTOB_ESP_P1=1 -DPTOB_ESP_LORA_PROFILES=1 \
        -DR2_LORA_DUAL_PROFILE=1 -DR2_LORA_LR62=1
    "${CC:-clang}" "$@" -std=c11 -Wno-default-const-init-var-unsafe \
        -Ifirmware/t096/include -Ifirmware/t096/protocol -I"$crypto/include" \
        -DR2_LORA_PASSIVE_SLOW=1 -DR2_LORA_FIXED500_EXPERIMENT=1 \
        -DR2_LORA_FIXED500_EVENT_DELAY_NS="$delay" \
        "$core" "$observer" "$esp/lr62_test.c" "$w12/esp_lora/lora_passive_core.c" \
        firmware/t096/protocol/lora_passive.c "$w12/r2/r2-g1/group_auth.c" \
        "$w12/g1_hmac.c" "$crypto/src/sha256.c" "$crypto/src/utils.c" -o "$out/$board"
    "$out/$board"
    "${CXX:-clang++}" "$@" -std=c++17 "$esp/lr62_signal_test.cpp" -o "$out/$board-signal"
    "$out/$board-signal"
    if [ "$board" = hv4 ]; then
        "${CC:-clang}" "$@" -std=c11 -Ifirmware/t096/include -Ifirmware/t096/protocol \
            -DR2_LORA_PASSIVE_SLOW=1 -DR2_LORA_FIXED500_EXPERIMENT=1 \
            -DR2_LORA_FIXED500_EVENT_DELAY_NS="$delay" \
            firmware/hv4/tests/hf_filter.c -o "$out/hv4-hf"
        "$out/hv4-hf"
        "${CXX:-clang++}" "$@" -std=c++20 firmware/w12/tests/dual_clock_test.cpp -o "$out/hv4-clock"
        "$out/hv4-clock"
    fi
done
