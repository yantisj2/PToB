// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "rc7_relay_estimate.hpp"
#include "rc7_client.hpp"
#include "g1_admission_policy.hpp"
#include <cassert>
using namespace v12;

int main(){
  const r2_group_config group={{1,2,3},7,9};
  rc7_path root{};root.source_epoch=9;root.node[0]={11,22,1,1,0,0};
  const rc5_origin origin={11,22,9,1000000000,2650000000,1700000000000000000,1000000000,0,0};
  const G1ClockPrediction map={20000100,1000005000,0,0,origin.utc_offset};
  Rc7RelayEstimate relay;
  assert(relay.input(root,origin,nullptr,map,20000000,1,20000100,0,100,200,group));
  assert(relay.path.depth==1&&relay.path.node[1].slot==1);
  uint8_t original[190];
  assert(relay.packet(original,20400000,group));
  assert(relay.selected(original,1,12,20400000,20400800,group));
  const auto cap=relay.capability(100,200,7,true);
  uint8_t control[RC_DYNAMIC_CONTROL_BYTES];assert(!rc7_control_encode(control,&cap,&group));
  Rc7Client client;assert(client.make_request(cap,300,400,5,1020000,false));
  rc7_control response{};assert(relay.response(response,client.request,8,20400000));
  assert(response.ready&&!rc7_control_encode(control,&response,&group));
  assert(client.bind(response,1020000,20400000));
#if defined(PTOB_ESP_P1) && V12_R2_G1_LISTENING_PERCENT == 100
  // Three early disconnects exhaust a rolling minute. Verify a fourth
  // complete attempt fits the original grant without bypassing that gate.
  assert(client.lease_until==1020000+RC_DYNAMIC_LEASE_US);
  assert(client.renew_at==1020000+RC_DYNAMIC_LEASE_US/2);
  G1AdmissionPolicy policy;
  policy.acquired();
  const auto first_start=client.renew_at;
  for(unsigned i=0;i<3;++i){
    const auto start=first_start+i*14000000;
    assert(policy.allowed(start,false,true));
    policy.started(start);
    policy.failed(start+1000000,0,client.lease_until,false,Rc7Client::RenewReserveUs,true);
  }
  assert(!policy.allowed(first_start+59999999,false,true));
  assert(policy.allowed(first_start+60000000,false,true));
  assert(first_start+60000000+Rc7Client::RenewReserveUs<client.lease_until);
  assert(1020000+RC_DYNAMIC_RENEW_US+60000000==client.lease_until);
#elif !defined(V12_R2_RC7_TX_ESTIMATE_LAB)
  assert(client.renew_at==1020000+RC_DYNAMIC_RENEW_US);
#endif
}
