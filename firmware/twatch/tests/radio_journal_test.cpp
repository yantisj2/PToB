// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include <cassert>
#include <map>
#include <string>
#include <vector>
#include <cstring>
#include <cstdint>

uint64_t fake_now=1;
void (*fake_worker)(void*)=nullptr;
std::map<std::string,std::vector<unsigned char>> disk,pending;
int storage_rc=0,commit_rc=0;
void (*during_commit)()=nullptr;
#define V12_BUILD_ID "host-test"
#include "../main/fault_watchdog.cpp"

esp_reset_reason_t fake_reset=ESP_RST_POWERON;
esp_reset_reason_t esp_reset_reason(){return fake_reset;}
[[noreturn]] void esp_restart(){std::abort();} // The physical action is out of scope.
void vTaskDelay(unsigned){std::abort();}
v12::G1HciStatus fake_hci;
v12::G1HciStatus v12::g1_hci_status(){return fake_hci;}
int nvs_open(const char*,int,int* h){*h=1;return storage_rc;}
int nvs_get_blob(int,const char* key,void* out,size_t* n){
 auto it=disk.find(key);
 if(it==disk.end())return -1;
 if(!out){*n=it->second.size();return 0;}
 if(*n<it->second.size())return -1;
 *n=it->second.size();std::memcpy(out,it->second.data(),*n);return 0;
}
int nvs_set_blob(int,const char* key,const void* p,size_t n){
 const auto b=static_cast<const unsigned char*>(p);pending[key]={b,b+n};return 0;
}
int nvs_commit(int){
 if(during_commit)during_commit();
 if(commit_rc)return commit_rc;
 for(auto& v:pending)disk[v.first]=v.second;
 pending.clear();return 0;
}
void nvs_close(int){pending.clear();}

