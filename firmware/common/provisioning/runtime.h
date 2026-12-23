/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#ifndef PTOB_PS_RUNTIME_H
#define PTOB_PS_RUNTIME_H
#include "store.h"
#ifdef __cplusplus
extern "C" {
#endif
/* Internal boot-only view. Backing pages must remain immutable until restart.
 * No pointer, PSK or raw record belongs in a console or diagnostic record. */
struct ps_runtime {
    const uint8_t *rows;
    uint8_t count;
    uint8_t role;
    int8_t battery;
    bool clockwise;
    char name[25];
    uint8_t lora_profile; /* 0 legacy LR, 9 MR */
    uint8_t lora; /* 0 board default, 1 RX, 2 GM TX, 3 off */
};
static inline uint64_t ps_transmitter(const struct ps_runtime *rt, uint64_t factory,
                                      uint64_t boot, uint64_t group)
{
    return rt->lora == 2 && rt->role == 1 && boot && group ? factory : 0;
}
struct ps_keys {
    uint8_t *secret; /* caller-owned 32 bytes */
    uint64_t *group;
    uint32_t *epoch;
};
enum ps_state ps_boot(const struct ps_store *, struct ps_runtime *, struct ps_keys);
bool ps_alias(const struct ps_runtime *, uint64_t id, char out[25]);
#ifdef __cplusplus
}
#endif
#endif
