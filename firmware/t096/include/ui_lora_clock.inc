/* SPDX-License-Identifier: Apache-2.0 */
/* Time selection and freshness gates used by both Nordic renderers. */
bool lora_watch_selected(const struct r2_ui_model *m){return m->lora.choice==RC8_SELECT_LORA||m->lora.display_held||m->lora.display_acquiring;}
uint32_t __attribute__((noinline)) lora_gap_ms(void){return R2_LORA_GAP_MS;}
bool lora_at(const struct r2_ui_model *m,uint64_t now,uint64_t until,int64_t *utc){
 const struct r2_lora_view *v=&m->lora;
 uint64_t at=v->sampled_us/1000,fraction=v->sampled_us%1000;
 if(now<m->sampled_ms||now-m->sampled_ms>2500||!m->platform_ready||m->profile_switching||
    !v->requested||!v->active||v->fault||!v->utc_us||now>UINT64_MAX/1000||
    now<at||v->sampled_us>=until||now>=until/1000||v->utc_us<fraction||
    (now-at)*1000>(uint64_t)INT64_MAX||v->utc_us-fraction>(uint64_t)INT64_MAX-(now-at)*1000)return false;
 if(utc)*utc=(int64_t)(v->utc_us-fraction+(now-at)*1000);
 return true;
}
bool lora_input_current(const struct r2_ui_model *m,uint64_t now){
 return m->lora.state==RC8_AVAILABLE&&lora_at(m,now,m->lora.until_us,NULL);
}
bool r2_ui_lora_primary(const struct r2_ui_model *m,uint64_t now){
 const struct r2_lora_view *v=&m->lora;
 bool explicit_lora=m->ble_rx_supported&&!m->ble_rx_requested&&v->requested&&!v->transmitter;
 if(!lora_watch_selected(m))return explicit_lora;
 if(explicit_lora)return true;
 bool ble_current=r2_ui_ble_current(m,now);
 bool ble_present=now>=m->sampled_ms&&now-m->sampled_ms<=2500&&m->platform_ready&&
  !m->profile_switching&&m->ble_active&&(!m->ble_rx_supported||m->ble_rx_requested)&&
  (ble_current||m->sync_attempt);
 if(ble_present&&ble_current&&m->profile_rc&&m->clock.valid&&!m->ble_local_holdover)return false;
 /* A retained estimate is still useful on the independent RF page, but may
  * not replace a live BLE acquisition screen. Qualified LoRa can cover
  * acquisition while the RC has no live BLE clock. */
 bool qualified=v->time_valid&&v->quality_known&&!v->display_held&&
  !v->display_acquiring&&lora_input_current(m,now);
#if defined(R2_LORA_PASSIVE_SLOW)||defined(R2_LORA_PASSIVE_FAST)
 qualified=qualified&&v->context_known&&v->rx_age_ms<35000&&
  now-m->sampled_ms<35000-v->rx_age_ms;
#endif
 return !ble_present||qualified||(v->lr_pair&&v->display_acquiring&&!ble_current);
}
bool lora_current(const struct r2_ui_model *m,uint64_t now){
 const struct r2_lora_view *v=&m->lora;
 if(!lora_watch_selected(m)||v->transmitter)return false;
 if(v->choice==RC8_SELECT_LORA&&v->state==RC8_AVAILABLE)return lora_at(m,now,v->until_us,NULL);
 #ifdef R2_LORA_PASSIVE_SLOW
 /* Explicit same-boot display cache; native freshness remains expired. */
 return v->choice==RC8_SELECT_NONE&&v->state==RC8_EXPIRED&&(v->display_held||v->display_acquiring)&&
  !v->time_valid&&!v->quality_known&&
  (v->display_until_us==UINT64_MAX
#ifdef R2_LORA_DUAL_PROFILE
   ||(v->radio_schedule==8&&(v->display_acquiring||v->display_held)&&v->metadata_cached&&!v->observer_available&&
      (v->lr_pair||(v->context_known&&v->display_until_us<=v->tz_until_us)))
#endif
  )&&lora_at(m,now,v->display_until_us,NULL);
#else
 return v->choice==RC8_SELECT_NONE&&v->state==RC8_EXPIRED&&v->display_held&&
  v->until_us<=UINT64_MAX-(R2_LORA_DISPLAY_HOLD_US-RC8_HOLD_US)&&
  v->display_until_us<=v->until_us+R2_LORA_DISPLAY_HOLD_US-RC8_HOLD_US&&lora_at(m,now,v->display_until_us,NULL);
#endif
}
bool lora_observer_current(const struct r2_ui_model *m,uint64_t now){
 return !m->lora.transmitter&&m->lora.observer_available&&lora_at(m,now,m->lora.display_until_us,NULL);
}
uint32_t lora_metric_ns(const struct r2_lora_view *v){
 if(v->lr_fine)return v->prediction_rms_ns;
#ifndef R2_LORA_DUAL_PROFILE
 if(v->metadata_cached)return v->prediction_rms_ns;
#endif
 return v->link_rms_ns;
}
#ifdef R2_LORA_PASSIVE_SLOW
/* Age of the last accepted precision pair, never the frozen fit reference or
 * DISC/META traffic. Keep the UTC/TZ cache while expiring dial presentation. */
bool lora_precision_recent(const struct r2_ui_model *m,uint64_t now,uint32_t limit_ms){
 const struct r2_lora_view *v=&m->lora;uint64_t at=v->sampled_us/1000;
 return now>=at&&v->rx_age_ms<=limit_ms&&now-at<=limit_ms-v->rx_age_ms;
}
#endif
bool lora_face_current(const struct r2_ui_model *m,uint64_t now){
 return lora_current(m,now)
#ifdef R2_LORA_PASSIVE_SLOW
  &&(m->lora.metadata_cached||lora_precision_recent(m,now,300000u))
#endif
  ;
}
/* Permit an early watch face using actual pre-update prediction errors.
 * No fitted two-point residual, source grant or change to the trained map. */
bool lora_early_face(const struct r2_lora_view *v){
 return v->lr_fine||(v->display_acquiring&&v->metadata_cached&&v->observer_available&&
  v->context_known&&v->prediction_n&&v->prediction_rms_ns<10000);
}
bool lora_dial_current(const struct r2_ui_model *m,uint64_t now){
 return lora_face_current(m,now)&&(!m->lora.metadata_cached||
  ((m->lora.context_known||m->lora.lr_fine)&&((m->lora.quality_known&&!m->lora.display_acquiring)||lora_early_face(&m->lora))&&(uint64_t)m->lora.rx_age_ms+now-m->sampled_ms<lora_gap_ms()));
}
bool lora_rms_current(const struct r2_ui_model *m,uint64_t now){
 if(m->lora.metadata_cached)return m->lora.prediction_n&&(m->lora.lr_fine||lora_metric_ns(&m->lora))&&lora_metric_ns(&m->lora)!=UINT32_MAX&&
  (lora_observer_current(m,now)||lora_input_current(m,now)||lora_current(m,now));
 return !m->lora.transmitter&&lora_input_current(m,now)&&m->lora.link_samples>=4&&
#if defined(R2_LORA_PASSIVE_FAST)||defined(R2_LORA_PASSIVE_SLOW)
  m->lora.quality_known&&
#endif
  m->lora.fit_age_ms<R2_LORA_FIT_HOLD_MS&&now-m->sampled_ms<R2_LORA_FIT_HOLD_MS-m->lora.fit_age_ms;
}
