/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include "runtime.h"
#include "esp_partition.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Zero initialize. Keep open while ps_boot aliases use the mapped pages.
 * Use a separate, exclusive pre-service setup boot for all replacements.
 * The owner supplies immutable staging and a live, authorized USB session. */
struct ps_esp {
    struct ps_store store;
    const esp_partition_t *partition;
    esp_partition_mmap_handle_t mapping;
};
bool ps_esp_open(struct ps_esp *, enum ps_target board);
void ps_esp_close(struct ps_esp *);
bool ps_esp_replace(struct ps_esp *, enum ps_kind, uint64_t expected_generation,
                    const uint8_t page[PS_PAGE], bool (*live)(void *), void *session);

#ifdef __cplusplus
}
#endif
