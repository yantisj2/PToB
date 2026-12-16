/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Jonathan Yantis.
 */
#pragma once
#include "cleanup_budget.h"
#include <stdbool.h>
#include <stdint.h>
#ifndef R2_RC1_PREFERRED
#define R2_RC1_PREFERRED 0
#endif
/* Extended discovery/capability events use625us GAP units. They carry no
 * precision observations. Keep the independent periodic train at62.5ms. */
#define RC_DISCOVERY_ADV_INTERVAL 160u /*100ms, before controller advDelay*/
/* Failed control work is not the precision stream. Spread retries, including
 * controller/API failures, instead of immediately opening another ACL. */
static inline uint64_t rc_admission_retry_us(unsigned attempt,uint64_t nonce){
 uint64_t base=attempt<=1?UINT64_C(2000000):attempt==2?UINT64_C(5000000):
  attempt==3?UINT64_C(10000000):UINT64_C(30000000);
 return base+nonce%(base/2+1);
}
static inline uint64_t rc_admission_warm_retry_us(uint64_t nonce)
{return UINT64_C(20000000)+nonce%UINT64_C(20000001);}
/* A GM binding lasts at most360s. Starting renewal at300s leaves too little
 * time for two failed bounded exchanges under the rolling two-start budget.
 * Reserve two minutes for retries; this requests fresh authentication earlier
 * and never extends an existing binding or grants source/precision authority.
 * Units:16MHz. */
static inline uint64_t rc_admission_gm_renew_ticks(void)
{return UINT64_C(3840000000);}
/* Relay READY can be intermittent even while the train remains in sync.
 * Begin halfway through the original 360s context to allow more bounded
 * exchanges without depending on a single short READY period. */
static inline uint64_t rc_admission_relay_renew_ticks(void)
{return UINT64_C(180000000)*16;}
/* Let an established publisher answer after a short source-permission gap.
 * Ten existing 62.5ms frames, with 150ms reserved on the original ACL to reply. */
#define RC_ADMISSION_REPLY_WAIT_TICKS UINT64_C(10000000)
#define RC_ADMISSION_EXCHANGE_TICKS UINT64_C(32000000)
#define RC_ADMISSION_COLD_CONNECT_MS 4000u
#define RC_ADMISSION_COLD_CONNECT_TICKS (UINT64_C(16000)*RC_ADMISSION_COLD_CONNECT_MS)
#define RC_ADMISSION_RENEW_CONNECT_MS 12000u
#define RC_ADMISSION_RENEW_CONNECT_TICKS (UINT64_C(16000)*RC_ADMISSION_RENEW_CONNECT_MS)
#define RC_ADMISSION_RENEW_RESERVE_US (UINT64_C(1000)*RC_ADMISSION_RENEW_CONNECT_MS+UINT64_C(3000000))
/* A connected exchange has its own deadline. Renewal remains inside the
 * original live binding, while cold admission has no prior lease. */
static inline uint64_t rc_admission_renew_deadline(uint64_t tick,
                                                uint64_t context_until,
                                                uint64_t budget){
 if(context_until<=tick||context_until-tick<=budget)return context_until;
 return tick+budget;
}
static inline bool rc_admission_reply_wait(uint64_t tick,uint64_t wait_until,
                                           uint64_t deadline){
 return tick<wait_until&&deadline>tick&&deadline-tick>UINT64_C(2400000);
}
/* Warm same-parent RC7 renewal only. Reserve its management stages and1s
 * of scheduling margin before the original binding expires. The independent
 * two-start/60s and20s minimum start spacing remain the final start gate.
 * After expiry seek fresh authentication at the earliest allowed start; an
 * expired context never becomes usable because a retry is scheduled. */
static inline uint64_t rc_admission_relay_retry_us(uint64_t nonce,uint64_t tick,
                                                   uint64_t context_until){
 uint64_t delay=rc_admission_warm_retry_us(nonce);
 if(context_until<=tick)return 0;
 uint64_t remaining=(context_until-tick)/16;
 if(remaining<=RC_ADMISSION_RENEW_RESERVE_US)return 0;
 uint64_t latest=remaining-RC_ADMISSION_RENEW_RESERVE_US;
 return delay<latest?delay:latest;
}
/* Fresh admitted count0 originals identify an unavailable relay source, not a
 * broken authentication context. Preserve scarce NEW recovery starts while
 * that stream is present. Scheduled renewal and original expiry always win;
 * startup, lost PA and stale/missing originals never wait. This scheduling
 * hint grants no time, source, output or controller-lifetime permission. */
