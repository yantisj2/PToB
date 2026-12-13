/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */

/* Compact owner-side storage. Slots are assigned on first sighting and stay
 * fixed while fresh. Admission candidates and their ranking are independent. */
struct ht1_peer_scan {
 uint64_t id[R2_HT1_PEERS];
 uint16_t seen[R2_HT1_PEERS]; /* Uptime in 128 ms steps. */
 int8_t rssi[R2_HT1_PEERS];
 uint8_t role[R2_HT1_PEERS];
};
_Static_assert(sizeof(struct ht1_peer_scan)==48,"Bounded passive peer storage");

static unsigned ht1_scan_slot(struct ht1_peer_scan *scan,uint64_t id,uint16_t now,bool selected)
{
 unsigned free_slot=R2_HT1_PEERS;
 for(unsigned i=0;i<R2_HT1_PEERS;++i){
  unsigned age=(uint16_t)(now-scan->seen[i])*128u;
  if(scan->id[i]==id&&age<R2_HT1_PEER_CACHE_MS)return i;
  if(free_slot==R2_HT1_PEERS&&
     (!scan->id[i]||age>=R2_HT1_PEER_FRESH_MS))free_slot=i;
 }
 return selected&&free_slot==R2_HT1_PEERS?R2_HT1_PEERS-1:free_slot;
}

static int8_t ht1_smooth_rssi(int8_t previous,int8_t measured)
{
 int delta=measured-previous;
 if(delta>2)return (int8_t)(previous+(delta+1)/4);
 if(delta<-2)return (int8_t)(previous+(delta-1)/4);
 return previous;
}

static void ht1_scan_note(struct ht1_peer_scan *scan,uint64_t id,uint32_t now,
                          int8_t rssi,uint8_t depth,uint8_t flags,bool selected)
{
 if(!id||rssi>=0||rssi==-128)return;
 unsigned slot=ht1_scan_slot(scan,id,(uint16_t)(now>>7),selected);
 if(slot==R2_HT1_PEERS)return;
 if(scan->id[slot]==id)rssi=ht1_smooth_rssi(scan->rssi[slot],rssi);
 scan->id[slot]=id;
 scan->seen[slot]=(uint16_t)(now>>7);
 scan->rssi[slot]=rssi;
 scan->role[slot]=(uint8_t)(depth<<2)|flags;
}

/* Called by the running owner as well, so expired slots cannot reappear
 * after the short counter wraps while the screen is elsewhere. */
static void ht1_scan_expire(struct ht1_peer_scan *scan,uint32_t now)
{
 for(unsigned i=0;i<R2_HT1_PEERS;++i)
  if((uint16_t)((now>>7)-scan->seen[i])>=R2_HT1_PEER_CACHE_MS/128u)scan->id[i]=0;
}

static void ht1_scan_copy(const struct ht1_peer_scan *scan,struct r2_ht1_peers *out,uint32_t now)
{
 for(unsigned i=0;i<R2_HT1_PEERS;++i)
  out->peers[i]=(struct r2_ht1_peer){.id=scan->id[i],
    .seen_ms=(now&~UINT32_C(127))-(uint16_t)((now>>7)-scan->seen[i])*128u,
    .rssi_dbm=scan->rssi[i],.depth=scan->role[i]>>2,.flags=scan->role[i]&3};
}
