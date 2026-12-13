/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#ifdef R2_HT1
_Static_assert(sizeof(struct r2_link_quality_view)==24,"RSSI uses existing delivery padding");
#include "ht1_peer_scan.inc"
static struct ht1_peer_scan ht1_sightings;

static void rc_delivery_packet(const struct rc7_packet *packet,const struct r2_radio_record *r){
 if(!r2_link_quality_rx(&delivery,packet->train,r->event,mono_us()))return;
 bool previous=delivery.view.rssi_valid;
 delivery.view.rssi_valid=r->rssi_dbm<0&&r->rssi_dbm!=-128&&delivery.parent==packet->sender&&
  delivery.boot==packet->boot&&delivery.epoch==packet->epoch;
 delivery.view.rssi_dbm=previous&&delivery.view.rssi_valid?
  ht1_smooth_rssi(delivery.view.rssi_dbm,r->rssi_dbm):r->rssi_dbm;
}

static void ht1_observe_peer(uint64_t id,int8_t rssi,uint8_t depth,uint8_t flags){
 if(id==self_identity)return;
 k_mutex_lock(&state_lock,K_FOREVER);
 ht1_scan_note(&ht1_sightings,id,k_uptime_get_32(),rssi,depth,flags,false);
 k_mutex_unlock(&state_lock);
}

static void ht1_observe_clear(void){
 k_mutex_lock(&state_lock,K_FOREVER);
 ht1_sightings=(struct ht1_peer_scan){0};
 k_mutex_unlock(&state_lock);
}

/* Runs under state_lock with the timing owner's already validated reception.
 * An observed parent uses its existing quadrant, even after a handoff. */
static void ht1_observe_publish(void){
 uint8_t depth=parent_known?routes.node[parent_index].depth:0;
 status.relay.time_relay_hops=depth;
 uint32_t now=k_uptime_get_32();
 ht1_scan_expire(&ht1_sightings,now);
 const struct r2_link_quality_view *q=&delivery.view;
 if(q->rssi_valid&&parent_known&&delivery.parent==routes.node[parent_index].id&&
    now-(uint32_t)(q->last_rx/1000)<1500){
  uint8_t flags=depth?R2_HT1_PEER_RELAY|R2_HT1_PEER_PUBLISHING:0;
  ht1_scan_note(&ht1_sightings,delivery.parent,now,q->rssi_dbm,depth,flags,true);
 }
}
#define ht1_discovery_budget(count) ((count)<4)
#else
#define rc_delivery_packet(packet,r) ((void)r2_link_quality_rx(&delivery,(packet)->train,(r)->event,mono_us()))
#define ht1_observe_peer(id,rssi,depth,flags) ((void)0)
#define ht1_observe_publish() ((void)0)
#define ht1_observe_clear() ((void)0)
#define ht1_discovery_budget(count) ((void)(count),true)
#endif