void drain(){
 for(unsigned i=0;i<QueueSlots+2;++i)if(!storage_step())return;
 assert(false);
}
const uint8_t address[6]={1};
void reboot(uint64_t boot,esp_reset_reason_t reset){
 journal={};view={};head=count=sequence=main_mask=previous_stall=0;
 ready=paused=busy=loaded=reset_claimed=false;ble_enabled=true;ble_fault_since=0;
 last_restart=boot_replay=ble_sample={};for(auto& r:committed)r={};for(auto& r:first_fault)r={};
 fake_now=1;fake_reset=reset;
 assert(v12::fault_watchdog_start(address,boot));
}
void progress(uint32_t mask=0){v12::fault_watchdog_main_progress(mask,0,0,0,false,true);}
int main(){
 RadioFaultRecordV1 old;old.radio=0;old.event=FaultObserved;old.sequence=8;old.boot=40;old.rc=-42;
 assert(nvs_set_blob(1,"e0",&old,sizeof old)==0&&nvs_set_blob(1,"first0",&old,sizeof old)==0&&nvs_commit(1)==0);
 reboot(55,ESP_RST_POWERON);
 RadioFaultRecord r;r.radio=0;r.event=FaultObserved;r.rc=-43;r.site=7;r.parent=123;
 radio_journal_record(r);drain();assert(disk.size()==2); // NVS not ready.
 radio_journal_ready();drain();auto j=radio_journal_status();
 assert(j.saved==1&&j.latest[0].version==2&&j.latest[0].rc==-43&&j.latest[0].boot==55&&disk.size()==3);
 assert(radio_journal_status(9).latest[0].version==1&&radio_journal_status(9).latest[0].rc==-42);
 r.event=FaultCleared;r.rc=0;radio_journal_record(r);drain();assert(radio_journal_status().latest[0].rc==-43);
 reboot(56,ESP_RST_EXT);radio_journal_ready();drain();
 assert(radio_journal_status().latest[0].rc==-43);
 r.event=2;r.rc=-44;
 for(unsigned i=0;i<24;++i)radio_journal_record(r);
 drain();assert(disk.size()==9&&radio_journal_status().dropped==8);
 for(unsigned i=1;i<=8;++i){const auto s=radio_journal_status(i);assert(s.slot_valid&&s.latest[0].sequence);}
 assert(radio_journal_status(9).latest[0].rc==-42&&!radio_journal_status(10).slot_valid);
 commit_rc=-9;r.radio=1;r.event=FaultObserved;radio_journal_record(r);drain();
 assert(radio_journal_status().storage_error==-9&&count==1);
 commit_rc=0;drain();assert(radio_journal_status().storage_error==0&&count==0&&radio_journal_status(10).slot_valid);

 // Losing external time leaves a healthy owner alone. A retired host needs
 // no heartbeat, even if one final callback arrives after the fence.
 v12::fault_watchdog_sync_progress(true,0);
 v12::fault_watchdog_host_expected(false);v12::fault_watchdog_host_progress();
 fake_now+=2*FaultRestartUs;progress();assert(!supervise_step());
 assert(!(v12::fault_watchdog_status().mask&v12::FaultHostStalled));

 // A healthy rearm breaks continuity and explicit OFF cancels the fault age.
 r={};r.mask=v12::FaultR2;r.at_us=fake_now;radio_watchdog_sample(r);
 fake_now+=FaultRestartUs-1;progress(r.mask);assert(!supervise_step());
 r.mask=0;radio_watchdog_sample(r);fake_now+=2;progress();assert(!supervise_step());
 r.mask=v12::FaultR2;r.at_us=fake_now;radio_watchdog_sample(r);
 radio_watchdog_ble_enabled(false);fake_now+=FaultRestartUs;progress(r.mask);assert(!supervise_step());
 radio_watchdog_ble_enabled(true);r.at_us=fake_now;radio_watchdog_sample(r);assert(!supervise_step());

 // The 300s deadline also runs with a stuck flash writer and dead console.
 fake_hci.pending_opcode=0x2045;fake_hci.pending_at_us=fake_now+11;
 r.rc=19;r.context.usb_frame_drops=3;
 radio_watchdog_sample(r);r.event=FaultObserved;radio_journal_record(r);
 during_commit=[]{
  assert(!radio_journal_idle());
  fake_now=ble_fault_since+FaultRestartUs-1;progress(v12::FaultR2);assert(!supervise_step());
  ++fake_now;progress(v12::FaultR2);assert(supervise_step());
  assert(!supervise_step()); // Single reset claim.
 };
 assert(storage_step());
 during_commit=nullptr;
 assert(!radio_journal_status(RestartFaultSlot).slot_valid); // No pre-reset flash dependency.
 reboot(57,ESP_RST_SW);assert(radio_journal_status().restart_pending);
 storage_rc=-8;radio_journal_ready();drain();assert(radio_journal_status().restart_pending);
 storage_rc=0;drain();
 auto recovered=radio_journal_status(RestartFaultSlot);
 assert(recovered.slot_valid&&!recovered.restart_pending);
 auto packet=recovered.latest[0];
 assert(packet.event==WatchRestart&&packet.boot==56&&packet.context.restarted_boot==57);
 assert(packet.rc==19&&packet.context.hci_opcode==0x2045&&packet.context.usb_frame_drops==3);
 assert(packet.context.next_reset_reason==ESP_RST_SW&&packet.at_us-packet.context.ble_fault_us==FaultRestartUs);
 reboot(58,ESP_RST_INT_WDT);radio_journal_ready();drain();
 assert(radio_journal_status(RestartFaultSlot).latest[0].sequence==packet.sequence);
 const auto boot_record=radio_journal_status((packet.sequence+1)%RingSlots+1);
 assert(boot_record.slot_valid&&boot_record.latest[0].event==UnexpectedBoot);
 assert(boot_record.latest[0].context.reset_reason==ESP_RST_INT_WDT);

 // Main can keep progressing while NimBLE is blocked.
 v12::fault_watchdog_host_expected(true);const auto host_at=fake_now;
 fake_now=host_at+HeartbeatTimeoutUs;progress();assert(!supervise_step());
 assert(v12::fault_watchdog_status().mask&v12::FaultHostStalled);
 drain();assert(radio_journal_status().latest[0].event==OwnerStalled);
 fake_now=host_at+HeartbeatTimeoutUs+FaultRestartUs-1;progress();assert(!supervise_step());
 ++fake_now;progress();assert(supervise_step());

 // A stalled main alone can trigger recovery without further owner calls.
 reboot(59,ESP_RST_SW);radio_journal_ready();drain();
 fake_now=1+HeartbeatTimeoutUs+FaultRestartUs-1;assert(!supervise_step());
 ++fake_now;assert(supervise_step());

 // Maintenance fences even a timed-out supervisor and tracks the in-flight
 // flash call until it really returns.
 reboot(60,ESP_RST_SW);radio_journal_ready();drain();
 r.event=FaultObserved;radio_journal_record(r);
 during_commit=[]{
  assert(!radio_journal_idle());radio_journal_stop();assert(!radio_journal_idle());
  fake_now+=HeartbeatTimeoutUs+FaultRestartUs;assert(!supervise_step());
 };
 assert(storage_step());during_commit=nullptr;
 assert(radio_journal_idle());const auto before=disk;
 radio_journal_record(r);drain();assert(disk==before);
}
