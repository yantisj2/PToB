// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "rc7_relay_estimate.hpp"
#include "rc7_client.hpp"
#include "g1_admission_policy.hpp"
#include "g1_ble_eligibility.hpp"
#include <algorithm>
#include <cstdio>
#include <cassert>
using namespace v12;

// Seeded offline property checks. Full-listening retries model a reserved
// connected exchange. Half duty checks gating only, without a radio model.
static constexpr uint32_t Seed=0x50314231;
static uint32_t random_word(uint32_t& s){
  s^=s<<13;s^=s>>17;s^=s<<5;return s;
}

static void fuzz(const Rc7Client& bound,const rc7_control& response){
  constexpr bool full=V12_R2_G1_LISTENING_PERCENT==100;
  constexpr unsigned trials=50000,cap=full?3:2;
  constexpr uint64_t minute=60000000,spacing=full?12000000:20000000;
  uint32_t state=Seed;
  unsigned fourth=0,previous_fourth=0,starts=0,previous_starts=0;
  for(unsigned trial=0;trial<trials;++trial){
    auto client=bound;
    const auto expiry=client.lease_until;
    const auto grant=expiry-RC_DYNAMIC_LEASE_US;
    assert(!client.admission_due(client.renew_at-1,true,true));
    assert(client.admission_due(client.renew_at,false,true));
    // Independent start history oracle. Model a stream of failed exchanges,
    // including supervision loss or connection timeout and scheduler latency.
    const auto seed=random_word(state);
    auto schedule=[&](uint64_t due,unsigned& fourth_count,unsigned& count){
      auto stream=seed;
      G1AdmissionPolicy policy;policy.acquired();
      uint64_t history[12]{};
      uint64_t start=due+random_word(stream)%1000001;
      for(unsigned i=0;i<12 && start<expiry;++i){
        assert(policy.allowed(start,false,full));
        if(i)assert(start-history[i-1]>=spacing);
        if(i>=cap)assert(start-history[i-cap]>=minute);
        if(i==3 && start+Rc7Client::RenewReserveUs<expiry)++fourth_count;
        history[i]=start; ++count;
        policy.started(start);
        const auto duration=100000+random_word(stream)%(full?11900001:1900001);
        const auto fail=start+duration;
        if(fail>=expiry)break;
        policy.failed(fail,random_word(stream),full?expiry:0,false,
                      full?Rc7Client::RenewReserveUs:5000000,full);
        const uint64_t floor=full?8000000:20000000;
        assert(policy.retry_at>=fail+floor && policy.retry_at<=fail+2*floor);
        auto earliest=std::max(start+spacing,policy.retry_at);
        if(i+1>=cap)earliest=std::max(earliest,history[i+1-cap]+minute);
        assert(!policy.allowed(earliest-1,false,full));
        assert(policy.allowed(earliest,false,full));
        start=earliest+random_word(stream)%1000001;
      }
    };
    schedule(client.renew_at,fourth,starts);
    schedule(grant+RC_DYNAMIC_RENEW_US,previous_fourth,previous_starts);
    // Connectivity and retries grant no grace at the signed deadline.
    R2Status status{};
    status.rc7_bound=true;status.rc7_lease_until_us=expiry;
    status.g1_corrected_until_us=status.service_until_us=status.g1_anchor_deadline_us=expiry+1;
    assert(ptob_ble::display_until(status)==expiry);
    const uint64_t earlier=expiry-1-random_word(state)%minute;
    status.g1_corrected_until_us=earlier;
    assert(ptob_ble::display_until(status)==earlier);
    assert(!client.response_matches(response,client.request_at+Rc7Client::ExchangeUs));
    auto stale=response;
    switch(random_word(state)%7){
      case 0:stale.sender_boot++;break;
      case 1:stale.target_boot++;break;
      case 2:stale.sequence++;break;
      case 3:stale.nonce++;break;
      case 4:stale.challenge++;break;
      case 5:stale.path.node[0].id=client.request.sender;break;
      case 6:client.terminal_path=stale.path;break;
    }
    const auto at=client.request_at+random_word(state)%50000;
    assert(client.response_matches(response,at));
    assert(!client.bind(stale,at,at*20));
    assert(client.lease_until==expiry && client.progress_at==bound.progress_at);
    client.fence();
    assert(!client.lease_until && !client.receiver.clock.bound);
  }
  assert(previous_starts==cap*trials);
  assert(fourth==(full?trials:0) && !previous_fourth);
  std::printf("seed=%08x trials=%u starts=%u fourth_with_reserve=%u previous_starts=%u previous_fourth=%u\n",
              Seed,trials,starts,fourth,previous_starts,previous_fourth);
}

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
  fuzz(client,response);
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
