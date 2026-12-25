// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Jonathan Yantis.
// Passive wire3 receiver. No BLE model, transmitter or clock authority.
#include "lora_core.h"
#include "esp_lora/lora_passive_core.h"
#ifdef R2_LORA_DUAL_PROFILE
#include "lora_discovery.h"
struct esp_lora_scan esp_scan;
#include "esp_lora/lora_receiver_watch.h"
static struct lp_receiver_watch observer;
#if defined(PTOB_HV4) && defined(PTOB_ESP_P1)
#include "../../hv4/main/hf_filter.h"
static struct sr_observer hf_observer;
#endif
#endif
#include <string.h>
static struct lp_rx receiver;
#ifdef R2_LORA_LR62
#include "lr62_rx.h"
#endif
// Per-emitter ordering survives RX OFF/ON; full tables never evict history.
enum { ReplayPeers=4 };
static struct {uint64_t emitter;struct lp_replay floor;} replay[ReplayPeers];
static struct r2_group_config group;
static uint64_t factory_id,current_tick,current_epoch,current_us,meta_us;
static uint32_t generation,metadata,rejected,replayed;
static bool enabled,time_valid;
static void inc(uint32_t *n){if(*n<UINT32_MAX)++*n;}
bool w12_rc8_init(uint64_t factory,uint64_t source,uint64_t id,uint32_t epoch,const uint8_t key[32]){
 // Legacy source hint does not select the authenticated field emitter.
 (void)source;
 if(!key||!factory)return false;
 group=(struct r2_group_config){.id=id,.epoch=epoch};memcpy(group.psk,key,32);
 if(!r2_group_valid(&group))return false;
#if defined(R2_LORA_DUAL_PROFILE) && defined(PTOB_HV4) && defined(PTOB_ESP_P1)
 memset(&hf_observer,0,sizeof hf_observer);
#endif
 lp_rx_clear(&receiver);memset(&replay,0,sizeof replay);factory_id=factory;
 generation=metadata=rejected=replayed=0;current_tick=current_epoch=current_us=meta_us=0;enabled=time_valid=false;return true;
}
uint32_t w12_rc8_switch(bool on){
#ifdef R2_LORA_DUAL_PROFILE
 esp_scan=(struct esp_lora_scan){0};
#ifdef R2_LORA_LR62
 lr_epoch=lr_applied=0;
#endif
#endif
 if(generation==UINT32_MAX){enabled=false;return 0;}
#ifdef R2_LORA_DUAL_PROFILE
 memset(&observer,0,sizeof observer);
#if defined(PTOB_HV4) && defined(PTOB_ESP_P1)
 memset(&hf_observer,0,sizeof hf_observer);
#endif
#endif
 ++generation;enabled=on;lp_rx_clear(&receiver);time_valid=false;current_tick=current_epoch=current_us=meta_us=0;return generation;
}
void w12_rc8_clock(uint64_t tick,uint64_t epoch,uint64_t now){
 if(!enabled)return;
 lp_rx_expire(&receiver,now);
 if(!tick||!epoch||(current_epoch==epoch&&(tick<current_tick||now<current_us))){
#ifdef R2_LORA_DUAL_PROFILE
  lp_receiver_watch_fence(&observer,4);
#endif
  lp_rx_clear(&receiver);time_valid=false;return;
 }
 current_tick=tick;current_epoch=epoch;current_us=now;
 (void)lp_rx_discipline(&receiver,tick,epoch,now);
}
bool w12_rc8_receive(const uint8_t* wire,size_t size,uint64_t tick,uint64_t epoch,uint64_t local,uint64_t now,uint32_t gen){
 if(!enabled||gen!=generation||!wire||!epoch||!tick||now<local){inc(&rejected);return false;}
 lp_rx_expire(&receiver,now);struct lp_packet packet;
#ifdef R2_LORA_DUAL_PROFILE
 esp_scan_hint(wire,size,epoch,local);
#endif
 if(lp_decode(&packet,wire,size,receiver.cached?receiver.context:NULL,&group)||packet.kind==LP_DISC){inc(&rejected);return false;}
#ifdef R2_LORA_LR62
 if(LP_LR62&&!lr_admit(&packet,local,epoch)){inc(&rejected);return false;}
#endif
 if(packet.kind==LP_META){
  if(packet.scope.emitter==factory_id){inc(&rejected);return false;}
  unsigned peer=0;
  for(;peer<ReplayPeers;++peer)if(replay[peer].emitter==packet.scope.emitter||!replay[peer].emitter)break;
  if(peer==ReplayPeers){inc(&rejected);return false;}
  if(!lp_replay_admit(&replay[peer].floor,&packet)){inc(&replayed);return false;}
  // No independent UTC age/source-error interval exists on this no-GNSS target.
  // Authenticated observation leases are not calibrated age/accuracy bounds.
  if(!lp_rx_meta(&receiver,&packet,&group,NULL,local,now)){inc(&rejected);return false;}
#ifdef R2_LORA_DUAL_PROFILE
#ifdef R2_LORA_LR62
  if(LP_LR62){lr_epoch=epoch;receiver.pending=receiver.hint=receiver.prediction=false;}
#endif
  if(!esp_scan.admitted||(LP_LR62&&!receiver.last_tick))esp_scan_admit(local);
  if(!lp_receiver_watch_meta(&observer,&packet,&group,epoch,local,now))lp_receiver_watch_fence(&observer,2);
#endif
  replay[peer].emitter=packet.scope.emitter;lp_replay_commit(&replay[peer].floor,&packet);time_valid=packet.time_valid;meta_us=local;inc(&metadata);return false;
 }
 if(!receiver.cached||!time_valid){inc(&rejected);return false;}
 if(packet.kind==LP_SYNC){
  const bool ok=lp_rx_sync(&receiver,packet.cursor,tick,epoch,local,now);
#ifdef R2_LORA_DUAL_PROFILE
  if(ok)(void)lp_receiver_watch_sync(&observer,packet.cursor,tick,epoch,local,now);
#endif
  if(!ok)inc(&rejected);
  return false;
 }
 const bool ok=lp_rx_follow(&receiver,&packet,NULL,epoch,now);
#ifdef R2_LORA_DUAL_PROFILE
#if defined(PTOB_HV4) && defined(PTOB_ESP_P1)
 if(ok)hv4_hf_update(&hf_observer,&receiver,tick);
#endif
 if(ok)esp_scan_admit(receiver.last_us);
 if(ok&&!lp_receiver_watch_follow(&observer,&packet,epoch,now,false,0))lp_receiver_watch_fence(&observer,4);
#endif
 if(!ok)inc(&rejected);
 else for(unsigned peer=0;peer<ReplayPeers;++peer)if(replay[peer].emitter==receiver.scope.emitter){
  const uint32_t next=packet.cursor<=UINT32_MAX-2?packet.cursor+2:UINT32_MAX;
  if(next>replay[peer].floor.cursor)replay[peer].floor.cursor=next;
  break;
 }
 return ok;
}
void w12_rc8_snapshot(struct w12_lora_view* out,uint64_t now){
 if(!out)return;
 lp_rx_expire(&receiver,now);memset(out,0,sizeof *out);const struct lp_rx* r=&receiver;
#ifdef R2_LORA_DUAL_PROFILE
 const unsigned schedule=LP_SCHEDULE;
 out->mr=schedule==9;out->sr=schedule==10;out->hf=LP_HF;out->gap_ms=SX1262_GAP_MS;
#endif
 out->sampled_us=now;out->generation=generation;out->state=enabled?1:0;
 out->emitter=r->scope.emitter;out->emitter_boot=r->scope.boot;out->root=r->scope.root;out->root_boot=r->scope.root_boot;out->parent=r->scope.parent;out->parent_boot=r->scope.parent_boot;out->stream=r->scope.stream;out->source_epoch=r->scope.epoch;out->kind=r->scope.kind;out->scale=1;
 memcpy(out->context,r->context,16);out->sequence=r->highest;out->corrected_sequence=r->highest;out->accepted=r->accepted;out->rejected=rejected;out->replayed=replayed;out->unmatched=r->missing;out->metadata=metadata;
 // Live LR pairs retain the admitted context. The original META timestamp
 // remains unchanged, so neither metadata age nor authority is refreshed.
 out->metadata_known=r->cached&&lp_tracking(r,now,current_epoch);
 out->time_valid=time_valid&&out->metadata_known;
 out->meta_seed=r->scope.seed;out->meta_cursor=r->meta_cursor;out->meta_utc_ns=r->last_meta_ns;
 out->metadata_us=meta_us;out->diagnostic_sequence=r->serial;out->snapshot_age_ms=meta_us&&now>=meta_us?(uint32_t)((now-meta_us)/1000):UINT32_MAX;
 out->parent_bound_ns=out->residual_ns=out->correction_age_ms=out->map_life_ms=UINT32_MAX;
 out->age_ms=UINT32_MAX;out->link_rms_ns=UINT32_MAX;
 out->trained=r->trained;out->slow_fit=r->hold_selected;
 out->model_valid=r->display_valid&&!r->display_acquiring&&r->model_accepted==r->accepted;
 out->phase_ns=r->display_phase_ns;
 out->reference_age_ms=out->model_valid&&now>=r->display_us&&(now-r->display_us)/1000<=UINT32_MAX?(uint32_t)((now-r->display_us)/1000):UINT32_MAX;
 if(r->last_tick){
  out->edge_us=r->last_us;out->edge_tick=r->last_tick;out->capture_epoch=r->last_epoch;out->event_ns=r->last_tx_ns;
  out->age_ms=now>=r->last_us&&(now-r->last_us)/1000<=UINT32_MAX?(uint32_t)((now-r->last_us)/1000):UINT32_MAX;
  if(r->fit_count>1){const uint64_t span=(r->fit[r->fit_count-1].tick-r->fit[0].tick)/16000;out->fit_span_ms=span>UINT32_MAX?UINT32_MAX:(uint32_t)span;}
  out->link_samples=r->fit_count;out->link_rms_ns=r->trained?r->rms_ns:UINT32_MAX;out->rate_ppb=r->display_rate_ppb;
  uint64_t ns;
  if(enabled&&now>=current_us&&now-current_us<250000&&lp_rx_estimate(r,current_tick,current_epoch,now,&ns)){
   // The estimate belongs to the actual preceding clock observation. A later
   // publication cannot relabel that old tick as now or renew either lease.
   out->state=2;out->sampled_us=current_us;out->utc_us=ns/1000;out->until_us=LP_LR62||r->physical_deadline_us<r->observed_deadline_us?r->physical_deadline_us:r->observed_deadline_us;
   out->model_tick16=r->display_tick;out->model_ns=r->display_ns;
  }else if(!r->have_pair)out->state=3;
 }
#ifdef R2_LORA_DUAL_PROFILE
 uint64_t watch_ns;
 if(enabled&&out->time_valid&&r->have_pair&&current_us<=now&&now-current_us<250000&&
    lp_receiver_watch_time(&observer,current_tick,current_epoch,current_us,&watch_ns)){
  out->watch_us=watch_ns/1000;out->watch_at=current_us;
  out->predictions=observer.predictions;out->prediction_rms=lp_receiver_watch_rms(&observer);
  out->prediction_last=observer.last_error;
 }
#endif
 // assurance/authority remain zero: no independently bounded admission or relay.
}
