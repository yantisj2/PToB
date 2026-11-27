// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "fault_watchdog.hpp"
#include "radio_watchdog.hpp"
#include "console_protocol.hpp"
#include "g1_hci_trace.hpp"
#include "esp_attr.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <cstdio>
#include <cstring>
#include <type_traits>

namespace {
using namespace watch;
constexpr unsigned RingSlots=8, QueueSlots=16;
constexpr uint32_t ResetMagic=0x54574632; // TWF2
struct RestartCapsule {
 uint32_t magic,crc;
 uint8_t factory[6];
 uint8_t packet[sizeof(RadioFaultRecord)];
};
static_assert(std::is_trivially_copyable_v<RadioFaultRecord>);
alignas(RestartCapsule) RTC_NOINIT_ATTR uint8_t retained_restart[sizeof(RestartCapsule)];

portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
v12::FaultWatchdogStatus view;
RadioJournalStatus journal;
RadioFaultRecord committed[RingSlots],first_fault[2],last_restart,boot_replay,ble_sample;
RadioFaultRecord queue[QueueSlots];
unsigned head=0,count=0;
uint64_t boot_id=0,ble_fault_since=0;
uint8_t factory[6]{},boot_reset_reason=0;
bool ready=false,paused=false,busy=false,loaded=false,ble_enabled=true,reset_claimed=false;
uint32_t sequence=0,main_mask=0,previous_stall=0;
TaskHandle_t worker_task=nullptr;
StaticTask_t writer_storage,supervisor_storage;
StackType_t writer_stack[3072],supervisor_stack[2560];

uint64_t now(){return uint64_t(esp_timer_get_time());}
bool due(uint64_t at,uint64_t since,uint64_t delay){return at>=since&&at-since>=delay;}
void inc(uint32_t& n){if(n!=UINT32_MAX)++n;}
bool shows_latest(const RadioFaultRecord& r){return r.event!=FaultCleared&&r.event!=UnexpectedBoot;}
bool unexpected_reset(esp_reset_reason_t reason){
 return reason==ESP_RST_PANIC||reason==ESP_RST_INT_WDT||reason==ESP_RST_TASK_WDT||
        reason==ESP_RST_WDT||reason==ESP_RST_BROWNOUT||reason==ESP_RST_PWR_GLITCH||
        reason==ESP_RST_CPU_LOCKUP;
}
uint32_t build_tag(){
 uint32_t tag=2166136261u;
 for(const char* p=V12_BUILD_ID;*p;++p)tag=(tag^uint8_t(*p))*16777619u;
 return tag;
}
void stamp_locked(RadioFaultRecord& r){
 r.version=2;r.boot=boot_id;r.build_tag=build_tag();
 auto& c=r.context;
 c.main_us=view.main_at_us;c.host_us=view.host_at_us;c.ble_fault_us=ble_fault_since;
 c.sync_until_us=view.sync_until_us;c.storage_rc=journal.storage_error;c.reset_reason=boot_reset_reason;
}
void enqueue_locked(const RadioFaultRecord& r){
 if(count<QueueSlots){queue[(head+count)%QueueSlots]=r;++count;}
 else inc(journal.dropped);
}
void ring_key(char* key,unsigned slot){std::snprintf(key,16,"e%u",slot);}
void first_key(char* key,unsigned radio){std::snprintf(key,16,"first%u",radio);}

bool read(nvs_handle_t h,const char* key,RadioFaultRecord& out){
 size_t n=0;
 if(nvs_get_blob(h,key,nullptr,&n)!=ESP_OK)return false;
 if(n==sizeof(RadioFaultRecordV1)){
  RadioFaultRecordV1 old{};
  if(nvs_get_blob(h,key,&old,&n)!=ESP_OK||old.version!=1)return false;
  static_cast<RadioFaultRecordV1&>(out)=old;
 }else if(n==sizeof(out)){
  if(nvs_get_blob(h,key,&out,&n)!=ESP_OK||out.version!=2)return false;
 }else return false;
 return out.sequence&&out.radio<2;
}
void load(nvs_handle_t h){
 char key[16];
 for(unsigned i=0;i<RingSlots;++i){
  RadioFaultRecord r;ring_key(key,i);
  if(!read(h,key,r)||r.sequence%RingSlots!=i)continue;
  portENTER_CRITICAL(&mux);
  committed[i]=r;if(r.sequence>sequence)sequence=r.sequence;
  if(shows_latest(r)&&r.sequence>journal.latest[r.radio].sequence)journal.latest[r.radio]=r;
  portEXIT_CRITICAL(&mux);
 }
 for(unsigned i=0;i<2;++i){
  RadioFaultRecord r;first_key(key,i);
  if(!read(h,key,r)||r.radio!=i||(r.event!=FaultObserved&&r.event!=OwnerStalled))continue;
  portENTER_CRITICAL(&mux);first_fault[i]=r;if(r.sequence>sequence)sequence=r.sequence;portEXIT_CRITICAL(&mux);
 }
 RadioFaultRecord r;
 if(read(h,"restart",r)&&r.version==2&&r.radio==0&&r.event==WatchRestart){
  portENTER_CRITICAL(&mux);last_restart=r;if(r.sequence>sequence)sequence=r.sequence;portEXIT_CRITICAL(&mux);
 }
}
void save_restart_capsule(const RadioFaultRecord& r){
 RestartCapsule capsule{};
 capsule.magic=ResetMagic;std::memcpy(capsule.factory,factory,sizeof factory);
 std::memcpy(capsule.packet,&r,sizeof r);
 std::memcpy(retained_restart,&capsule,sizeof capsule);
 const auto crc=v12::console_crc(retained_restart,sizeof retained_restart);
 std::memcpy(retained_restart+offsetof(RestartCapsule,crc),&crc,sizeof crc);
}
void take_previous_restart(){
 RestartCapsule capsule;
 std::memcpy(&capsule,retained_restart,sizeof capsule);
 if(capsule.magic!=ResetMagic||std::memcmp(capsule.factory,factory,sizeof factory))return;
 uint8_t bytes[sizeof capsule];
 std::memcpy(bytes,retained_restart,sizeof bytes);
 std::memset(bytes+offsetof(RestartCapsule,crc),0,sizeof capsule.crc);
 if(v12::console_crc(bytes,sizeof bytes)!=capsule.crc)return;
 RadioFaultRecord r;
 std::memcpy(&r,capsule.packet,sizeof r);
 if(r.version!=2||r.event!=WatchRestart||r.radio||!r.boot||r.boot==boot_id)return;
 boot_replay=r;
 boot_replay.context.restarted_boot=boot_id;
 boot_replay.context.next_reset_reason=boot_reset_reason;
 journal.restart_pending=true;
}

// The writer owns NVS. A stalled or failed write cannot stop the supervisor.
bool storage_step(){
 portENTER_CRITICAL(&mux);
 const bool replay=journal.restart_pending;
 const bool work=ready&&!paused&&!reset_claimed&&(!loaded||replay||count);
 if(work)busy=true;
 portEXIT_CRITICAL(&mux);
 if(!work)return false;

 nvs_handle_t h;
 auto rc=nvs_open("watchfault",NVS_READWRITE,&h);
 bool wrote=false,save_first=false;
 RadioFaultRecord r;
 if(rc==ESP_OK){
  if(!loaded){load(h);loaded=true;}
  else {
   portENTER_CRITICAL(&mux);
   r=replay?boot_replay:queue[head];
   save_first=!replay&&(r.event==FaultObserved||r.event==OwnerStalled)&&!first_fault[r.radio].sequence;
   const bool already_saved=replay&&last_restart.boot==r.boot&&last_restart.at_us==r.at_us;
   const bool write=!paused&&!reset_claimed;
   r.sequence=sequence==UINT32_MAX?UINT32_MAX:sequence+1;
   portEXIT_CRITICAL(&mux);
   if(already_saved)wrote=true;
   else if(write){
    char key[16];
    if(replay)std::strcpy(key,"restart");else ring_key(key,r.sequence%RingSlots);
    rc=nvs_set_blob(h,key,&r,sizeof r);
    if(rc==ESP_OK&&save_first){first_key(key,r.radio);rc=nvs_set_blob(h,key,&r,sizeof r);}
    if(rc==ESP_OK)rc=nvs_commit(h);
    wrote=rc==ESP_OK;
   }
   if(wrote){
    portENTER_CRITICAL(&mux);
    if(!already_saved){
     sequence=r.sequence;inc(journal.saved);
     if(replay)last_restart=r;
     else {
      committed[r.sequence%RingSlots]=r;
      if(shows_latest(r))journal.latest[r.radio]=r;
      if(save_first)first_fault[r.radio]=r;
     }
    }
    if(replay){
     journal.restart_pending=false;
     // RTC belongs to this replay until a new reset has claimed it.
     if(!reset_claimed)std::memset(retained_restart,0,sizeof(uint32_t));
    }else if(count){head=(head+1)%QueueSlots;--count;}
    portEXIT_CRITICAL(&mux);
   }
  }
  nvs_close(h);
 }
 portENTER_CRITICAL(&mux);journal.storage_error=rc;busy=false;portEXIT_CRITICAL(&mux);
 return rc==ESP_OK;
}
void writer(void*){
 for(;;)if(!storage_step())ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(1000));
}

