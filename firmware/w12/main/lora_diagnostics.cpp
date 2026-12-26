// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Jonathan Yantis.
#include "w12_lora.hpp"
#include <cinttypes>
#ifdef R2_LORA_DUAL_PROFILE
#include "sx1262_profile.h"
#endif
#ifdef PTOB_HV4
#define PTOB_RX_CALIBRATION "SX1262_N30_MODEL_UNVERIFIED"
#else
#define PTOB_RX_CALIBRATION "LR2021_ENGINEERING_UNVERIFIED"
#endif
void w12_lora_diagnostics(v12::ConsoleFrame& f){
 w12_lora_view l;w12_lora_snapshot(l);char context[33];static const char hex[]="0123456789abcdef";
 for(unsigned i=0;i<16;i++){context[2*i]=hex[l.context[i]>>4];context[2*i+1]=hex[l.context[i]&15];}context[32]=0;
 f.format("W12_LORA_CONTEXT emitter=%016" PRIx64 " emitter_boot=%016" PRIx64 " stream=%016" PRIx64 " root=%016" PRIx64 " root_boot=%016" PRIx64 " parent=%016" PRIx64 " parent_boot=%016" PRIx64 " source_epoch=%" PRIu32 " context=%s kind=%u scale=%u metadata_known=%u seed=%" PRIu32 " meta_cursor=%" PRIu32 " meta_utc_ns=%" PRIu64 "\n",l.emitter,l.emitter_boot,l.stream,l.root,l.root_boot,l.parent,l.parent_boot,l.source_epoch,context,unsigned(l.kind),unsigned(l.scale),unsigned(l.metadata_known),l.meta_seed,l.meta_cursor,l.meta_utc_ns);
 f.format("W12_LORA_ORIGINAL sequence=%" PRIu32 " corrected=%" PRIu32 " captured_tick16=%" PRIu64 " capture_epoch=%" PRIu64 " event_local_us=%" PRIu64 " event_ns=%" PRIu64 " created_ns=%" PRIu64 " expires_ns=%" PRIu64 " map_generation=%" PRIu32 " map_age_us=%" PRIu32 " until_us=%" PRIu64 " age_ms=%" PRIu32 " assurance=%u authority=%u bound=UNKNOWN BLE_update=0\n",l.sequence,l.corrected_sequence,l.edge_tick,l.capture_epoch,l.edge_us,l.event_ns,l.created_ns,l.expires_ns,l.map_generation,l.map_age_us,l.until_us,l.age_ms,unsigned(l.assurance),unsigned(l.authority));
 f.format("W12_LORA_QUALITY companion=%" PRIu32 " snapshot_age_ms=%" PRIu32 " received_us=%" PRIu64 " events=%u time_valid=%u known=%u values=%u role=%u hop=%u class=%u accuracy=%u parent_bound_ns=%" PRIu32 " correction_age_ms=%" PRIu32 " map_life_ms=%" PRIu32 " rate_ppb=%" PRId32 " residual_ns=%" PRIu32 " losses=%u recoveries=%u link_samples=%u link_rms_ns=%" PRIu32 " parent_quality_current=%u trained=%u slow_fit=%u model_valid=%u phase_ns=%" PRId32 " reference_age_ms=%" PRIu32 "\n",l.diagnostic_sequence,l.snapshot_age_ms,l.metadata_us,unsigned(l.events),unsigned(l.time_valid),unsigned(l.quality_known),unsigned(l.quality_values),unsigned(l.role),unsigned(l.hop),unsigned(l.parent_class),unsigned(l.parent_accuracy),l.parent_bound_ns,l.correction_age_ms,l.map_life_ms,l.rate_ppb,l.residual_ns,unsigned(l.losses),unsigned(l.recoveries),unsigned(l.link_samples),l.link_rms_ns,unsigned(l.parent_quality),unsigned(l.trained),unsigned(l.slow_fit),unsigned(l.model_valid),l.phase_ns,l.reference_age_ms);
 f.format("W12_LORA_COUNTERS accepted=%" PRIu32 " rejected=%" PRIu32 " replayed=%" PRIu32 " unmatched=%" PRIu32 " overflow=%" PRIu32 " metadata=%" PRIu32 " metadata_misses=%" PRIu32 " RXdone=%" PRIu32 " CRCbad=%" PRIu32 " malformed=%" PRIu32 " SPIok=%" PRIu32 " SPIerror=%" PRIu32 " invalid_capture=%" PRIu32 " capture_overflow=%" PRIu32 " map_accepted=%" PRIu32 " map_rejected=%" PRIu32 " TX=FORBIDDEN\n",l.accepted,l.rejected,l.replayed,l.unmatched,l.overflow,l.metadata,l.metadata_misses,l.rx_done,l.crc_bad,l.malformed,l.spi_ok,l.spi_error,l.invalid_capture,l.capture_overflow,l.map_accepted,l.map_rejected);
 f.format("W12_LORA_HARDWARE requested=%u active=%u fault=%u error=%" PRId32 " stage=%u opcode=%u generation=%" PRIu32 " off_ack_generation=%" PRIu32 " off_ack=%u SPI_retired=%u capture_released=%u reset_asserted=%u capture_enclosure_ns=%" PRIu32 " work_max_us=%" PRIu32 " stack_unused=%" PRIu32 " heartbeat_ms=%" PRIu32 " RSSI_dbm=%d SNR_quarter_db=%d timestamp=HARDWARE_HEADER_VALID_FINE20 physical_bias=UNKNOWN durable_fault_journal=UNAVAILABLE\n",unsigned(l.requested),unsigned(l.active),unsigned(l.fault),l.error,unsigned(l.stage),unsigned(l.opcode),l.request_generation,l.off_ack_generation,unsigned(l.off_acknowledged),unsigned(l.spi_retired),unsigned(l.capture_released),unsigned(l.reset_asserted),l.capture_bound_ns,l.work_max_us,l.stack_unused,l.heartbeat_ms,int(l.rssi_dbm),int(l.snr_quarter_db));
#ifdef R2_LORA_DUAL_PROFILE
 const char* calibration=PTOB_RX_CALIBRATION;
#ifdef PTOB_W12_MR_DELAY_NS
 if(l.mr&&!l.sr)calibration="LR2021_PPS_FIT_UNQUALIFIED";
#elif defined(PTOB_HV4_MR_DELAY_NS)
 if(l.mr&&!l.sr)calibration="SX1262_PPS_FIT_UNQUALIFIED";
#endif
#ifdef PTOB_W12_SR_DELAY_NS
 if(l.sr)calibration="LR2021_PPS_FIT_UNQUALIFIED";
#elif defined(PTOB_SR_BLE_FIT_NS)
 if(l.sr)calibration="LR2021_BLE_FIT_UNQUALIFIED";
#endif
#ifdef PTOB_HV4_SR_DELAY_NS
 if(l.sr)calibration="SX1262_PPS_FIT_UNQUALIFIED";
#endif
 f.format("W12_LORA_POLICY prediction_n=%" PRIu32 " prediction_recent_rms_ns=%" PRIu32 " prediction_last_ns=%" PRId32,l.predictions,l.prediction_rms,l.prediction_last);
 if(l.hf)calibration=SX1262_HF_CALIBRATION;
#ifdef R2_LORA_LR62
 if(!l.hf&&!l.sr&&!l.mr){
#ifndef PTOB_HV4
  f.format(" hop_channel=%d header_crc=%" PRIu32 " rx_boost=%u",int(l.lr_target)-1,l.header_crc,unsigned(l.rx_boost));
  f.format(" hop_trim_hz=%u",unsigned(PTOB_W12_LR_TRIM_HZ));
  calibration="LR2021_PPS_FIT_UNQUALIFIED";
#else
  calibration="HEADER_PRIOR_UNQUALIFIED";
#endif
  f.format(" mode=%s state=%u sampled_us=%" PRIu64 " UTC_us=%" PRIu64 " wire=3 schedule=12 frequency_hz=HOP SF=8 BW_hz=62500 CR=5 preamble=12 META_hz=922400000 META_BW_hz=500000 RX_ONLY=1 source_freshness=UNKNOWN uncertainty=UNKNOWN model_delay_ns=%u calibration=%s\n",l.mode==1?"KEEP_ON":l.mode==2?"KEEP_OFF":"AUTO",unsigned(l.state),l.sampled_us,l.utc_us,SX1262_LR_DELAY_NS,calibration);
  return;
 }
#endif
 f.format(" mode=%s remaining_ms=%" PRIu32 " ble_locked=%u acquire_us=0 recover_us=0 state=%u core_generation=%" PRIu32 " sampled_us=%" PRIu64 " UTC_us=%" PRIu64 " wire=3 schedule=%u frequency_hz=922400000 SF=%u BW_hz=500000 CR=%u preamble=12 RX_ONLY=1 GNSS_training=NONE source_freshness=UNKNOWN uncertainty=UNKNOWN model_delay_ns=%u calibration=%s\n",l.mode==1?"KEEP_ON":l.mode==2?"KEEP_OFF":"AUTO",l.transition_remaining_ms,unsigned(l.ble_locked),unsigned(l.state),l.generation,l.sampled_us,l.utc_us,l.hf?11u:l.sr?10u:l.mr?9u:8u,l.hf?5u:l.sr?8u:l.mr?10u:11u,l.hf?7u:8u,l.hf?SX1262_HF_DELAY_NS:l.sr?SX1262_SR_DELAY_NS:l.mr?SX1262_MR_DELAY_NS:SX1262_LR_DELAY_NS,calibration);
#else
 f.format("W12_LORA_POLICY mode=%s remaining_ms=%" PRIu32 " ble_locked=%u acquire_us=0 recover_us=0 state=%u core_generation=%" PRIu32 " sampled_us=%" PRIu64 " UTC_us=%" PRIu64 " wire=3 schedule=8 frequency_hz=922400000 SF=11 BW_hz=500000 CR=8 preamble=12 RX_ONLY=1 GNSS_training=NONE source_freshness=UNKNOWN uncertainty=UNKNOWN model_delay_ns=99328000 calibration=" PTOB_RX_CALIBRATION "\n",l.mode==1?"KEEP_ON":l.mode==2?"KEEP_OFF":"AUTO",l.transition_remaining_ms,unsigned(l.ble_locked),unsigned(l.state),l.generation,l.sampled_us,l.utc_us);
#endif
}
