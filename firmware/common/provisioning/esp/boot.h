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
    char name[25];
};
extern struct ptob_config ptob_node;
bool ptob_boot(const char *source);
const char *ptob_registry_name(uint64_t id);
#ifdef __cplusplus
}
#endif
