/* SPDX-License-Identifier: Apache-2.0 */
/* Gap-only association evidence. These copy authenticated decoded tuples;
 * they neither queue packets nor affect receiver/publication decisions. */
static uint64_t delivery_packet_tuple,delivery_correction_tuple[2];
static uint64_t delivery_origin_issued,delivery_origin_expires;
static uint64_t delivery_discipline_tuple;
static uint32_t delivery_packet_count,delivery_discipline_rx;
static bool delivery_source_seen,delivery_source_lost;
/* Scheduling evidence only: physical RX of a NEW count0 original admitted by
 * the existing path/replay matcher. UINT64_MAX latches an independently
 * authenticated changed capability until actual bind/handoff/reset; old-path
 * traffic cannot erase it. Neither value grants time or source permission. */
static uint64_t parent_count0_at;
static struct r2_radio_capture_stats delivery_capture_baseline;
static uint64_t delivery_tuple(uint32_t publication,uint16_t event,uint8_t channel) {
  return publication|((uint64_t)event<<32)|((uint64_t)channel<<48);
}
static void delivery_snapshot(unsigned transition,uint64_t tick);
static void holdover_poll(uint64_t tick) {
  if (discipline_at && tick >= discipline_at &&
      tick - discipline_at >= local_clock.hold_ticks && !holdover_expired) {
    holdover_expired = true;
    r2_radio_capture_freeze_loss();
    ++holdover_expiries;
#ifndef R2_TIMING_DIAGNOSTICS
    r2_timing_event(R2_TIMING_HOLDOVER_EXPIRE,0,0,holdover_expiries,
                    (uint32_t)((tick-discipline_at)/16),0);
#endif
    delivery_snapshot(1,tick);
    sent_count = 0;
    usable_tx_from = tick;
  }
}
