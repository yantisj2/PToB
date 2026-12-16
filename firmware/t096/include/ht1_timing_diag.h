/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdint.h>

enum ht1_timing_cause {
 HT1_TIMING_NONE, HT1_TIMING_CORRECTIONS, HT1_TIMING_SYNC_LOST,
 HT1_TIMING_ADMISSION, HT1_TIMING_RENEWAL, HT1_TIMING_INTERNAL,
 HT1_TIMING_UNEXPLAINED, HT1_TIMING_SOURCE, HT1_TIMING_ROAM
};
enum ht1_timing_state {HT1_TIMING_WAITING, HT1_TIMING_LIVE, HT1_TIMING_LOST};
enum ht1_timing_path {HT1_TIMING_NO_PATH, HT1_TIMING_BLE, HT1_TIMING_GNSS};

/* HOLDOVER_EXPIRE.b records observations since the last successful map
 * update. Several bits can coexist. An absent bit is no fresh observation,
 * including when a saturating controller counter cannot advance. */
enum ht1_timing_gap_flag {
 HT1_GAP_WINDOW=1u<<0, HT1_GAP_QUEUED=1u<<1, HT1_GAP_ABORTED=1u<<2,
 HT1_GAP_NO_DONE=1u<<3, HT1_GAP_NO_ADDRESS=1u<<4, HT1_GAP_BAD_CRC=1u<<5,
 HT1_GAP_MALFORMED=1u<<6, HT1_GAP_OVERFLOW=1u<<7, HT1_GAP_CAPTURE=1u<<8,
 HT1_GAP_DECODE=1u<<9, HT1_GAP_PARENT=1u<<10, HT1_GAP_FOLLOWUP=1u<<11,
 HT1_GAP_ORIGINAL=1u<<12, HT1_GAP_FIT_WAIT=1u<<13, HT1_GAP_PAIR=1u<<14,
 HT1_GAP_MAP_REFUSED=1u<<15, HT1_GAP_PERMISSION=1u<<16, HT1_GAP_SCOPE=1u<<17,
 HT1_GAP_TIMESTAMP_AGE=1u<<18, HT1_GAP_FRESHNESS=1u<<19,
 HT1_GAP_SOURCE_EXPIRED=1u<<20, HT1_GAP_NONMONOTONIC=1u<<21,
 HT1_GAP_PUBLICATION=1u<<22, HT1_GAP_EVIDENCE_VALID=1u<<23
};
#ifdef R2_TIMING_DIAGNOSTICS
#if defined(__GNUC__) && !defined(__clang__)
#define HT1_GAP_OUTLINE __attribute__((noipa))
#else
#define HT1_GAP_OUTLINE __attribute__((noinline))
#endif
#define HT1_GAP_OBSERVE(owner,flags) ((owner).ht1_gap_flags|=(flags))
#define HT1_GAP_RESET(owner) ((owner).ht1_gap_flags=0)
#define HT1_GAP_FLAGS(owner,capture,baseline) \
 (HT1_GAP_EVIDENCE_VALID|(owner).ht1_gap_flags|ht1_timing_gap_radio(&(capture).rx,&(baseline).rx))
/* The selection owner can still report the old identity after retiring its path. */
#define HT1_TIMING_ROAM_OBSERVE(previous,next,usable) do { \
 uint64_t old_parent=(previous),new_parent=(next); \
 if(old_parent&&old_parent!=new_parent) \
  r2_timing_event(R2_TIMING_HT1_ROAM,0,new_parent,(usable), \
                  (uint32_t)old_parent,(uint32_t)(old_parent>>32)); \
} while(0)
#else
#define HT1_GAP_OBSERVE(owner,flags) ((void)0)
#define HT1_GAP_RESET(owner) ((void)0)
#define HT1_GAP_FLAGS(owner,capture,baseline) 0u
#define HT1_TIMING_ROAM_OBSERVE(previous,next,usable) ((void)0)
#endif

/* Boot-local measured transitions of primary mesh timing. Zero loss time means
 * none observed. A live outage has zero completed duration. Counters saturate.
 * Cause identifies the observed mechanism, never the physical RF root cause. */
struct ht1_timing_diag {
 uint64_t last_loss_ms;
 uint32_t last_duration_ms, last_fault_code;
 uint16_t losses, external_losses, internal_losses, unknown_losses;
 uint16_t correction_gaps, sync_losses, admission_failures, renewal_failures, internal_faults;
 uint16_t permission_expiries;
 uint32_t last_gap_flags:24, state:2, last_cause:4, path:2;
 uint64_t last_roam_ms;
};
_Static_assert(sizeof(struct ht1_timing_diag)==48,"Bounded HT1 timing snapshot");
void ht1_timing_diag_snapshot(struct ht1_timing_diag *out);
struct r2_radio_rx_stats;
uint32_t ht1_timing_gap_radio(const struct r2_radio_rx_stats *current,
                            const struct r2_radio_rx_stats *baseline);
