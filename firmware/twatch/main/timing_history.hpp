// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
namespace watch {
class TimingHistory {
public:
 enum Role:uint8_t {GM,RC1,RC2,RxOnly};
 enum class Metric:uint8_t {Peak,Current,Mean};
 enum Path:uint8_t {Ble,LoRa,Hold,Other,Unobserved};
 static constexpr uint32_t Missing=UINT32_MAX, Minute=60000, Columns=30, Pixels=274, Parents=16;
 static constexpr uint64_t Day=1440ULL*Minute;
 struct Sample {
  uint64_t at=0,until=0,parent=0; // monotonic milliseconds; until bounds delivery credit
  const char* alias=nullptr; // immutable registry entry
  uint32_t ble=Missing,lora=Missing;
  uint64_t clock_lora_ms=UINT64_MAX,ble_fit_id=0,lora_fit_id=0;
  uint16_t ble_live_ms=0,lora_live_ms=0;
  Path path=Hold;
  Role role=RxOnly;
 };
 // Main publisher owns these boot-local gates. The UI gets a value copy
 // alongside the current model so waiting screens work with an empty mailbox.
 struct Startup {
  enum LoRaStage:uint8_t {WaitMeta,Warming,Ready};
  uint32_t first_ble_ns=Missing;
  bool ble_started=false;
  LoRaStage lora_stage=WaitMeta;
  static constexpr uint64_t WarmUs=300000000;
  bool admit(Sample& s,bool locked,uint64_t now,uint64_t first_meta,uint64_t fit_us){
   if(!ble_started&&locked&&s.path==Ble&&s.until>s.at&&s.ble_live_ms&&s.ble<200){
    first_ble_ns=s.ble;ble_started=true;
   }
   if(first_meta!=UINT64_MAX&&now>=first_meta)
    lora_stage=now-first_meta>=WarmUs?Ready:Warming;
   if(!ble_started){
    s.ble=Missing;
    if(s.path==Ble)s.path=Unobserved;
   }
   if(lora_stage!=Ready||fit_us>now||fit_us<first_meta||fit_us-first_meta<WarmUs)s.lora=Missing;
   return ble_started||lora_stage==Ready;
  }
 };
 struct Fit {
  uint64_t sum=0;
  uint32_t value=Missing,count=0,last=Missing;
  uint16_t offset=0;
  Role role=RxOnly,last_role=RxOnly;
  void add(uint32_t v,unsigned when,Role r){
   if(value==Missing||v>=value){value=v;offset=when;role=r;}
  }
  void observe(uint32_t v,unsigned offset,Role role){
   if(v==Missing)return;
   add(v,offset,role);last=v;last_role=role;sum+=v;++count;
  }
  void merge(const Fit& fit){
   if(!fit.count)return;
   add(fit.value,fit.offset,fit.role);
   last=fit.last;last_role=fit.last_role;sum+=fit.sum;count+=fit.count;
  }
  uint32_t metric(Metric mode)const{
   if(mode==Metric::Peak)return value;
   if(mode==Metric::Current)return last;
   return count?uint32_t((sum+count/2)/count):Missing;
  }
 };
 struct Column {
  Fit ble,lora;
  uint32_t dwell[3]{},latest[3]{};
  Role primary()const{
   Role best=RxOnly;
   for(unsigned i=0;i<3;++i)if(dwell[i]&&(best==RxOnly||dwell[i]>dwell[best]||
      (dwell[i]==dwell[best]&&latest[i]>latest[best])))best=Role(i);
   return best;
  }
 };
 struct Parent {uint64_t id=0;const char* name=nullptr;uint64_t last=0;};
 struct Row {Parent parent{};uint32_t ms=0;Role role=RxOnly;};
 struct Window {
  Column columns[Columns]{};uint8_t ribbon[Pixels]{}; // 0 unseen, 1 observed, 2..6 increasing fallback duty
  uint32_t ribbon_ms[Pixels]{};Fit total_ble,total_lora;
  Row rows[Parents]{};uint32_t count=0,ble_ms=0,lora_ms=0,hold_ms=0,other_ms=0,unknown_ms=0,unnamed_ms=0;
  uint32_t ble_peak=Missing,lora_peak=Missing;
 };
private:
 struct Record {
  Fit ble,lora;
  uint32_t tag=UINT32_MAX;
  uint16_t parents[Parents]{},roles[3]{},latest[3]{};
  uint32_t parent_roles=0;
  uint16_t fallback_ms[6]{},hold_ms=0,other_ms=0;
  uint8_t observed=0; // six 10-second cells
 };
 Record records[1441]{};
 Parent parents[Parents]{};
 Sample previous{};
 uint64_t last_ble_id=0,last_lora_id=0;
 unsigned previous_slot=Parents;
 uint64_t cached_at=UINT64_MAX;
 unsigned cached_hours=0;
 Window scratch{};
 Record& record(uint64_t ms){
  const auto minute=uint32_t(ms/Minute);auto& r=records[minute%1441];
  if(r.tag!=minute){r={};r.tag=minute;}return r;
 }
 unsigned resolve(const Sample& s){
  if(s.path!=Ble||!s.parent)return Parents;
  if(previous_slot<Parents&&parents[previous_slot].id==s.parent)return previous_slot;
  unsigned vacant=Parents;
  for(unsigned i=0;i<Parents;++i){
   if(parents[i].id==s.parent)return i;
   if(vacant==Parents&&(!parents[i].id||s.at>parents[i].last+Day+Minute))vacant=i;
  }
  if(vacant<Parents)parents[vacant]={s.parent,s.alias,s.at};
  return vacant;
 }
 void credit(Path path,uint64_t begin,uint64_t end){
  if(path==Unobserved)return;
  while(begin<end){
   auto& r=record(begin);unsigned off=begin%Minute;
   unsigned dt=std::min<uint64_t>(end-begin,Minute-off);
   unsigned mask=((1u<<((off+dt-1)/10000+1))-1)&~((1u<<(off/10000))-1);
   r.observed|=mask;
   switch(path){
   case Ble:
    if(previous.role<RxOnly){
     r.roles[previous.role]+=dt;r.latest[previous.role]=off+dt;
     if(previous_slot<Parents){
      r.parents[previous_slot]+=dt;
      auto shift=2*previous_slot;r.parent_roles=(r.parent_roles&~(3u<<shift))|(unsigned(previous.role)<<shift);
     }
    }
    break;
   case LoRa:
    for(unsigned t=off;t<off+dt;){
     unsigned stop=std::min(off+dt,(t/10000+1)*10000);
     r.fallback_ms[t/10000]+=stop-t;t=stop;
    }
    break;
   case Hold:r.hold_ms+=dt;break;
   case Other:r.other_ms+=dt;break;
   case Unobserved:break;
   }
   begin+=dt;
  }
 }
public:
 void observe(const Sample& s){
  if(s.at<previous.at)return; // boot-local history
  const auto end=std::min(s.at,previous.until);
  if(s.at<=previous.until&&previous.clock_lora_ms!=UINT64_MAX&&s.clock_lora_ms!=UINT64_MAX&&
     s.clock_lora_ms>=previous.clock_lora_ms){
   const auto fallback=std::min(s.at-previous.at,s.clock_lora_ms-previous.clock_lora_ms);
   if(previous.path==LoRa){
    credit(LoRa,previous.at,previous.at+fallback);
   }else{
    credit(previous.path,previous.at,end-fallback);
    credit(LoRa,end-fallback,end);
   }
  }else if(previous.path!=LoRa){
   credit(previous.path,previous.at,end);
  }else if(s.path==LoRa&&s.at<=previous.until&&previous.clock_lora_ms==UINT64_MAX&&s.clock_lora_ms==UINT64_MAX){
   credit(LoRa,previous.at,end);
  }
  previous_slot=resolve(s);previous=s;
  if(previous_slot<Parents)parents[previous_slot].last=s.at;
  auto& r=record(s.at);
  if(s.ble!=Missing&&(!s.ble_fit_id||s.ble_fit_id!=last_ble_id)){
   r.ble.observe(s.ble,s.at%Minute,s.role);last_ble_id=s.ble_fit_id;
  }
  if(s.lora!=Missing&&(!s.lora_fit_id||s.lora_fit_id!=last_lora_id)){
   r.lora.observe(s.lora,s.at%Minute,RxOnly);last_lora_id=s.lora_fit_id;
  }
 }
 uint32_t live(bool ble,uint64_t now)const{
  const auto life=ble?previous.ble_live_ms:previous.lora_live_ms;
  return now>=previous.at&&now-previous.at<life?(ble?previous.ble:previous.lora):Missing;
 }
 const Window& snapshot(uint64_t now,unsigned hours){
  if(hours!=6&&hours!=12&&hours!=24)hours=1;
  if(hours==cached_hours&&now>=cached_at&&now-cached_at<5000)return scratch;
  cached_hours=hours;cached_at=now;
  // Clear in place. Never return a chart or allocate an array on the UI stack.
  auto& w=scratch;for(auto& c:w.columns)c={};
  for(auto& row:w.rows)row={};
  std::fill_n(w.ribbon,Pixels,0);w.ble_peak=w.lora_peak=Missing;w.count=w.ble_ms=w.lora_ms=w.hold_ms=w.other_ms=w.unnamed_ms=0;
  w.total_ble={};w.total_lora={};std::fill_n(w.ribbon_ms,Pixels,0);
  uint32_t span=hours*60*Minute,width=span/Columns;
  // Whole-minute boundaries keep sample sums and counts exact at every scale.
  const uint64_t aligned=(now/Minute+1)*Minute;
  uint64_t edge=std::max<uint64_t>(span,aligned),pad=edge-aligned,start=edge-span;
  // The last credit ends with the last processed publication, never with render time.
  for(uint64_t m=(now>span?now-span:0)/Minute;m<=now/Minute;++m){
   const auto& r=records[m%1441];if(r.tag!=m)continue;
   uint64_t base=m*Minute+pad;uint32_t elapsed=std::min<uint64_t>(Minute,now-m*Minute);
   if(base<start||base>=edge)continue;
   auto& column=w.columns[(base-start)/width];
   column.ble.merge(r.ble);column.lora.merge(r.lora);
   w.total_ble.merge(r.ble);w.total_lora.merge(r.lora);
   if(!elapsed)continue;
   for(unsigned j=0;j<Parents;++j)if(r.parents[j]){
    auto& row=w.rows[j];row.parent=parents[j];row.ms+=r.parents[j];row.role=Role((r.parent_roles>>(2*j))&3);
   }
   for(unsigned k=0;k<3;++k)if(r.roles[k]){
    column.dwell[k]+=r.roles[k];column.latest[k]=uint32_t(base-start+r.latest[k]);
    w.ble_ms+=r.roles[k];
   }
   w.hold_ms+=r.hold_ms;w.other_ms+=r.other_ms;
   for(unsigned bit=0;bit<6;++bit)if(r.observed&(1u<<bit)){
    auto a=base+bit*10000,b=base+std::min<uint32_t>(elapsed,(bit+1)*10000);
    if(b<=a)continue;
    const auto cell=base+bit*10000;
    const auto length=std::min<uint64_t>(10000,base+elapsed-cell);
    const uint32_t dwell=r.fallback_ms[bit];w.lora_ms+=dwell;
    while(a<b){
     const unsigned x=(a-start)*Pixels/span;
     const auto next=std::min(b,start+((uint64_t(x+1)*span+Pixels-1)/Pixels));
     w.ribbon[x]=1;
     if(dwell)w.ribbon_ms[x]+=dwell*(next-cell)/length-dwell*(a-cell)/length;
     a=next;
    }
   }
  }
  for(unsigned x=0;x<Pixels;++x)if(w.ribbon_ms[x])
   w.ribbon[x]+=std::min<uint64_t>(5,(uint64_t(w.ribbon_ms[x])*Pixels*5+span/2)/span);
  w.ble_peak=w.total_ble.value;w.lora_peak=w.total_lora.value;
  w.unknown_ms=span-std::min(span,w.ble_ms+w.hold_ms+w.lora_ms+w.other_ms);
  w.unnamed_ms=w.ble_ms;
  // Small fixed list; avoid recursive sort frames on the display task.
  for(unsigned i=1;i<Parents;++i){
   Row value=w.rows[i];unsigned j=i;
   while(j&&(value.ms>w.rows[j-1].ms||(value.ms==w.rows[j-1].ms&&value.parent.id<w.rows[j-1].parent.id))){
    w.rows[j]=w.rows[j-1];--j;
   }
   w.rows[j]=value;
  }
  for(const auto& row:w.rows)if(row.ms){++w.count;w.unnamed_ms-=std::min(w.unnamed_ms,row.ms);}
  return w;
 }
};
static_assert(sizeof(TimingHistory)<=184*1024,"Timing history must fit its dedicated PSRAM budget");
}
