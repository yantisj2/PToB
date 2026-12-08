// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Exercise the production dispatch with observable radio and power operations.
#include "portrait_menu.hpp"
#include "portrait_radio.hpp"
#include "portrait_saver.hpp"
#include "display_pages.hpp"
#include "power_off.hpp"
#include <cassert>
#include <cstring>

w12::PortraitMenu menu;
w12::PortraitSaver saver;
w12::PowerOff power_off;
v12::UpdateGate update_gate;
uint64_t now=1000000,last_ui=1;
uint8_t page=display_pages::Front;
bool gps_ready=false,shown_ble=true,shown_relay=false,ble_parked=false,accept=true;
unsigned stops=0,starts=0,shutdowns=0,captures=0,blanks=0;
namespace v12 {
bool r2_set_relay_only(bool on){if(accept)shown_relay=on;return accept;}
bool r2_client_start(uint64_t at){assert(at==now);++starts;return accept;}
void r2_stop(){++stops;}
void capture_stop(){++captures;}
}
void stop_all(){++shutdowns;}
void display_blank(){++blanks;}
#ifdef PTOB_W12_LORA_RX
constexpr bool portrait_lora=true;
bool shown_lora=true;
namespace w12 {enum class LoRaMode {KeepOn,KeepOff};}
bool w12_lora_mode(w12::LoRaMode mode){if(accept)shown_lora=mode==w12::LoRaMode::KeepOn;return accept;}
#else
constexpr bool portrait_lora=false;
#endif
#include "actual_portrait_dispatch.inc"

