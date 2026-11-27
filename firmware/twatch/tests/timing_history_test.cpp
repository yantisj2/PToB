// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "watch.hpp"
#include <cassert>
using namespace watch;
static void startup_gates(){
 using H=TimingHistory;
 static H history;
 H::Startup gate;
 constexpr uint64_t meta=1000000,cutoff=meta+H::Startup::WarmUs;
 auto submit=[&](uint64_t at,H::Path path,bool locked,uint32_t ble,uint32_t lora,uint64_t first,uint64_t scored){
  H::Sample s;s.at=at/1000;s.until=s.at+125;s.path=path;s.role=H::GM;s.parent=10;s.ble=ble;s.ble_live_ms=125;s.lora=lora;s.clock_lora_ms=at>cutoff?125:0;
  if(!gate.admit(s,locked,at,first,scored))return false;
  history.observe(s);return true;
 };
 assert(!submit(meta,H::Ble,false,8000000,9000000,UINT64_MAX,0));
 assert(!submit(meta+10,H::LoRa,true,8000000,9000000,meta,meta));
 assert(!submit(cutoff-1,H::LoRa,false,1000000,9000000,meta,cutoff-1));
 // The first fit after expiry may still be the previous packet's estimate.
 assert(submit(cutoff,H::LoRa,false,1000000,9000000,meta,cutoff-1));
 assert(history.snapshot(cutoff/1000,1).lora_peak==H::Missing);
 assert(submit(cutoff+125000,H::Ble,false,1000000,7000,meta,cutoff));
 assert(submit(cutoff+250000,H::Ble,true,80,8000,meta,cutoff));
 assert(submit(cutoff+375000,H::Hold,false,120,6000,meta,cutoff));
 assert(submit(cutoff+500000,H::LoRa,false,100,7000,meta,cutoff));
 for(unsigned h:{6,12,24,1}){
  const auto& w=history.snapshot((cutoff+500000)/1000,h);
  assert(w.ble_peak==120&&w.lora_peak==8000&&w.count==1);
  assert(w.ble_ms==125&&w.hold_ms==125&&w.lora_ms==125);
 }
 // Reverse order: BLE locks without a META and records fallback airtime
 // while LoRa RMS stays gated. Both gates start over on a new boot.
 H::Startup reverse;
 H::Sample s;s.path=H::Ble;s.until=125;s.lora=999999;
 for(uint32_t value:{H::Missing,uint32_t(2633),uint32_t(201),uint32_t(200)}){
  s.ble=value;s.ble_live_ms=125;
  assert(!reverse.admit(s,true,0,UINT64_MAX,0)&&reverse.first_ble_ns==H::Missing);
 }
 s.ble=199;s.ble_live_ms=0;assert(!reverse.admit(s,true,0,UINT64_MAX,0));
 s.ble=199;s.ble_live_ms=125;assert(!reverse.admit(s,false,0,UINT64_MAX,0));
 s.ble=199;s.path=H::LoRa;assert(!reverse.admit(s,true,0,UINT64_MAX,0));
 s.path=H::Ble;s.ble=199;s.lora=999999;
 assert(reverse.admit(s,true,0,UINT64_MAX,0)&&s.ble==199&&reverse.first_ble_ns==199&&s.lora==H::Missing);
 s.ble=2633;assert(reverse.admit(s,false,0,UINT64_MAX,0)&&s.ble==2633&&reverse.first_ble_ns==199);
 s.path=H::LoRa;s.lora=999999;
 assert(reverse.admit(s,false,meta,meta,meta)&&s.path==H::LoRa&&s.lora==H::Missing);
 assert(reverse.lora_stage==H::Startup::Warming&&reverse.ble_started);
 H::Startup restarted;assert(!restarted.admit(s,false,meta,UINT64_MAX,0));
}
static void statistics_and_fallback(){
 using H=TimingHistory;using M=H::Metric;
 static H h;H::Sample s;s.path=H::Ble;s.role=H::GM;s.parent=10;s.clock_lora_ms=0;
 for(unsigned t=0;t<=3600000;t+=125){
  s.at=t;s.until=t+125;s.ble_live_ms=s.lora_live_ms=125;
  s.ble_fit_id=1+t/250;s.ble=t%500<250?500:100;
  s.lora_fit_id=1+t/60000;s.lora=t<60000?900000:300000;
  if(t&&t%60000==0)++s.clock_lora_ms;
  h.observe(s);
 }
 for(unsigned hours:{1,6,12,24}){
  const auto& w=h.snapshot(3600000,hours);
  assert(w.total_ble.metric(M::Peak)==500&&w.total_ble.metric(M::Current)==500);
  assert(w.total_ble.metric(M::Mean)==300);
  assert(w.total_lora.count==(hours==1?60:61));
  assert(w.total_lora.metric(M::Mean)==(hours==1?300000:309836));
  assert(w.lora_ms==(hours==1?59:60));
  for(auto level:w.ribbon)assert(level<=1);
 }
 assert(h.live(true,3600124)==500&&h.live(true,3600125)==H::Missing);
 s.at+=60000;s.until=s.at+125;s.clock_lora_ms+=60000;s.path=H::LoRa;h.observe(s);
 auto before=h.snapshot(s.at,6).lora_ms;assert(before==60);
 for(unsigned i=0;i<2400;++i){
  s.at+=125;s.until=s.at+125;s.clock_lora_ms+=125;h.observe(s);
 }
 const auto& w=h.snapshot(s.at,1);assert(w.lora_ms>=300000);
 assert(std::count(w.ribbon,w.ribbon+H::Pixels,6)>15);
}
int main(){
 startup_gates();statistics_and_fallback();
 using H=TimingHistory;static H history;H::Sample s;
 // Two different parents at the same depth count separately. A fit may arrive
 // before BLE takes over. A publication gap ends at the previous expiry.
 for(unsigned t=0;t<60000;t+=125){
  s.clock_lora_ms=std::min(15000u,t>30000?t-30000:0u);s.at=t;s.until=t+125;s.path=t<30000?H::Ble:t<45000?H::LoRa:H::Hold;
  s.role=t<20000?H::GM:t<30000?H::RC1:H::RC2;
  s.parent=t<20000?11:t<25000?12:13;s.ble=t==32000?800:70;s.lora=9000;history.observe(s);
 }
 s.at=70000;s.until=s.at;s.ble=s.lora=H::Missing;history.observe(s);
 for(unsigned h:{1,6,12,24}){
  const auto& w=history.snapshot(70000,h);
  assert(w.ble_ms==30000&&w.lora_ms==15000&&w.hold_ms==15000&&w.unknown_ms==h*3600000-60000);
  assert(w.ble_peak==800&&w.lora_peak==9000&&w.count==3&&w.rows[0].ms==20000);
  assert(w.columns[29].primary()==H::GM&&w.columns[29].ble.role==H::RC2);
 }
 // Capacity overflow remains in total BLE time, and old identities expire after retention.
 for(unsigned k=0;k<20;++k){
  s.at=120000+k*100;s.until=s.at+100;s.parent=200+k;s.path=H::Ble;s.role=H::RC1;history.observe(s);
 }
 s.at=122000;s.until=s.at;history.observe(s);
 assert(history.snapshot(s.at,1).unnamed_ms==700);
 s.at=2*H::Day;s.until=s.at+100;s.parent=300;s.role=H::RC2;history.observe(s);
 s.at+=100;s.until=s.at;history.observe(s);
 const auto& w=history.snapshot(s.at,1);assert(w.count==1&&w.rows[0].ms==100&&w.rows[0].parent.id==300);
 assert(w.lora_peak==H::Missing&&w.ble_peak==H::Missing);
 View v;v.screen=Screen::Launcher;v.touch(173,420,1);assert(v.screen==Screen::Timing);
 for(auto h:{1,6,12,24}){int x=h==1?80:h==6?160:h==12?240:330;v.touch(x,98,2);assert(v.timing_hours==h&&!v.radio_request&&!v.dirty);}
 v.touch(150,210,3);assert(v.timing_metric==H::Metric::Current);
 v.touch(150,315,3);assert(v.timing_metric==H::Metric::Mean);
 v.touch(80,98,3);v.touch(150,243,3);assert(v.timing_metric==H::Metric::Mean&&v.timing_hours==1);
 v.touch(150,210,3);assert(v.timing_metric==H::Metric::Peak&&!v.dirty&&!v.radio_request);
 v.touch(200,380,3);assert(v.screen==Screen::Sources);v.touch(310,345,4);assert(v.timing_page==1);
 v.touch(62,52,5);assert(v.screen==Screen::Timing);v.touch(62,52,6);assert(v.screen==Screen::Launcher);
}
