// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Jonathan Yantis.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// Immutable worker snapshot. Unknown bounds/boots stay unknown; polling cannot
// renew an original event, companion, source envelope or physical120s passive timing lease.
struct w12_lora_view {
#ifdef R2_LORA_DUAL_PROFILE
 bool mr,sr,hf;uint32_t gap_ms;
 uint64_t watch_us,watch_at;
 uint32_t predictions,prediction_rms;
 int32_t prediction_last;
#endif
 uint64_t sampled_us,utc_us,until_us,edge_us,edge_tick,capture_epoch;
 uint64_t model_tick16,model_ns,origin80;
 uint64_t emitter,emitter_boot,root,root_boot,parent,parent_boot,stream;
 uint64_t created_ns,expires_ns,event_ns,metadata_us,meta_utc_ns;
 uint32_t source_epoch,generation,meta_seed,meta_cursor,sequence,corrected_sequence,map_generation,map_age_us;
 uint32_t accepted,rejected,replayed,overflow,unmatched,metadata,metadata_misses;
 uint32_t link_rms_ns,fit_span_ms,age_ms,reference_age_ms,snapshot_age_ms,diagnostic_sequence;
 uint32_t parent_bound_ns,correction_age_ms,map_life_ms,residual_ns;
 int32_t rate_ppb,phase_ns;uint16_t quality_known,quality_values,events;
 uint8_t context[16],state,assurance,authority,kind,scale,link_samples;
 uint8_t role,hop,parent_class,parent_accuracy,losses,recoveries;
 bool requested,active,fault,metadata_known,time_valid,parent_quality,trained,slow_fit,model_valid;
 uint32_t rx_done,crc_bad,malformed,spi_ok,spi_error,invalid_capture,capture_overflow;
 uint32_t map_accepted,map_rejected,capture_bound_ns,work_max_us,stack_unused,heartbeat_ms;
 uint32_t request_generation,off_ack_generation;
 int32_t error;int16_t rssi_dbm,snr_quarter_db;
#if defined(R2_LORA_LR62) && !defined(PTOB_HV4)
 uint32_t header_crc;
 uint8_t lr_target,rx_boost;
#endif
 uint8_t mode,stage,opcode;uint32_t transition_remaining_ms;
 uint32_t rc9_hold_remaining_ms;
 bool off_acknowledged,spi_retired,capture_released,reset_asserted,ble_locked;
};
bool w12_lora_project(uint64_t tick,uint64_t anchor,uint64_t ns,int32_t rate,int32_t phase,uint64_t* out);
#ifdef __cplusplus
}
#endif
