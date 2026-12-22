/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include "esp_store.h"
#ifdef __cplusplus
extern "C" {
#endif

/* One zero-initialized owner per setup boot, before radio services start.
 * Caller owns line framing, USB link generation and monotonic milliseconds.
 * Cancel on disconnect and clear transport buffers after each request. */
struct ps_setup {
    struct ps_esp *backend;
    uint64_t boot, expected, expires;
    uint32_t next, link;
    unsigned used;
    enum ps_kind kind;
    char action;
    uint8_t digest[32], page[PS_PAGE];
    uint64_t (*millis)(void);
    uint32_t (*connection)(void);
};
void ps_setup_cancel(struct ps_setup *);
int ps_setup_line(struct ps_setup *, const char *source, const char *line,
                  size_t length, char *out, size_t capacity);

#ifdef __cplusplus
}
#endif