void sample(bool pressed,uint64_t elapsed){now+=elapsed;portrait_button(pressed,now);}
void release(){sample(false,1);sample(false,40000);}
void press(){sample(true,1);sample(true,40000);}
void tap(){press();release();}
void hold(){press();sample(true,1960000);release();}
void test_controls(){
 using Menu=w12::PortraitMenu;
 menu.reset(true);sample(true,3000000);release();
 assert(menu.item==Menu::Closed&&page==display_pages::Front);
 press();sample(false,1959999);sample(false,40000);
 assert(menu.item==Menu::Closed&&page==display_pages::Precision);
 gps_ready=true;
 if(portrait_lora){tap();assert(page==display_pages::LoraRx);}
 tap();assert(page==display_pages::Gps);tap();assert(page==display_pages::Front);
 gps_ready=false;tap();if(portrait_lora)tap();tap();assert(page==display_pages::Front);
 hold();assert(menu.item==Menu::Parent&&!shown_relay);
 hold();assert(shown_relay&&!std::strcmp(menu.feedback,"REQUESTED"));
 accept=false;hold();assert(shown_relay&&!std::strcmp(menu.feedback,"REFUSED"));accept=true;
 tap();assert(menu.item==Menu::Power);tap();assert(menu.item==Menu::Ble);
 hold();assert(ble_parked&&stops==1);shown_ble=false;
 accept=false;hold();assert(ble_parked&&starts==1&&!std::strcmp(menu.feedback,"REFUSED"));
 accept=true;hold();assert(!ble_parked&&starts==2);
 tap();
#ifdef PTOB_W12_LORA_RX
 assert(menu.item==Menu::LoRa);hold();assert(!shown_lora);tap();
#endif
 assert(menu.item==Menu::Exit);tap();assert(menu.item==Menu::Parent);
 sample(false,4999999);assert(menu.item==Menu::Parent);
 press();sample(true,1000000);assert(menu.progress==50);
 menu.cancel();sample(true,1000000);release();assert(menu.item==Menu::Closed&&shown_relay);
 hold();sample(false,5000000);assert(menu.item==Menu::Closed);
 hold();tap();assert(menu.item==Menu::Power);
 press();sample(true,1960000);sample(true,3000000);
 assert(power_off.requested()&&shutdowns==1&&blanks==1&&captures==1);
 release();assert(menu.item==Menu::Closed&&page==display_pages::Front);
 assert(!power_off.ready(v12::UpdateStage::Draining,false,now));
 assert(!power_off.ready(v12::UpdateStage::Ready,true,now));
 assert(!power_off.ready(v12::UpdateStage::Ready,false,now));
 assert(power_off.ready(v12::UpdateStage::Ready,false,now+40000));
}
void test_radio(){
 w12::PacketLamps lamps;
 for(unsigned i=0;i<8;++i){
  const uint64_t at=1000000+i*200000;
  lamps.mark(static_cast<w12::PacketLamp>(i),at);
  assert(lamps.mask(at)==(1u<<i)&&lamps.mask(at+29999)==(1u<<i));
  assert(!lamps.mask(at+30000));
 }
 // Poll the real pulse model at the display cadence with different start phases.
 // Each packet through 16 Hz must produce a distinct visible rise and fall.
 constexpr unsigned intervals[]={500000,125000,62500};
 for(const unsigned interval:intervals){
  for(unsigned phase=0;phase<20000;phase+=500){
   w12::PacketLamps stream;
   unsigned events=0,rises=0,falls=0;
   bool on=false;
   for(uint64_t sample=1000000+phase;sample<1000000+16*interval+55000;sample+=20000){
    while(events<16&&1000000+events*interval<=sample){
     stream.mark(w12::PacketLamp::OriginalRx,1000000+events*interval);
     ++events;
    }
    const auto mask=stream.mask(sample);
    assert(mask<=1);
    if(mask&&!on)++rises;
    if(!mask&&on)++falls;
    on=mask!=0;
   }
   assert(rises==16&&falls==16);
  }
 }
 w12::PacketLamps burst;
 for(unsigned us=0;us<=55000;us+=1000){
  burst.mark(w12::PacketLamp::GrantTx,1000000+us);
  assert(bool(burst.mask(1000000+us))==(us<30000||us==55000));
 }
 assert(!burst.mask(1085000)); // Silence cannot play back a queued burst.
 w12::ParentSignal signal;
 for(int i=0;i<4;++i){
  signal.observe(12,i+1,-95+i*15,1000000,1000001);
  assert(signal.bars(12,i+1,1000001)==i+1);
 }
 signal.observe(12,4,-90,1000100,1000101);
 assert(signal.dbm==-60&&signal.bars(12,4,1000101)==3);
 signal.observe(12,4,127,1000200,1000200);signal.observe(12,4,-100,1000100,1000100);
 signal.observe(14,5,-110,1000000,1050000);
 assert(signal.dbm==-60&&!signal.bars(14,4,1000101)&&!signal.bars(12,5,1000101));
 assert(!signal.bars(12,4,1000099)&&signal.bars(12,4,3000099)==3&&!signal.bars(12,4,3000100));
 signal.observe(13,5,-95,3000200,3000200);assert(signal.bars(13,5,3000200)==1);
}
void test_saver(){
 using Saver=w12::PortraitSaver;
 Saver::Source source{Saver::Ble,1,2,3,4,5,6};
 const auto arm=[&]{
  assert(saver.frame(now,source)==-1);
  now+=299999999;assert(saver.frame(now,source)==-1);
  ++now;assert(saver.frame(now,source)==0);
 };
 arm();
 for(unsigned step=1;step<=4;++step){
  now+=29999999;assert(saver.frame(now,source)==int((step-1)%4));
  ++now;assert(saver.frame(now,source)==int(step%4));
 }
 page=display_pages::Precision;
 press();sample(true,2500000);release();
 assert(!saver.active()&&menu.item==w12::PortraitMenu::Closed&&page==display_pages::Precision);
 arm();++source.parent_boot;assert(saver.frame(now,source)==-1);
 arm();source.clock=Saver::LoRa;assert(saver.frame(now,source)==-1);
 arm();assert(saver.frame(now,{})==-1&&saver.clock()==Saver::None);
 arm();assert(saver.frame(1000,source)==-1);
 saver.reset();page=display_pages::Front;
}
int main(){test_saver();test_controls();test_radio();}