bool supervise_step(){
 const auto at=now();
 const auto hci=v12::g1_hci_status();
 bool queued=false,restart=false;
 portENTER_CRITICAL(&mux);
 const bool main_late=due(at,view.main_at_us,HeartbeatTimeoutUs);
 const bool host_late=view.host_expected&&due(at,view.host_at_us,HeartbeatTimeoutUs);
 const uint32_t stalled=(main_late?uint32_t(v12::FaultMainStalled):0)|
                        (host_late?uint32_t(v12::FaultHostStalled):0);
 view.sampled_us=at;view.mask=main_mask|stalled;
 const bool active=!paused&&!reset_claimed;
 restart=active&&ble_enabled&&((ble_fault_since&&due(at,ble_fault_since,FaultRestartUs))||
             (main_late&&due(at,view.main_at_us,HeartbeatTimeoutUs+FaultRestartUs))||
             (host_late&&due(at,view.host_at_us,HeartbeatTimeoutUs+FaultRestartUs)));
 if(restart||(active&&(stalled&~previous_stall))){
  auto r=ble_sample;
  r.event=restart?WatchRestart:OwnerStalled;r.mask=view.mask;r.at_us=at;
  stamp_locked(r);
  r.context.hci_opcode=hci.pending_opcode;r.context.hci_at_us=hci.pending_at_us;
  if(restart){
   reset_claimed=true;
   // The next boot imports this into a dedicated NVS slot. A blocked writer
   // or USB console cannot extend the deadline or consume this evidence.
   save_restart_capsule(r);
  }else {enqueue_locked(r);queued=true;}
 }
 previous_stall=stalled;
 portEXIT_CRITICAL(&mux);
 if(queued&&worker_task)xTaskNotifyGive(worker_task);
 return restart;
}
void supervise(void*){
 for(;;){
  if(supervise_step())esp_restart();
  vTaskDelay(pdMS_TO_TICKS(250));
 }
}
}

