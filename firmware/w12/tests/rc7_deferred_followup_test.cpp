// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "rc7_relay_estimate.hpp"
#ifdef PTOB_N30_DEFERRED_FOLLOWUPS
#include "periodic_rx_model.hpp"
#endif
#include <cassert>
using namespace v12;
#ifdef PTOB_N30_DEFERRED_FOLLOWUPS
static void replay_standby_receiver(const uint8_t (&original)[190],const uint8_t (&successor)[190]){
  periodic_rx::Record rows[2]{};
  auto& first=rows[0];
  first.anchor={20000000,20000002,{10000,300}};
  first.stamp.epoch=1;first.stamp.sequence=1;first.stamp.event=7000;first.stamp.channel=4;
  first.stamp.coarse=10000;first.stamp.fine=324;first.stamp.phy=0;
  first.stamp.actual=first.stamp.radio_reference_valid=first.single=first.stable=true;
  first.observed_us=1000000;first.length=sizeof original;
  std::memcpy(first.bytes,original,sizeof original);
  auto& second=rows[1];
  second=first;second.anchor.before+=1250000;second.anchor.after+=1250000;
  second.observed_us+=62500;second.stamp.sequence=2;second.stamp.event=7001;second.stamp.channel=9;
  periodic_rx::Stamp stamp{};
  uint32_t consumed=0;bool ambiguous=false;
  auto receive=[&](){
    return periodic_rx::select(rows,2,9,9,1,second.bytes,sizeof second.bytes,
                               second.observed_us+10,21250200,stamp,consumed,ambiguous);
  };
  assert(!receive() && ambiguous && consumed==0);
  std::memcpy(second.bytes,successor,sizeof successor);
  assert(receive() && !ambiguous && consumed==2 && stamp.event==7001 && stamp.channel==9);
}
#endif
static void replay(unsigned depth,uint32_t inherited){
  const r2_group_config group={{1,2,3},7,9};
  rc7_path path{};path.source_epoch=9;path.depth=1;
  path.node[0]={11,22,1,1,0,0};path.node[1]={33,44,1,1,1,1};
  path.depth=uint8_t(depth-1);
  for(unsigned i=2;i<=path.depth;i++)
    path.node[i]={40+i,50+i,1,1,rc7_next_phase(path.node[i-1].slot),1};
  assert(rc7_path_valid(&path));
  const rc5_origin basis={11,22,9,1000000000,2650000000,1700000000000000000,1000000000,0,0};
  constexpr uint64_t start=20000000,original=start+2100000,tick=original+1250000;
  for(unsigned mode=0;mode<=16;++mode){
    auto grant=basis;Rc7RelayEstimate relay;G1ClockPrediction map{};
    if(mode==16)grant.expires=basis.issued+300000000;
    auto input=[&](uint64_t at,uint64_t seen,unsigned epoch,uint32_t age,bool trained=true){
      map.tick=seen;map.epoch=int64_t(1000000000+(seen-start)*50);
      assert(relay.input(path,grant,nullptr,map,at,epoch,seen,age,100,200,group));
      relay.confirm_activation(seen+40);
      relay.verified_parent(seen+40,1000000000+(at-start)*50,trained);
    };
    input(start,start+1000,1,440000,mode!=3);
    auto encode_capability=[&](uint64_t challenge,bool publishing,uint8_t* discovery,uint8_t* control){
      const auto cap=relay.capability(100,200,challenge,publishing);
      assert(!rc7_capability_encode(discovery,&cap,&group));
      assert(!rc7_control_encode(control,&cap,&group));
    };
    uint8_t before[RC_DYNAMIC_CAPABILITY_BYTES],after[sizeof before];
    uint8_t control[RC_DYNAMIC_CONTROL_BYTES],next_control[sizeof control];
    encode_capability(7,true,before,control);
    assert(relay.withdraw_on_poll(start+1300000,true));
    encode_capability(7,true,after,next_control);
    assert(!std::memcmp(before,after,sizeof before)&&!std::memcmp(control,next_control,sizeof control));
    rc7_control request{},reply{};
    assert(relay.response(reply,request,8,start+1300000)&&!reply.ready);
    encode_capability(8,true,after,next_control);
    assert(std::memcmp(before,after,sizeof before)&&std::memcmp(control,next_control,sizeof control));
    encode_capability(7,false,after,next_control);
    assert(std::memcmp(before,after,sizeof before)&&std::memcmp(control,next_control,sizeof control));
    uint8_t wire[190];assert(relay.packet(wire,start+1400000,group));
    // Selected immutable standby bytes. The only trained same-grant rate
    // predates the physical original. Its former clock has been withdrawn.
    const uint64_t available=tick+600000;
    auto observe=[&](uint64_t seen){
      if(mode==9)wire[189]^=1;
      assert(!relay.selected(wire,17,8,tick,seen,group,Rc7TxReference::Ble1MPhy,tick-5));
      relay.remember_declined(wire,17,8,tick-5,tick,tick+5,seen,group);
    };
#ifdef PTOB_N30_DEFERRED_FOLLOWUPS
    // At RC3, N3-1 selected publication 5624 at events 7000–7002. N3-2
    // received repeated bytes and later received their signed corrections.
    // Replay the count-zero sequence with an outstanding physical original.
    if(mode==0){
      auto rotation=relay;
      rotation.observed_standby(wire,tick,tick+1000);
      constexpr uint64_t wait20=750000;
      assert(!rotation.standby_refresh_due(tick+wait20-1));
      assert(rotation.standby_refresh_due(tick+wait20));
      auto withdrawn=rotation;withdrawn.withdraw_time();
      assert(!withdrawn.standby_refresh_due(tick+wait20));
      assert(!rotation.standby_refresh_due(start+40000000));
      uint8_t unique[190];assert(rotation.packet(unique,tick+wait20,group));
      rc7_packet decoded{};assert(!rc7_decode(&decoded,unique,190,&rotation.path,&group));
      assert(decoded.count==0 && decoded.publication==2 && std::memcmp(unique,wire,190));
      replay_standby_receiver(wire,unique);
      assert(!rotation.ready(tick+wait20) && !rotation.standby_refresh_due(tick+wait20));
      rotation.observed_standby(wire,tick+1250000,tick+1251000);
      assert(!rotation.standby_refresh_due(tick+1250000+wait20));
      rotation.observed_standby(unique,tick+1250000,tick+1251000);
      assert(rotation.standby_refresh_due(tick+1250000+wait20));
    }
#endif
    if(mode!=1)observe(tick+1000);
    if(mode==2)grant.issued+=1000;
    if(mode==4)relay.withdraw_time();
    if(mode==5)assert(relay.retire_publication());
    if(mode==6)grant.expires=1000000000+(available-start)*50;
    if(mode==7)relay.fence();
    uint64_t rx=mode==8?tick:original;
    input(rx,available,mode==10?2:1,mode==11?499000:inherited);
    if(mode==1)observe(available+100);
    rc7_receiver child{};
    if(mode==16){
      rc5_admission admission{};
      admission.parent_boot=200;admission.parent_train=relay.path.node[depth].train;
      admission.parent_epoch=relay.path.node[depth].epoch;admission.root_boot=22;
      admission.root_epoch=9;admission.now_tick=100000;
      admission.root_lo_ns=admission.root_hi_ns=1000000000+(tick+800-start)*50;
      admission.root_expires_ns=grant.expires;
      assert(rc7_bind(&child,&relay.path,333,false,255,&admission));
      rc7_packet original_packet{};
      assert(!rc7_decode(&original_packet,wire,sizeof wire,&relay.path,&group));
      assert(!rc7_receive(&child,&original_packet,100000,17,8,100001));
      auto next=grant;next.issued+=100000000;next.expires+=100000000;
      uint8_t proof[16];assert(!rc7_origin_sign(proof,&next,&group));
      assert(relay.stage_origin(path,next,proof,available+100,available+2000000,group));
    }
    if(mode==12)relay.withdraw_time();
    if(mode==13)relay.fence();
    if(mode==14){
      assert(relay.packet(wire,available+200,group));
      assert(relay.selected(wire,18,7,available+10000,available+12000,group));
    }
    const auto build=mode==15?tick-5+5000000:available+13000;
    if(!relay.packet(wire,build,group)){assert(mode==13);continue;}
    rc7_packet p{};assert(!rc7_decode(&p,wire,sizeof wire,&relay.path,&group));
    const bool eligible=mode==0||mode==1||mode==14||mode==16;
    assert(p.count==(mode==14?2:eligible?1:0));
    if(eligible){
      assert(relay.ready(build));
      auto c=p.correction[p.count-1];assert(c.event==17 && c.channel==8 && c.publication==1 &&
        c.bound==UINT32_MAX && c.age_us==inherited+62540 && c.tx_ns==1000000000+(tick+800-start)*50);
      if(mode==14)assert(p.correction[0].event==18);
      if(mode==16){
        assert(p.origin.issued>basis.issued);
        auto delayed=child;
        // A longer-lived carrier cannot renew its saved original.
        const auto expiry_tick=100000+(grant.expires-c.tx_ns)*16/1000;
        assert(!rc7_receive(&delayed,&p,expiry_tick+1,18,7,expiry_tick+2));
        assert(!delayed.clock.reference.valid);
        assert(rc7_receive(&child,&p,1100000,18,7,1100001));
        assert(child.clock.accepted==1 && child.clock.reference.origin.expires==grant.expires);
        assert(child.clock.reference.parent_tx_ns==c.tx_ns);
        assert(!rc7_receive(&child,&p,1100000,18,7,1100002));
      }
    }
  }
}
int main(){
  replay(2,1000);
#ifdef PTOB_N30_DEFERRED_FOLLOWUPS
  // The first quartile of the retained N30 RC4 input fields was 310.1 ms.
  // Reproduce that budget at each supported forwarding depth.
  for(unsigned depth=2;depth<=RC_DYNAMIC_MAX_DEPTH;depth++)replay(depth,310100);
#endif
}
