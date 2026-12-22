// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Seeded synthetic RC1 loss and age checks, built by rc7_permission_e2e.py.
#define RC1_FUZZ_FIXTURE
#include "rc7_permission_test.cpp"
#include "g1_ble_eligibility.hpp"
#include <random>

using namespace rc7_permission_test;

int main(){
  constexpr unsigned seed=0x715001, trials=20000;
  std::mt19937 rng(seed);
  const auto g=group();
  const auto initial=bound(g);
  const auto first=rc1_sample(0);
  const auto a=anchor();
  auto admitted=initial;
  Clock base;
  pair(admitted,first,11,g);
  assert(base.receive_admitted_rc7(admitted,first.available20,first.now_us,a,g).kind==Clock::Rc7Kind::Mapped);
  assert(base.finalize(first.available20));
  admitted.utc_known=true;

  unsigned mapped=0, missing=0, unstamped=0, joint=0, corrected=0;
  for(unsigned trial=0;trial<trials;++trial){
    auto client=admitted;
    auto clock=base;
    const bool trained=rng()%2;
    if(trained)Rc7PermissionInspect::train(clock);
    const auto prior=clock.qualified_until(client);
    auto p=rc1_sample(2);
    p.event=uint16_t(rng());
    p.channel=uint8_t(rng()%37);
    const unsigned lag=(1+rng()%3)*62500+rng()%3000;
    p.available20=p.original20+20*lag;
    p.now_us=p.available20/20;
    const unsigned limit=trained?500000:300000;
    // Include the exact ceiling and both adjacent microseconds.
    p.age_us=rng()%2 ? limit-lag-1+rng()%3 : rng()%300000;
    const auto mode=rng()%10;
    auto original=original_packet(p,15,g);
    auto carrier=original;
    carrier.publication=16;
    carrier.count=1;
    carrier.correction[0]={15,p.event,p.channel,7,p.age_us,p.parent_ns,UINT32_MAX};
    const auto capture=stamp(p.original20,p.original20+20,15,p.event,p.channel);
    auto follow=stamp(p.available20-20,p.available20,16,uint16_t(p.event+1),uint8_t((p.channel+1)%37));
    if(mode==0)carrier.count=0;
    if(mode==1)++carrier.correction[0].event;
    if(mode==2)carrier.correction[0].channel=(p.channel+1)%37;
    if(mode==3)follow.epoch++;
    if(mode==4)carrier.correction[0].publication=14;
    // Each changed tuple passes the actual codec before the receiver sees it.
    auto send=[&](const rc7_packet& packet,periodic_rx::Stamp s,uint64_t at){
      uint8_t wire[190];
      rc7_packet decoded{};
      assert(!rc7_encode(wire,&packet,&client.receiver.path,&g));
      assert(!rc7_decode(&decoded,wire,sizeof wire,&client.receiver.path,&g));
      return client.receive(decoded,s,at,5);
    };
    if(mode!=5&&mode!=6){
      assert(!send(original,capture,capture.available20));
      if(rng()%2)assert(!send(original,capture,capture.available20+1));
    }
    if(mode==7)follow={}; // saved original, unstamped carrier
    const auto* match=send(carrier,follow,p.available20);
    if(mode<7){
      assert(!match);
      if(mode==6){
        // Late original cannot be joined by replaying the old carrier.
        assert(!send(original,capture,p.available20+1));
        assert(!send(carrier,follow,p.available20+2));
      }
      assert(clock.qualified_until(client)==prior);
      ++missing;
      continue;
    }
    assert(match&&match->publication==15&&match->stamp.tick20==p.original20);
    if(mode==7)++unstamped;
    auto update=clock.receive_admitted_rc7(client,p.available20,p.now_us,a,g);
    assert(update.kind==Clock::Rc7Kind::Mapped);
    ++mapped;
    const auto deadline=clock.qualified_until(client);
    const auto age=lag+p.age_us;
    if(age>=limit)assert(deadline<=p.now_us);
    else assert(deadline==p.now_us+limit-age);
    assert(!send(carrier,follow,p.available20+1));
    assert(clock.qualified_until(client)==deadline);

    // Model sampled loss bursts after a map. Keep PA synchronization and
    // binding, but randomly remove carriers, originals or their timestamps.
    const unsigned count=1+rng()%6;
    for(unsigned j=1;j<=count;++j){
      auto bank=original;
      bank.publication=16+j;
      auto at=p.available20+1250000*j;
      auto s=stamp(at-20,at,bank.publication,uint16_t(p.event+1+j),uint8_t(rng()%37));
      if(rng()%2){
        bank.count=1;
        bank.correction[0]={15,p.event,p.channel,7,p.age_us,p.parent_ns,UINT32_MAX};
      }
      if(rng()%2)s={};
      assert(!send(bank,s,at));
      assert(clock.qualified_until(client)==deadline);
    }
    auto shortened=client;
    shortened.lease_until=deadline-1;
    assert(clock.qualified_until(shortened)==deadline-1);
    // The same control snapshot can show a corrected-only expiry or a
    // simultaneous service withdrawal. Check masks before and at the edge.
    if(deadline<=p.now_us)continue;
    R2Status state{};
    state.requested=state.following=state.clock_valid=true;
    state.root_identity=Root;state.root_boot=RootBoot;
    state.source_epoch=14;state.publication=15;
    state.follower_snapshot_us=deadline-1;
    state.g1_anchor_deadline_us=client.lease_until;
    state.service_until_us=clock.until();
    state.g1_corrected_until_us=deadline;
    assert(ptob_ble::ble_clock_refusal(state,deadline-1)==0);
    assert(ptob_ble::ble_clock_refusal(state,deadline)==ptob_ble::BleCorrectedExpiry);
    ++corrected;
    state.service_until_us=deadline;
    state.following=false;state.root_identity=0;
    assert(ptob_ble::ble_clock_refusal(state,deadline)==216);
    ++joint;
  }
  // An original already overtaken by a published map can renew service
  // permission, never the age budget of the last mapped correction.
  constexpr unsigned permission_trials=2000;
  for(unsigned i=0;i<permission_trials;++i){
    auto c=admitted;
    auto clock=base;
    auto p=rc1_sample(1);
    const auto deadline=clock.qualified_until(c);
    p.now_us=deadline-1+rng()%3;
    p.available20=p.now_us*20;
    p.age_us=rng()%300000;
    pair(c,p,13,g);
    const auto u=clock.receive_admitted_rc7(c,p.available20,p.now_us,a,g);
    assert(u.kind==Clock::Rc7Kind::PermissionOnly);
    assert(clock.original20()==first.original20&&clock.qualified_until(c)==deadline);
    assert(clock.receive_admitted_rc7(c,p.available20,p.now_us,a,g).kind==Clock::Rc7Kind::Refused);
    assert(clock.qualified_until(c)==deadline);
  }
  assert(mapped&&missing&&unstamped&&corrected&&joint);
  std::printf("{\"seed\":%u,\"trials\":%u,\"permission_trials\":%u,\"mapped\":%u,\"unmatched\":%u,"
              "\"unstamped_carrier\":%u,\"corrected_edges\":%u,\"joint_edges\":%u}\n",
              seed,trials,permission_trials,mapped,missing,unstamped,corrected,joint);
}