namespace watch {
void radio_journal_ready(int32_t storage_rc){
 portENTER_CRITICAL(&mux);ready=storage_rc==ESP_OK;journal.storage_error=storage_rc;portEXIT_CRITICAL(&mux);
 if(worker_task)xTaskNotifyGive(worker_task);
}
void radio_journal_stop(){
 portENTER_CRITICAL(&mux);
 paused=true;ble_fault_since=0;
 journal.dropped+=count>UINT32_MAX-journal.dropped?UINT32_MAX-journal.dropped:count;
 count=0;
 portEXIT_CRITICAL(&mux);
}
bool radio_journal_idle(){portENTER_CRITICAL(&mux);const bool idle=!busy;portEXIT_CRITICAL(&mux);return idle;}
void radio_journal_record(RadioFaultRecord r){
 if(r.radio>=2)return;
 const auto hci=v12::g1_hci_status();
 r.context.hci_opcode=hci.pending_opcode;r.context.hci_at_us=hci.pending_at_us;
 portENTER_CRITICAL(&mux);
 if(!paused&&!reset_claimed){stamp_locked(r);enqueue_locked(r);}
 portEXIT_CRITICAL(&mux);
 if(worker_task)xTaskNotifyGive(worker_task);
}
RadioJournalStatus radio_journal_status(unsigned slot){
 portENTER_CRITICAL(&mux);
 auto r=journal;r.slot=slot;
 if(slot){
  r.latest[0]={};r.latest[1]={};
  const RadioFaultRecord* saved=nullptr;
  if(slot<=RingSlots)saved=&committed[slot-1];
  else if(slot<=RingSlots+2)saved=&first_fault[slot-RingSlots-1];
  else if(slot==RestartFaultSlot)saved=&last_restart;
  if(saved&&saved->sequence){r.latest[saved->radio]=*saved;r.slot_valid=true;}
 }
 portEXIT_CRITICAL(&mux);
 return r;
}
void radio_watchdog_ble_enabled(bool enabled){
 portENTER_CRITICAL(&mux);
 if(ble_enabled!=enabled){ble_enabled=enabled;ble_fault_since=0;}
 portEXIT_CRITICAL(&mux);
}
void radio_watchdog_sample(const RadioFaultRecord& ble){
 portENTER_CRITICAL(&mux);
 ble_sample=ble;
 if(ble.mask&&ble_enabled&&!paused){if(!ble_fault_since)ble_fault_since=ble.at_us;}
 else ble_fault_since=0;
 portEXIT_CRITICAL(&mux);
}
}

