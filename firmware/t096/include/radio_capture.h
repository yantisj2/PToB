/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include "../protocol/precision_codec.h"
#include <stdbool.h>
#include <stdint.h>
#define R2_RADIO_CAPTURE_QUEUE 16u
#define R2_RADIO_CAPTURE_AD_MAX 190u
struct r2_radio_record {
#ifdef R2_GM7_SURVEY
  uint8_t chm[5];
#endif
  uint32_t raw, epoch;
  uint32_t address_raw; /* Immutable hardware CC1, before event normalization. */
  uint32_t reservation_us, prepare_us, widening_us, receive_window_us;
  uintptr_t owner;
  uint16_t event;
  uint8_t channel, length;
#ifdef R2_HT1
  /* The TX length and RX signal are needed on disjoint paths. */
  union { uint8_t pdu_length; int8_t rssi_dbm; };
#else
  uint8_t pdu_length;
#endif
  bool tx;
  uint8_t ad[R2_RADIO_CAPTURE_AD_MAX];
};
/* Raw local ADDRESS event. TX/RX detector equivalence is UNCALIBRATED.
 * Neither HAL START-chain delays nor an informal detector-delay range justify
 * changing these captures. A later calibrated profile must be distinct. */
#define R2_ADDRESS_TX_REFERENCE_TICKS 0u
#define R2_ADDRESS_RX_REFERENCE_TICKS 0u
static inline uint32_t r2_radio_address_reference(uint32_t raw,bool tx){
 (void)tx;return raw;
}
/* Passive selected-RX event outcomes; counters are cumulative/saturating and
 * independent of payload decoding. Tuples pack event16/channel8/hook8/epoch32.
 * They describe controller observation sites, never physical RF proof. */
struct r2_radio_rx_stats {
  uint32_t armed,completed,aborted,no_done,no_address,bad_crc,malformed,overflow;
  uint64_t last_arm,last_complete,last_abort;
  uint32_t last_arm_owner,last_abort_owner;
};
enum r2_capture_abort_site {R2_CAPTURE_ABORT_UNKNOWN=0,
 R2_CAPTURE_ABORT_ACTIVE_CANCEL=1,R2_CAPTURE_ABORT_PREPARE_OVERHEAD=2,
 R2_CAPTURE_ABORT_TX_CHAIN=3,R2_CAPTURE_ABORT_RX_DONE=4};
struct r2_radio_capture_stats {
  uint32_t completed, aborted, invalid, overflow;
  bool armed;
  struct r2_radio_rx_stats rx;
};
/* PPI route must already be exclusively allocated/configured by TIMER3 owner.
 */
int r2_radio_capture_enable(uint32_t epoch, unsigned channel);
int r2_radio_capture_disable(void);
/* Serialized owner transition only. Refuses while the RADIO capture is armed;
 * an old queued owner pointer cannot cross the new public lifecycle. */
int r2_radio_capture_flush(void);
bool r2_radio_capture_pending(void);
bool r2_radio_capture_pop(struct r2_radio_record *out);
void r2_radio_capture_stats(struct r2_radio_capture_stats *out);
#define R2_RADIO_RX_CHANNEL_PAGE_BASE 0x300u
#if defined(R2_HT1) || defined(CONFIG_BOARD_T096_R2)
#define R2_RX_OBSERVATIONS 1
/* Page 10 contains four recent RX observations indexed by event modulo 4. */
/* Page 11 is eight periodic TX witnesses, indexed by event modulo 8. */
#define R2_RADIO_RX_CHANNEL_PAGES 12u
#else
#define R2_RADIO_RX_CHANNEL_PAGES 10u
#endif
/* Four BLE data channels per page. Each row is four little-endian u32s:
 * armed, completed, no DONE, and bad CRC. Unused final rows are zero. */
int r2_radio_capture_channel_read(unsigned page, uint8_t out[64]);
/* Pinned LLL observation points only. One RADIO event can be armed at a time.
 * No kernel calls, dynamic allocation, crypto, flash or controller task writes.
 */
#ifdef R2_GM7_SURVEY
void r2_radio_capture_chm(void *owner, const uint8_t map[5]);
#endif
void r2_radio_capture_arm(void *owner, const void *pdu, uint16_t event,
                          uint8_t channel, uint8_t phy, bool tx);
/* Passive snapshot of selected controller reservation; never schedules events. */
void r2_radio_capture_metadata(void *owner, uint32_t reservation_us,
                                uint32_t prepare_us, uint32_t widening_us,
                                uint32_t receive_window_us);
void r2_radio_capture_complete(void *owner, bool done, bool crc);
void r2_radio_capture_abort(void *owner);
void r2_radio_capture_abort_site(void *owner,uint8_t site);

/* One <=160B frozen loss capsule per capture lifecycle. No timer/PPI writes.
 * Eight opportunity/outcome tuples; unavailable READY/HCTO/RSSI stay unknown.
 * generation prevents a reused owner pointer crossing capture lifecycles. */
struct r2_rx_loss_capsule {
 uint32_t sequence,generation,count,frozen,lazy,queued;
 uint64_t event[8];
 uint32_t outcome[8],owner[8];
};
void r2_radio_capture_freeze_loss(void);
void r2_radio_capture_schedule(void *owner,uint16_t event,uint32_t lazy,uint32_t skipped,bool queued);
bool r2_radio_capture_loss(struct r2_rx_loss_capsule *);

/* Serialized LLL owner check for the GM7 alternate ADDRESS consumer. */
bool r2_radio_capture_available(void);
