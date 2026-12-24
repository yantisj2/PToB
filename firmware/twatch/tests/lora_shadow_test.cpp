// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "lora_shadow.hpp"
#include <cassert>
#include <cstdio>
using watch::LoRaShadow;
static uint8_t ctx[16]={1};
static void pair(LoRaShadow& s,unsigned i,uint64_t edge,uint64_t delay=2500000){s.observe(3,ctx,1,i*2,edge,edge,true);s.observe(4,ctx,1,i*2,edge+delay,edge,true);s.tick(edge+delay);}
static LoRaShadow trained(){
 LoRaShadow s;s.tick(1000000);s.observe(2,ctx,1,0,1000000,0,true);
 for(unsigned i=0;i<12;++i)pair(s,i,8000000+30000000ULL*i);
 assert(!s.v.tracking); // Cannot guess META phase from a single packet.
 s.observe(2,ctx,1,24,361000000,0,true);s.tick(361000000);
 assert(s.v.tracking&&s.v.qualified==4&&s.v.meta_phase);return s;
}
int main(){
 LoRaShadow mr;mr.profile(15000000,360000000);mr.tick(1000000);mr.observe(2,ctx,1,0,1000000,0,true);
 for(unsigned i=0;i<24;i++)pair(mr,i,8000000+15000000ULL*i);
 mr.observe(2,ctx,1,48,361000000,0,true);
 assert(mr.v.tracking&&mr.v.next_meta==721000000);
 pair(mr,24,368000000);
 assert(mr.v.next_sync==383000000&&!mr.receive_due(380999999)&&mr.receive_due(381000000));
 mr.profile(30000000,360000000);assert(!mr.v.tracking&&!mr.v.next_sync&&mr.receive_due(381000000));
 LoRaShadow sr;sr.profile(5000000,180000000);sr.tick(1000000);sr.observe(2,ctx,1,0,1000000,0,true);
 for(unsigned i=0;i<36;i++)pair(sr,i,2500000+5000000ULL*i,600000);
 sr.observe(2,ctx,1,72,181000000,0,true);
 assert(sr.v.tracking&&sr.v.next_meta==361000000&&sr.v.next_sync==182500000);
 pair(sr,36,182500000,600000);
 assert(sr.v.next_sync==187500000&&sr.receive_due(184500000)&&sr.receive_due(184999999));
 sr.tick(195500001);assert(!sr.v.tracking&&sr.v.would_rx&&sr.v.misses==1);
 auto s=trained();assert(s.v.next_sync==368000000);s.tick(366000000);assert(s.v.would_rx);
 pair(s,12,368000000);assert(s.v.tracking&&s.v.outside==0);
 assert(!s.receive_due(370500000)); // Complete FOLLOW: no tail dwell.
 s.tick(377000000);assert(!s.v.would_rx);for(uint64_t t=377020000;t<=396000000;t+=20000)s.tick(t);assert(s.v.sleep_us>=16000000);
 s.tick(396000000);assert(s.v.would_rx);
 pair(s,13,398000000);assert(s.v.tracking&&s.v.outside==0);
 s.tick(437000001);assert(!s.v.tracking&&s.v.misses==1&&s.v.would_rx);
 s=trained();pair(s,12,377000000);assert(s.v.outside>0&&!s.v.tracking); // late FOLLOW outside frozen window
 s=trained();uint8_t other[16]={2};s.observe(2,other,2,0,362000000,0,true);assert(!s.v.tracking&&!s.v.qualified&&!s.v.meta_phase);
 s=trained();s.tick(362000000,false);assert(!s.v.tracking&&s.v.would_rx&&!s.v.meta_phase);
 s.tick(363000000,false);assert(s.v.inactive_us==1000000);
 s=trained();s.observe(2,ctx,1,24,362000000,0,false);assert(!s.v.tracking);
 s=trained();s.tick(1);assert(!s.v.tracking&&s.v.reason==7);
 s=trained();pair(s,13,368000000);assert(!s.v.tracking&&s.v.qualified==1); // skipped cursor
 s=trained();s.observe(2,ctx,1,24,362000000,0,true);assert(!s.v.tracking); // irregular META => relearn
 // Wake starts two seconds before SYNC; successful FOLLOW ends RX immediately.
 s=trained();pair(s,12,368000000);s.tick(377000000);
 assert(!s.receive_due(395999999)&&s.receive_due(396000000));
 assert(s.receive_due(406000000));s.tick(406000001);
 assert(!s.v.tracking&&!s.v.meta_phase&&s.v.qualified==0&&s.receive_due(500000000));
 for(unsigned i=14;i<19;i++)pair(s,i,8000000+30000000ULL*i);
 assert(!s.v.tracking); // Fresh pairs alone cannot revive discarded META phase.
 s=trained();for(unsigned i=12;i<24;i++)pair(s,i,8000000+30000000ULL*i);
 s.tick(725000001);assert(!s.v.tracking&&!s.v.meta_phase&&s.v.reason==8);
 // After complete phase/cadence reacquisition sleep may resume.
 s.observe(2,ctx,1,48,721000000,0,true);
 for(unsigned i=24;i<36;i++)pair(s,i,8000000+30000000ULL*i);
 s.observe(2,ctx,1,72,1081000000,0,true);s.tick(1081000000);
 assert(s.v.tracking&&s.v.qualified==4);
 puts("PASS guarded receive windows: four pairs plus observed META phase, frozen pre-event coverage, full pair tail, virtual residency, missing/late/context/OFF/withdrawal/rollback/skip recovery");
}
