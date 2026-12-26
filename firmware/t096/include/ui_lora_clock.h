/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include "ui.h"
bool lora_watch_selected(const struct r2_ui_model *m);
uint32_t __attribute__((noinline)) lora_gap_ms(void);
bool lora_at(const struct r2_ui_model *m,uint64_t now,uint64_t until,int64_t *utc);
bool lora_input_current(const struct r2_ui_model *m,uint64_t now);
bool lora_current(const struct r2_ui_model *m,uint64_t now);
bool lora_observer_current(const struct r2_ui_model *m,uint64_t now);
uint32_t lora_metric_ns(const struct r2_lora_view *v);
bool lora_precision_recent(const struct r2_ui_model *m,uint64_t now,uint32_t limit_ms);
bool lora_face_current(const struct r2_ui_model *m,uint64_t now);
bool lora_early_face(const struct r2_lora_view *v);
bool lora_dial_current(const struct r2_ui_model *m,uint64_t now);
bool lora_rms_current(const struct r2_ui_model *m,uint64_t now);