static inline bool rc_admission_source_wait(bool warm_relay,bool pa,bool bound,
    uint64_t admitted,uint64_t context_until,uint64_t count0_rx,uint64_t tick){
 return warm_relay&&pa&&bound&&count0_rx&&count0_rx!=UINT64_MAX&&tick>=count0_rx&&
  tick-count0_rx<UINT64_C(8000000)&&tick>=admitted&&tick<context_until&&
  tick-admitted<rc_admission_relay_renew_ticks();
}
/* Absolute start history, retained across warm retries and parent changes. */
static inline bool rc_admission_start_allowed(const uint64_t starts[2],uint64_t tick){
 if(starts[1]&&tick<starts[1])return false;
 if(starts[0]&&(tick<starts[0]||tick-starts[0]<UINT64_C(960000000)))return false;
 return !starts[1]||tick-starts[1]>=UINT64_C(320000000);
}
/* Reserve one extra cold relay acquisition per minute. Keep at least ten
 * seconds between starts and count the extra start in the ordinary history. */
static inline bool rc_admission_cold_reserve(const uint64_t starts[2],
                                             uint64_t used,uint64_t tick){
 if(!starts[1]||tick<starts[1]||tick-starts[1]<UINT64_C(160000000))return false;
 return !used||(tick>=used&&tick-used>=UINT64_C(960000000));
}
/* Connected links may complete teardown through their negotiated supervision
 * timeout. Add a finite callback margin. A create/cancel has no live ACL and
 * uses the shared callback allowance; explicit shutdown retains a bounded outer budget. */
static inline uint64_t rc_admission_drain_us(bool connected,unsigned supervision){
 return R2_CALLBACK_RETIRE_US+(connected?(uint64_t)(supervision>3200?3200:supervision)*10000:0);
}
struct rc_admission_scan {uint16_t interval,window;};
/* GAP units of 625 us. Every attempt gets a fresh non-continuous scan pattern
 * to avoid repeatedly sampling the same phase of a busy timing chain.
 * Non-continuous scanning retains the split LL's cancel-on-preemption path.
 * A scan pattern never changes the owner's selected deadline. */
static inline struct rc_admission_scan rc_admission_scan(uint64_t nonce){
 return (struct rc_admission_scan){.interval=(uint16_t)(80u+nonce%81u),
  .window=(uint16_t)(16u+(nonce/81u)%17u)};
}
#ifdef R2_RC_PROFILE
/* When a previously admitted receiver has neither a binding nor PA sync,
 * seek a replacement GM with the same finite windows as relay acquisition.
 * Preserve the ordinary cold survey and bound GM renewal behavior. */
static inline bool rc_admission_seek(bool relay,bool synced,bool admitted,bool bound){
#ifdef R2_MHAT
 (void)admitted;(void)bound;
 return relay&&!synced;
#else
 return !synced&&(relay||(admitted&&!bound));
#endif
}
static inline struct rc_admission_scan rc_admission_relay_seek_scan(uint64_t nonce){
 return (struct rc_admission_scan){.interval=(uint16_t)(40u+nonce%25u),
  .window=(uint16_t)(24u+(nonce/25u)%9u)};
}
#endif
/* Direct GM needs the cold 7.5ms cadence for its 250ms reply-age gate.
 * A warm relay exchange runs MTU, discovery, capability read, request and
 * reply under one 2s deadline, alongside periodic RX. Use 20ms to give
 * those steps more ACL opportunities while leaving gaps for precision RF. */
static inline unsigned rc_admission_interval(bool renewing,bool relay)
{return renewing&&relay?16u:6u;}
/* G1 version1's passive-client bit is not a direct GM locator. Such a peer
 * can still be considered through its separately authenticated RC7 capability.
 * This rejects unsuitable discovery, never grants source/time authority. */
static inline bool rc_admission_g1_direct(uint8_t flags,bool connectable)
{return connectable&&(flags&63u)==1u&&!(flags&64u);}
