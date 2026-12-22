// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Synthetic parent path, actual publisher setter and Example 02 receiver.
#include <cassert>
#include <cstring>
#include <vector>
extern "C" {
#include "relay_wire.h"
#include "r2/rc7/protocol/rc_dynamic.h"
#include <tinycrypt/hmac.h>
}
#include "rc7_relay_estimate.hpp"
#include "g1_time_zone.hpp"
using namespace v12;

bool ptob_rx_hmac(const uint8_t key[32], const uint8_t* data, size_t n, uint8_t mac[32]){
  tc_hmac_state_struct h{};
  return tc_hmac_set_key(&h,key,32)&&tc_hmac_init(&h)&&tc_hmac_update(&h,data,n)&&tc_hmac_final(mac,32,&h);
}

using ble_uuid128_t=struct {uint8_t value[16];};
#define BLE_UUID128_INIT(...) {{__VA_ARGS__}}
constexpr int None=-1;
struct Owner {int handle=None;bool connecting=false;} peer,relay_session;
struct Enrollment {r2_group_config group;uint64_t identity;} provision{{{3},0,5},21};
Rc7RelayEstimate relay_map;
rc7_path relay_cap_path{};
uint8_t relay_cap[RC_DYNAMIC_CONTROL_BYTES]{};
uint64_t boot_id=31,relay_challenge=43,relay_cap_at=0;
bool relay_pa=false,fault=false,relay_cap_dirty=true;
r2_tz_lease coarse_tz{};
enum class R2Api {AdvData};
bool relay_api(int rc,R2Api){return !rc;}
void relay_pause_cap(){}
std::vector<uint8_t> report;
auto* ble_hs_mbuf_from_flat(const uint8_t* p,size_t n){report.assign(p,p+n);return &report;}
int ble_gap_ext_adv_set_data(int instance,std::vector<uint8_t>* mb){
  assert(instance==1&&mb==&report&&report.size()==185);return 0;
}
#include "publisher.inc"

int main(){
  static_assert(RC_DYNAMIC_CAPABILITY_BYTES==148&&sizeof relay_cap==216);
  PtobTrust trust{{3},5};
  // Before child demand there is no periodic train. An empty path grants nothing.
  PtobLocator loc{};
  provision.group.id=1;
  assert(relay_cap_update(1)&&!ptob_relay_locator(&trust,99,report.data(),report.size(),&loc));
  relay_map.valid=true;
  relay_map.path.source_epoch=7;
  relay_map.path.depth=1;
  relay_map.path.node[0]={10,30,1,101,0,0};
  relay_map.path.node[1]={21,31,2,102,1,1};
  for(auto mesh:{UINT64_C(0x81fedcba98765432),UINT64_C(0x0123456789abcdef)}){
    provision.group.id=mesh;
    assert(relay_cap_update(++relay_challenge)&&!fault);
    auto cap=relay_map.capability(21,31,relay_challenge,false);
    cap.tz=r2_tz_unknown();
    uint8_t rq[148],request[216];
    assert(!rc7_capability_encode(rq,&cap,&provision.group)&&!std::memcmp(report.data()+23,rq,sizeof rq));
    assert(ptob_relay_locator(&trust,99,report.data(),report.size(),&loc));
    assert(loc.mesh==mesh&&loc.parent==21&&loc.parent_boot==31&&loc.root==10&&loc.depth==1);
    PtobDemand demand{99,41,7,0,0,1};
    assert(ptob_relay_request(&trust,&loc,&demand,relay_cap,request));
    rc7_control decoded{};
    assert(!rc7_control_decode(&decoded,request,sizeof request,&provision.group));
    assert(decoded.challenge==relay_challenge&&decoded.target==21);
    assert(!ptob_relay_locator(&trust,99,report.data(),171,&loc));
    report.back()^=1;
    assert(!ptob_relay_locator(&trust,99,report.data(),report.size(),&loc));
  }
}
