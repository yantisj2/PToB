/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#ifndef PTOB_PROVISION_STORE_H
#define PTOB_PROVISION_STORE_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

enum { PS_PAGE = 4096, PS_COMMIT = 4092, PS_ROWS = 128, PS_ROW = 29, PS_DATA = 380 };
enum ps_target { PS_T096 = 1, PS_HV4, PS_N30, PS_W12, PS_HT1, PS_SS3, PS_CORESE, PS_TWATCH };
enum ps_kind { PS_ENROLL = 1, PS_MAP, PS_PREFS };
enum ps_state { PS_QUARANTINE, PS_EMPTY, PS_CLEANUP, PS_ACTIVE, PS_STALE };
struct ps_view {
    enum ps_state state;
    uint64_t generation;
    int bank; /* -1 if no valid committed page */
};
struct ps_pair {
    const uint8_t *page[2]; /* stable, coherent, read-only 4 KiB mappings */
};
struct ps_store {
    enum ps_target target;
    uint64_t device;
    struct ps_pair enrollment, map, prefs;
};
/* A maintenance owner must serialize access and supply finite, checked callbacks.
 * No physical flash backend is provided. Indices are relative to the named pair.
 * source returns immutable staged bytes; no pointer may outlive a call. */
struct ps_io {
    void *ctx;
    bool (*source)(void *, unsigned offset, uint8_t *, unsigned len);
    bool (*program)(void *, enum ps_kind, unsigned bank, unsigned offset,
                    const uint8_t *, unsigned len);
    bool (*erase)(void *, enum ps_kind, unsigned bank);
};
uint32_t ps_checksum(const uint8_t *, unsigned);
bool ps_candidate(const struct ps_store *, enum ps_kind, const uint8_t page[PS_PAGE]);
struct ps_view ps_scan(const struct ps_store *, enum ps_kind);
bool ps_replace(const struct ps_store *, enum ps_kind, uint64_t expected_generation,
                const struct ps_io *);
/* Explicit recovery only. Caller supplies a freshly confirmed cleanup view. */
bool ps_reconcile(const struct ps_store *, enum ps_kind, struct ps_view,
                  const struct ps_io *);
bool ps_lookup(const struct ps_store *, uint64_t id, char out[25]);
/* Layout model only. ESP offsets relative to a verified ptob_cfg partition.
 * T096 offsets relative to address zero. Never use as a hardware probe. */
bool ps_offset(enum ps_target, enum ps_kind, unsigned bank, uint32_t *offset);
#ifdef __cplusplus
}
#endif
#endif
