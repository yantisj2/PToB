/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
struct ptob_config {
    uint64_t id,group;
    uint32_t epoch;
    uint8_t factory[6],secret[32];
    bool clockwise, gm;
    uint8_t lora, lora_profile;
    char name[25];
};
extern struct ptob_config ptob_node;
void ptob_setup_prepared(void);
bool ptob_setup_request(uint64_t nonce, uint64_t now, bool ready);
bool ptob_setup_pending(void);
void ptob_setup_frame(uint64_t nonce, uint64_t request);
void ptob_setup_poll(uint64_t now, bool ready);
bool ptob_boot(const char *source);
const char *ptob_registry_name(uint64_t id);
#ifdef __cplusplus
}
#endif
