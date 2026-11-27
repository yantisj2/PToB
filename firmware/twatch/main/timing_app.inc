// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
using History=TimingHistory;
constexpr uint16_t TimingInk[]={rgb(118,206,235),rgb(135,224,147),rgb(210,161,250),Muted};
constexpr const char* TimingRoles[]={"GM","RC1","RC2","RX only"};
void timing_right(Canvas& c,int x,int y,const char* text,int size,uint16_t color){
 c.text(x-text_width(text,size),y,text,size,color);
}
void timing_metric(char* b,unsigned size,uint64_t ns){
 if(ns==History::Missing)std::snprintf(b,size,"--");
 else if(ns<1000)std::snprintf(b,size,"%u ns",unsigned(ns));
 else if(ns<1000000)std::snprintf(b,size,"%.1f us",double(ns)/1000);
 else if(ns<1000000000)std::snprintf(b,size,"%.1f ms",double(ns)/1000000);
 else std::snprintf(b,size,"%.1f s",double(ns)/1000000000);
}
void timing_plot(Canvas& c,const History::Window& w,bool ble,History::Metric mode,uint32_t live,const char* empty_label){
 const int y=ble?130:265,top=ble?189:301,height=ble?36:32,bottom=top+height;
 const auto& total=ble?w.total_ble:w.total_lora;
 const uint32_t headline=mode==History::Metric::Current?live:total.metric(mode);
 uint32_t largest=0;
 for(const auto& col:w.columns){
  auto value=(ble?col.ble:col.lora).metric(mode);
  if(value!=History::Missing)largest=std::max(largest,value);
 }
const auto color=ble?TimingInk[0]:Amber;
 c.text(42,y,ble?"BLE fit RMS":"LoRa fit RMS",26,color);
 char b[32];timing_metric(b,sizeof b,headline);timing_right(c,368,y,b,26,Ink);
 timing_right(c,358-text_width(b,26),y+8,mode==History::Metric::Peak?"Peak":mode==History::Metric::Current?"Current":"Mean",14,Muted);
 if(ble){int x=42;for(unsigned i=0;i<4;++i){c.rect(x,170,8,8,TimingInk[i]);x=c.text(x+13,161,TimingRoles[i],20,Ink)+17;}}
 c.rect(42,top,274,1,Rule);c.rect(42,bottom,274,1,Rule);
 for(int x=42;x<316;x+=7)c.rect(x,top+height/2,2,1,Dim);
 if(!total.count){centered(c,179,top+height/2-10,empty_label,20,Muted);return;}
 uint64_t scale=100;while(scale<largest)scale*=2;
 timing_metric(b,sizeof b,scale);c.text(322,top-9,b,14,Muted);c.text(322,bottom-11,"0",14,Muted);
 for(unsigned i=0;i<History::Columns;++i){
  const auto& col=w.columns[i];const auto& p=ble?col.ble:col.lora;const auto value=p.metric(mode);if(value==History::Missing)continue;
  int x=42+i*274/History::Columns+1,h=std::max(2,int(uint64_t(height)*value/scale));
  const auto body=ble?TimingInk[col.primary()]:color,cap=ble?TimingInk[mode==History::Metric::Mean?col.primary():mode==History::Metric::Current?p.last_role:p.role]:color;
  c.rect(x,bottom-h,6,h,tone(Black,body,ble?.78:.46));c.rect(x,bottom-h,6,2,cap);
 }
}
void timing_duration(Canvas& c,int x,int y,uint32_t ms,bool observed,uint16_t color,int size=20){
 char b[32];duration(b,sizeof b,ms/1000);timing_right(c,x,y,observed?b:"--",size,color);
}
void timing_row(Canvas& c,const History::Row& row,int y){
 char id[24];std::snprintf(id,sizeof id,"%08x",unsigned(row.parent.id));
 const char* alias=row.parent.name;
 c.text(48,y,alias&&*alias&&text_width(alias,20)<=114?alias:id,20,Ink);
 c.text(176,y,TimingRoles[row.role],20,TimingInk[row.role]);timing_duration(c,362,y,row.ms,true,Ink);
}
void timing_app(Canvas& c,const Model& m,const View& v,uint64_t now){
 const bool detail=v.screen==Screen::Sources;
 c.text(52,31,"<",36,Amber);c.text(89,31,detail?"Source time":"Timing history",36,Ink);c.rect(42,81,326,1,Rule);
 char b[32];int x=42;for(unsigned h:{1,6,12,24}){
  if(h==v.timing_hours){c.rect(x,89,80,37,Dim);c.rect(x+20,124,40,2,Ink);}
  std::snprintf(b,sizeof b,"%uh",h);centered(c,x+40,94,b,20,h==v.timing_hours?Ink:Muted);x+=82;
 }
 if(!m.timing_history){centered(c,205,235,"History unavailable",26,Muted);return;}
 const auto& w=m.timing_history->snapshot(now/1000,v.timing_hours);
 uint32_t span=v.timing_hours*3600000u;bool seen=w.unknown_ms<span;
 if(!detail){
  timing_plot(c,w,true,v.timing_metric,m.timing_history->live(true,now/1000),m.timing_start.ble_started?"No fresh fits":"Await PLL + RMS <200 ns");
  for(unsigned i=0;i<History::Pixels;++i)if(w.ribbon[i]){
   c.rect(42+i,230,1,5,Dim);
   const int height=w.ribbon[i]-1;
   if(height)c.rect(42+i,235-height,1,height,Amber);
  }
  c.rect(42,247,9,5,Amber);c.text(58,237,"LoRa fallback",20,Muted);timing_duration(c,368,237,w.lora_ms,seen,Amber);
  const char* lora_empty=m.timing_start.lora_stage==History::Startup::WaitMeta?"Waiting for full META":
   m.timing_start.lora_stage==History::Startup::Warming?"LoRa warming up (5 min)":"No fresh fits";
  timing_plot(c,w,false,v.timing_metric,m.timing_history->live(false,now/1000),lora_empty);std::snprintf(b,sizeof b,"-%uh",v.timing_hours);c.text(42,336,b,14,Muted);
  std::snprintf(b,sizeof b,"-%uh",v.timing_hours/2);centered(c,179,336,v.timing_hours==1?"-30m":b,14,Muted);timing_right(c,316,336,"Now",14,Muted);
  c.rect(42,363,326,1,Rule);c.text(42,367,"Top BLE sources",26,Ink);c.chevron(354,377);
  for(unsigned i=0;i<std::min<unsigned>(3,w.count);++i)timing_row(c,w.rows[i],399+i*25);
  if(!w.count)centered(c,205,413,w.ble_ms?"BLE parent unknown":"No BLE source time",20,Muted);
  return;
 }
 const unsigned n=w.count+(w.unnamed_ms!=0),pages=std::max(1u,(n+3)/4),page=v.timing_page%pages;
 c.text(42,141,"On BLE",26,TimingInk[0]);timing_duration(c,368,141,w.ble_ms,seen,Ink,26);c.rect(42,178,326,1,Rule);
 for(unsigned i=page*4;i<std::min(n,page*4+4);++i){
  int y=185+int(i%4)*37;uint32_t ms=w.unnamed_ms;auto color=Muted;
  if(i<w.count){const auto& r=w.rows[i];ms=r.ms;color=TimingInk[r.role];timing_row(c,r,y);}
  else{c.text(48,y,"Other BLE",20,Muted);timing_duration(c,362,y,ms,true,Ink);}
  c.rect(42,y+25,326,2,Dim);c.rect(42,y+25,std::max(1,int(326ULL*ms/span)),2,color);
 }
 if(!n)centered(c,205,240,m.timing_start.ble_started?"No BLE source time":"Await PLL + RMS <200 ns",20,Muted);
 if(pages>1){std::snprintf(b,sizeof b,"More sources  %u/%u  >",page+1,pages);centered(c,205,329,b,20,Ink);}
 c.rect(42,360,326,1,Rule);int y=370;
 c.text(51,y,"LoRa fallback",20,Muted);timing_duration(c,359,y,w.lora_ms,seen,Amber);
 c.text(51,y+28,"Hold / wait",20,Muted);timing_duration(c,359,y+28,w.hold_ms,seen,Ink);
 c.text(51,y+56,"Unobserved",20,Muted);timing_duration(c,359,y+56,w.unknown_ms,true,Ink);
 if(w.other_ms){c.text(58,y+82,"Other clock",20,Muted);timing_duration(c,352,y+82,w.other_ms,true,Ink);}
}