namespace v12 {
bool fault_watchdog_start(const uint8_t* address,uint64_t boot){
 if(!address||!boot||view.enabled)return false;
 const auto reset=esp_reset_reason();
 std::memcpy(factory,address,sizeof factory);boot_id=boot;boot_reset_reason=journal.boot_reason=uint8_t(reset);
 view.main_at_us=now();take_previous_restart();
 if(journal.restart_pending){
  view.previous_boot=boot_replay.boot;view.previous_mask=boot_replay.mask;view.restarts=1;
 }else if(unexpected_reset(reset)){
  RadioFaultRecord r;r.event=UnexpectedBoot;r.at_us=view.main_at_us;
  stamp_locked(r);enqueue_locked(r); // Tasks have not started.
 }
 worker_task=xTaskCreateStaticPinnedToCore(writer,"watch_fault_io",sizeof writer_stack,nullptr,1,writer_stack,&writer_storage,1);
 view.enabled=worker_task&&xTaskCreateStaticPinnedToCore(supervise,"watch_fault",sizeof supervisor_stack,nullptr,3,supervisor_stack,&supervisor_storage,1);
 return view.enabled;
}
void fault_watchdog_fatal(){portENTER_CRITICAL(&mux);main_mask|=FaultInit;portEXIT_CRITICAL(&mux);}
void fault_watchdog_main_progress(uint32_t mask,uint8_t,int32_t,uint64_t parent,bool relay,bool applied){
 portENTER_CRITICAL(&mux);view.main_at_us=now();main_mask=mask;
 if(mask&&!view.since_us){view.since_us=view.main_at_us;view.first_mask=mask;}if(!mask)view.since_us=0;
 view.elapsed_us=view.since_us?view.main_at_us-view.since_us:0;view.fault_since_us=view.since_us;view.fault_elapsed_us=view.elapsed_us;
 if(applied){view.parent=parent;view.parent_relay=relay;}portEXIT_CRITICAL(&mux);
}
void fault_watchdog_sync_progress(bool,uint64_t valid){portENTER_CRITICAL(&mux);view.sync_until_us=valid;portEXIT_CRITICAL(&mux);}
void fault_watchdog_host_progress(){portENTER_CRITICAL(&mux);view.host_at_us=now();portEXIT_CRITICAL(&mux);}
void fault_watchdog_host_expected(){fault_watchdog_host_expected(true);}
void fault_watchdog_host_expected(bool expected){
 portENTER_CRITICAL(&mux);view.host_expected=expected;if(expected)view.host_at_us=now();portEXIT_CRITICAL(&mux);
}
FaultWatchdogStatus fault_watchdog_status(){portENTER_CRITICAL(&mux);auto r=view;portEXIT_CRITICAL(&mux);return r;}
bool fault_watchdog_test(){return false;}
void fault_watchdog_parent_restored(){}
}
