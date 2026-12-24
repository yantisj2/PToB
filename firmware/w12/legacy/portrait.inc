// SPDX-License-Identifier: MIT
// Copyright (c) 2026 Jonathan Yantis.
// Direct portrait drawing into the native SSD1315 page buffer. Logical x is
// the glass color axis: columns 0..15 green, columns 16..63 blue.
namespace portrait {
uint8_t last_mask=0;
uint8_t lamp_top=8;

void dot(int x,int y,bool on=true){
 if(unsigned(x)>=64||unsigned(y)>=128)return;
 auto& b=fb[(x/8)*128+127-y];
 const auto bit=uint8_t(1u<<(x%8));
 if(on)b|=bit;else b&=uint8_t(~bit);
}
void rect(int x,int y,int w,int h,bool on=true){
 for(int j=0;j<h;++j)for(int i=0;i<w;++i)dot(x+i,y+j,on);
}
// N30's 3x5 alphabet, stored as five three-bit rows per glyph.
constexpr char small_chars[]="ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 ->:/.+sz";
constexpr uint16_t small_font[]={
 0x2bed,0x6bae,0x3923,0x6b6e,0x79a7,0x79a4,0x396b,0x5bed,
 0x7497,0x126a,0x5bad,0x4927,0x5fed,0x5ffd,0x2b6a,0x6ba4,
 0x2b7b,0x6bad,0x388e,0x7492,0x5b6f,0x5b6a,0x5bfd,0x5aad,
 0x5a92,0x72a7,0x7b6f,0x2c97,0x62a7,0x628e,0x5bc9,0x798e,
 0x39ef,0x7292,0x7bef,0x7bce,0x0,0x1c0,0x4454,0x410,
 0x12a4,0x2,0x5d0,0x78e,0xe57};
constexpr int8_t sine60[]={0,10,21,31,41,50,59,67,74,81,87,91,95,98,99,100,99,98,95,91,87,81,74,67,59,50,41,31,21,10,0,-10,-21,-31,-41,-50,-59,-67,-74,-81,-87,-91,-95,-98,-99,-100,-99,-98,-95,-91,-87,-81,-74,-67,-59,-50,-41,-31,-21,-10};
void label(int x,int y,const char* s,bool small=false,bool inverse=false){
 const int step=small?4:6;
 for(;*s&&x+step-2<64;++s,x+=step){
  if(small){
   char c=*s;
   if(c>='a'&&c<='z'&&c!='s'&&c!='z')c=char(c-'a'+'A');
   const auto* pos=std::strchr(small_chars,c);
   const uint16_t bits=pos?small_font[pos-small_chars]:0;
   for(int r=0;r<5;++r)for(int k=0;k<3;++k)
    if(bits&(1u<<(14-r*3-k)))dot(x+k,y+r,!inverse);
  }else{
   const auto* g=glyph(*s);
   for(int k=0;k<5;++k)for(int r=0;r<7;++r)if(g[k]&(1<<r))dot(x+k,y+r,!inverse);
  }
 }
}
void center(int y,const char* str,bool small=false){
 const auto len=std::strlen(str);
 if(len>7)small=true;
 char clipped[12];
 if(len>11){std::snprintf(clipped,sizeof clipped,"%.10s.",str);str=clipped;}
 const int width=int(std::strlen(str))*(small?4:6)-1;
 label(19+(43-width)/2,y,str,small);
}
void bezel(int top,int bottom){
 rect(21,top,39,1);rect(21,bottom,39,1);
 rect(19,top+2,1,bottom-top-3);rect(61,top+2,1,bottom-top-3);
 for(int x:{20,60})for(int y:{top+1,bottom-1})dot(x,y);
}
void lamps(uint8_t mask){
 constexpr int ys[]={0,6,15,21};
 for(int i=0;i<8;++i){
  int x=2+6*(i%2),y=lamp_top+ys[i/2];
  rect(x,y,3,3,mask&(1u<<i));dot(x+1,y+1);
 }
 last_mask=mask;
}
// The lamp columns occupy controller pages 0 and 1. Logical Y maps to
// column 127-Y. Cache only acknowledged bytes; a transfer failure requires
// the normal full-frame recovery before further partial writes.
template<class Send> bool flush_lamps(uint8_t mask,uint8_t* shadow,bool& valid,Send send){
 if(!valid||mask==last_mask)return true;
 lamps(mask);
 const unsigned first=127-(lamp_top+23);
 for(unsigned page=0;page<2;++page){
  const auto offset=page*128+first;
  if(!std::memcmp(fb+offset,shadow+offset,24))continue;
  if(!send(page,first,fb+offset,24)){valid=false;return false;}
  std::memcpy(shadow+offset,fb+offset,24);
 }
 return true;
}
void rail(const DisplayState& s){
 rect(15,5,1,118);lamps(s.packet_mask);
 label(3,61,"RC",true);
 // Degree glyph next to C.
 dot(4,95);dot(3,96);dot(5,96);dot(4,97);label(7,95,"C",true);
 for(int i=0;i<2;++i){
  const int value=i?s.temperature_c:s.clients;
  char n[6]="--";
  if(i?value!=INT8_MIN:value>=0)std::snprintf(n,sizeof n,"%d",value);
  int len=int(std::strlen(n));bool tiny=len>2;
  label((15-len*(tiny?4:6))/2,i?105:71,n,tiny);
 }
 for(unsigned i=0;i<4;++i){
  int h=2+2*i,x=1+3*i;
  if(i<s.signal_bars)rect(x,124-h,2,h);else dot(x,123);
 }
}
void clock_digits(int y,uint32_t seconds,bool valid){
 char time[9]="--:--:--";
 if(valid)format_clock(time,sizeof time,seconds);
 int x=20;
 for(char c:time){
  if(!c)break;
  if(c==':'){dot(x,y+4);dot(x,y+9);x+=3;continue;}
  static constexpr uint8_t masks[]={63,6,91,79,102,109,125,7,127,111};
  unsigned m=c=='-'?64:masks[c-'0'];
  if(m&1)rect(x+1,y,3,1);
  if(m&2)rect(x+4,y+1,1,5);
  if(m&4)rect(x+4,y+7,1,5);
  if(m&8)rect(x+1,y+12,3,1);
  if(m&16)rect(x,y+7,1,5);
  if(m&32)rect(x,y+1,1,5);
  if(m&64)rect(x+1,y+6,3,1);
  x+=6;
 }
}
int arm(int phase,int r){
 const int n=r*sine60[phase%60];return (n+(n<0?-50:50))/100;
}
const char* cadence(const DisplayState& s){
#ifdef R2_LORA_DUAL_PROFILE
 if(s.timing_source==DisplayState::Lora)return s.lora_hf?"1Hz":s.lora_sr?"5s":s.lora_mr?"15s":"30s";
#else
 (void)s;
#endif
 return nullptr;
}
void dial(uint32_t sec,uint8_t hz,int cy,const char* period=nullptr){
 // Existing native primitives draw directly in rotated native coordinates.
 const int native_x=127-cy;
 auto spoke=[native_x](int phase,int in,int out){
  line(native_x+arm(phase+15,in),40+arm(phase,in),native_x+arm(phase+15,out),40+arm(phase,out));
 };
 circle(native_x,40,18);
 for(int i=0;i<60;++i)spoke(i,17,i%5?17:i%15?15:14);
 spoke((sec%43200+360)/720,0,8);spoke((sec%3600+30)/60,0,13);spoke(sec%60,0,15);
 rect(39,cy-1,3,3);
 if(period){rect(29,cy+7,23,7,false);center(cy+8,period,true);}
 else if(hz){char n[8];std::snprintf(n,sizeof n,"%uHz",hz);rect(29,cy+7,23,7,false);center(cy+8,n,true);}
}
void quality(char (&out)[12],uint32_t ns){
 if(ns==UINT32_MAX)std::strcpy(out,"--");
 else if(ns<1000)std::snprintf(out,sizeof out,"%u ns",unsigned(ns));
 else if(ns<1000000)std::snprintf(out,sizeof out,"%u.%u us",unsigned(ns/1000),unsigned(ns/100%10));
 else std::snprintf(out,sizeof out,"%u ms",unsigned(ns/1000000));
}
const char* source(const DisplayState& s){
 if(!s.valid)return "--";
 if(!std::strcmp(s.role,"HOLD"))return "HOLD";
#ifdef R2_LORA_DUAL_PROFILE
 if(s.lora_early&&s.precision_lora)return "ACQ";
#endif
 if(s.timing_source==DisplayState::Lora&&s.lora_time_valid)return "LORA";
 if(s.timing_source==DisplayState::Rc9)return "RC9";
 if(s.timing_source==DisplayState::Ble&&s.ble_model_live)return s.r2_connection;
 return "--";
}
uint32_t local_day_second(const DisplayState& s){
 return uint32_t((shown_clock(s)%86400+86400)%86400);
}
// Shorten the registry token before fitting it into a portrait text field.
void alias_text(char* out,size_t width,const char* name){
 const size_t len=std::strcspn(name," ");
 if(len==5&&!std::strncmp(name,"TC-0",4)&&name[4]>='0'&&name[4]<='9'){
  std::snprintf(out,width,"TC-%c",name[4]);return;
 }
 std::snprintf(out,width,"%.*s",int(std::min(len,width-1)),name);
}
void mast(const DisplayState& s,const char* src,int top){
 char n[12];
 const bool parent=s.valid&&std::strcmp(src,"HOLD")&&std::strcmp(src,"--")&&std::strcmp(s.followed_clock,"NONE");
 if(parent){
  char own[6],peer[6];
  alias_text(own,sizeof own,s.unit_label);alias_text(peer,sizeof peer,s.followed_clock);
  std::snprintf(n,sizeof n,"%s>%s",own,peer);
 }else alias_text(n,sizeof n,s.unit_label);
 bezel(top,top+11);center(top+4,n,true);
}
void source_strip(const DisplayState& s,const char* src,int top){
 label(20,top+3,shown_zone(s),true);
 rect(43,top,19,10);label(43+(20-int(std::strlen(src))*4)/2,top+3,src,true,true);
}
void elapsed_lock(char (&n)[12],uint64_t seconds){
 // Preserve accumulating minutes and give very long intervals a lower bound.
 if(seconds>=60000000){std::strcpy(n,"999999m+");return;}
 const unsigned elapsed=unsigned(seconds);
 std::snprintf(n,sizeof n,"%02u:%02u",elapsed/60,elapsed%60);
}
void clock(const DisplayState& s){
 char n[24];
 const char* src=source(s);
 const bool hold=!std::strcmp(src,"HOLD");
 const bool ble=s.ble_model_live&&s.timing_source==DisplayState::Ble&&!hold&&s.valid;
#ifdef R2_LORA_DUAL_PROFILE
 const bool early=s.lora_early&&s.precision_lora;
#else
 constexpr bool early=false;
#endif
 const bool lor=s.timing_source==DisplayState::Lora&&(s.lora_time_valid||early)&&s.valid;
 const bool lock=ble&&s.r2_relative_lock&&s.ble_model_rms!=UINT32_MAX;
 mast(s,src,2);
 source_strip(s,hold&&!lor?"--":src,17);
 const uint32_t sec=local_day_second(s);
 clock_digits(30,sec,s.valid);
 if(ble||lor)dial(sec,ble?s.cadence_hz:0,65,cadence(s));
 else{
  center(57,hold?(s.portrait_show_hold?"HOLD":"WAIT"):ble?"SYNCING":s.valid&&!std::strcmp(src,"--")?"WAIT":s.role);
  if(hold&&s.portrait_show_hold&&s.portrait_hold_s!=UINT32_MAX)std::snprintf(n,sizeof n,"AGE %us",unsigned(s.portrait_hold_s));
  else std::snprintf(n,sizeof n,"%s",s.valid?"REL CLOCK":"SOURCE WAIT");
  center(72,n,true);
 }
 bezel(88,125);center(92,early?"PRED RMS":lor?"LINK RMS":"SYNC RMS",true);
 char metric[12];quality(metric,early?s.rms_ns:lor?s.lora_link_rms_ns:ble?s.ble_model_rms:UINT32_MAX);
 if(ble){
  // Same outlined shackle and body as the N30 sync RMS panel.
  if(lock){
   rect(23,99,4,5);rect(24,100,2,3,false);
   rect(22,103,6,7);rect(23,104,4,5,false);
  }
  const int len=int(std::strlen(metric));const bool small=len>5;
  label(29+(33-(len*(small?4:6)-1))/2,small?102:101,metric,small);
 }else center(101,metric);
 rect(22,112,37,1);
 char duration[12]="--:--";if(ble&&s.r2_lock_seconds)elapsed_lock(duration,s.r2_lock_seconds);
 center(116,duration,std::strlen(duration)>6);
}
void saver(const DisplayState& s,unsigned pos){
 const int top=4+18*pos;
 const char* src=source(s);
 source_strip(s,src,top);
 bezel(top+12,top+53);
 dial(local_day_second(s),s.timing_source==DisplayState::Ble?s.cadence_hz:0,top+33,cadence(s));
 mast(s,src,top+55);
 lamps(s.packet_mask);
}
void precision(const DisplayState& s){
 center(7,"PRECISION",true);
 for(unsigned i=0;i<2;++i){
  int y=i?66:22;bool live=i?s.lora_time_valid:s.ble_model_live;
  label(20,y,i?"LORA":"BLE");label(50,y+2,i?"FIT":"RMS",true);
  char time[9]="--:--:--",metric[12];
  if(live)format_clock(time,sizeof time,i?s.lora_utc_us/1000000:s.ble_model_utc);
  label(20,y+12,time,true);
  quality(metric,live?(i?s.lora_link_rms_ns:s.ble_model_rms):UINT32_MAX);
  label(20,y+22,metric,std::strlen(metric)>7);
 }
 center(108,"UTC SOURCE",true);center(118,source(s));
}
void lora(const DisplayState& s){
#ifdef R2_LORA_DUAL_PROFILE
 center(7,s.lora_hf?"HF 1Hz":s.lora_sr?"SR 5s":s.lora_mr?"MR 15s":"LR 30s");
#else
 center(7,"LORA RX");
#endif
 char emitter[6],n[20];alias_text(emitter,sizeof emitter,s.lora_emitter);std::snprintf(n,sizeof n,"%s / UTC",emitter);center(21,n,true);
 clock_digits(32,uint32_t(s.lora_utc_us/1000000),s.lora_time_valid);
 using Phase=w12::LoRaUiPhase;
 const char* phase=w12::lora_ui_label(s.lora_ui_phase);
 switch(s.lora_ui_phase){
 case Phase::Training:phase="TRAIN";break;
 case Phase::Withdrawn:phase="NO TX TIME";break;
 case Phase::Blocked:phase="BLE FAULT";break;
 case Phase::FitWait:phase="WAIT FIT";break;
 default:break;
 }
 if(s.lora_time_valid)phase="RX LIVE";
 center(54,phase);
 const unsigned values[]={s.lora_link_samples,s.lora_fit_span_ms,s.lora_pair_age_ms};
 const char* names[]={"PAIRS","SPAN","AGE"};
 for(int i=0;i<3;++i){
  label(20,75+12*i,names[i],true);
  if(values[i]==UINT32_MAX||(!s.lora_time_valid&&s.lora_ui_phase!=Phase::Training&&s.lora_ui_phase!=Phase::FitWait))std::strcpy(n,"--");
  else if(i)std::snprintf(n,sizeof n,"%us",std::min(9999u,values[i]/1000));
  else std::snprintf(n,sizeof n,"%u",values[i]);
  label(62-int(std::strlen(n))*4,75+12*i,n,true);
 }
 center(119,"UTC UNQUAL",true);
}
void menu(const DisplayState& s){
 center(7,"MENU");
 const char* rows[]={s.r2_relay_only?"UPSTR AUTO":"RELAY ONLY","POWER OFF",s.ble_rx_enabled?"BLE RX OFF":"BLE RX ON",s.lora_requested?"LORA OFF":"LORA ON","EXIT"};
 int y=26;
 for(unsigned i=0;i<5;++i){
  if(i==3&&!s.lora_supported)continue;
  bool sel=i==s.menu_item;
  if(sel)rect(19,y,43,11);
  label(21,y+3,rows[i],true,sel);
  if(sel&&s.menu_progress)rect(20,y+9,41*s.menu_progress/100,1,false);
  y+=15;
 }
 center(102,*s.menu_feedback?s.menu_feedback:s.menu_item==1?"HOLD TO OFF":"",true);
 center(114,"TAP NEXT",true);center(122,"HOLD SELECT",true);
}
void render(const DisplayState& s){
 // Keep the previously drawn face through a valid held-clock interval.
 // The last parent and RMS remain in place while the dial shows its status.
 static int last_face=-2;
 const bool face=s.saver_position>=0||(s.page==display_pages::Front&&s.menu_item==255);
 if(face&&s.portrait_hold&&last_face==s.saver_position){
  lamps(s.packet_mask);
  const bool saving=s.saver_position>=0;
  const int top=saving?4+18*s.saver_position:0;
  if(!saving){
   rect(19,30,44,13,false);
   clock_digits(30,local_day_second(s),s.valid);
   if(!std::strcmp(s.role,"FOLLOW")&&!s.r2_relative_lock)rect(22,99,6,11,false);
  }
  const int strip=saving?top:17;
  rect(19,strip,24,10,false);label(20,strip+3,shown_zone(s),true);
  if(s.portrait_show_hold){
   const int cy=saving?top+33:65;
   rect(saving?21:19,cy-18,saving?39:44,37,false);
   center(cy-7,"HOLD");
   char age[16];std::snprintf(age,sizeof age,"AGE %us",unsigned(s.portrait_hold_s));
   center(cy+7,age,true);
  }
  return;
 }
 std::memset(fb,0,sizeof(fb));
 last_face=face&&s.valid?s.saver_position:-2;
 if(s.saver_position>=0){
  const unsigned pos=unsigned(s.saver_position)%4;
  lamp_top=4+32*pos;
  saver(s,pos);return;
 }
 lamp_top=8;
 rail(s);
 if(s.menu_item!=255)menu(s);
 else if(s.page==display_pages::Precision)precision(s);
 else if(s.page==display_pages::LoraRx)lora(s);
 else if(s.page==display_pages::Gps){
  center(7,"GNSS PPS");center(23,s.gps_compare?(s.gps_compare_fresh?"PPS SHADOW":"WAIT PPS"):s.gps_valid?"SHADOW":"WAIT FIX",true);
  char n[12];const bool populated=s.gps_compare_samples!=0;
  const uint32_t mean=uint32_t(std::abs(int64_t(s.gps_compare_mean_ns)));
  center(39,s.gps_compare?"MEAN":"PPS AGE",true);
  if(s.gps_compare){
   quality(n,populated?mean:UINT32_MAX);
   char signed_mean[16];std::snprintf(signed_mean,sizeof signed_mean,"%s%s",populated&&s.gps_compare_mean_ns<0?"-":"",n);center(48,signed_mean);
  }else{
   if(s.gps_pps_age_ms==UINT32_MAX)std::strcpy(n,"--");else std::snprintf(n,sizeof n,"%us",unsigned(s.gps_pps_age_ms/1000));
   center(48,n);
  }
  center(64,s.gps_compare?"RMS":"RAW RMS",true);quality(n,s.gps_compare?(populated?s.gps_compare_rms_ns:UINT32_MAX):s.gps_raw_rms_ns);center(73,n);
  center(89,s.gps_compare?"MAX":"MAP RMS",true);quality(n,s.gps_compare?(populated?s.gps_compare_max_ns:UINT32_MAX):s.gps_mapped_rms_ns);center(98,n);
  if(s.gps_compare){std::snprintf(n,sizeof n,"N%u",unsigned(s.gps_compare_samples));center(117,n,true);}else center(117,"UTC UNQUAL",true);
 }else clock(s);
}
} // namespace portrait
