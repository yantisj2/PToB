#include "rc7_relay_estimate.hpp"
#include "rc7_relay_hold.hpp"
#include "rc7_client.hpp"
#include <cassert>
#include <cstdio>
using namespace v12;
int main(){
  static_assert(RC_DYNAMIC_RENEW_US==300000000&&RC_DYNAMIC_LEASE_US==360000000);
  Rc7TxRecovery recovery;
  constexpr uint64_t second20=20000000;
  for(uint64_t t=second20;t<4*second20;t+=second20/4)
    assert(!recovery.stalled(t,t-20,true));
  assert(recovery.stalled(4*second20,4*second20-20,true));
  recovery.restarted(4*second20);
  for(uint64_t t=5*second20;t<34*second20;t+=second20/4)
    assert(!recovery.stalled(t,t-20,true));
  recovery.corrected();
  assert(!recovery.stalled(34*second20,34*second20-20,true));
  assert(!recovery.stalled(38*second20,34*second20-20,true)); // Loss of RC1 is not a TX stall.
  assert(!recovery.stalled(39*second20,39*second20-20,false));
  Rc7Client traffic;traffic.renew_at=300000000;traffic.progress_at=1000000;
  for(uint64_t second=1;second<300;second++){
    const auto now=second*1000000;traffic.progress_at=now;
    assert(!traffic.admission_due(now,false,false));
    assert(!traffic.admission_due(now,true,true)); // Poor delivery alone cannot churn a lock.
  }
  assert(traffic.admission_due(300000000,false,true));
  traffic.progress_at=1000000;
  assert(traffic.admission_due(3000000,false,false)); // Real missing progress still recovers.
  traffic.retry_at=13000000;
  assert(!traffic.admission_due(12999999,true,false));
  assert(traffic.admission_due(13000000,true,false));
  const r2_group_config group={{1,2,3},7,9};
  rc7_path root{};root.source_epoch=9;root.node[0]={11,22,1,1,0,0};
  const rc5_origin origin={11,22,9,1000000000,2650000000,1700000000000000000,1000000000,0,0};
  const G1ClockPrediction map={20000100,1000005000,0,0,origin.utc_offset};
  Rc7RelayEstimate relay;
  assert(relay.input(root,origin,nullptr,map,20000000,1,20000100,0,100,200,group));
  assert(relay.path.depth==1&&relay.path.node[1].slot==1);
  Rc7RelayHold hold;
  assert(!hold.update(1,false,relay.path)); // No startup permission from HOLD.
  assert(hold.update(2,true,relay.path)&&!hold.deadline());
  assert(hold.update(3,false,relay.path)&&hold.deadline()==3+hold.HoldUs);
  const auto deadline=hold.deadline();
  for(uint64_t t=4;t<deadline;t+=100000){
    assert(hold.update(t,true,relay.path)&&hold.update(t+1,false,relay.path));
    assert(hold.deadline()==deadline); // Flicker never restarts a loss episode.
  }
  assert(!hold.update(deadline,true,relay.path));
  assert(hold.update(deadline+1,true,relay.path));
  assert(hold.update(deadline+2,false,relay.path));
  assert(hold.update(deadline+3,true,relay.path));
  for(uint64_t t=100000;t<=hold.RecoveryUs;t+=100000)assert(hold.update(deadline+3+t,true,relay.path));
  assert(!hold.deadline());
  auto other=relay.path;++other.node[0].boot;
  assert(!hold.update(deadline+4+hold.RecoveryUs,false,other));
  hold.clear();assert(!hold.update(UINT64_MAX,false,relay.path));
  hold.clear();
  assert(hold.update(UINT64_MAX-1,true,relay.path));
  assert(!hold.update(UINT64_MAX,false,relay.path));
  assert(!hold.update(1,false,relay.path)); // Backwards time cannot retain ownership.
  assert(hold.update(100,true,relay.path)&&!hold.update(99,true,relay.path));
  assert(hold.update(100,true,relay.path,true));
  assert(hold.update(101,false,relay.path,true)); // Local publication gap.
  assert(!hold.update(102,false,relay.path,false)&&!hold.deadline()); // BLE loss.
  assert(!hold.update(103,false,relay.path,true)); // Renew timing before arming.
  uint8_t first[190];assert(relay.packet(first,20400000,group));
  assert(!relay.ready(20400000));
  assert(!relay.selected(first,1,255,20400000,20400800,group));
  assert(relay.selected(first,1,12,20400000,20400800,group));
  assert(relay.sent[0].bound==UINT32_MAX&&relay.ready(20400000));
  const auto cap=relay.capability(100,200,7,true);
  uint8_t control[212];assert(!rc7_control_encode(control,&cap,&group));
  Rc7Client client;assert(client.make_request(cap,300,400,5,1020000,false));
  rc7_control response{};assert(relay.response(response,client.request,8,20400000));
  assert(response.ready&&!rc7_control_encode(control,&response,&group));
  assert(client.bind(response,1020000,20400000));
  uint8_t second[190];assert(relay.packet(second,21600000,group));
  rc7_packet p{};assert(!rc7_decode(&p,second,190,&relay.path,&group));
  periodic_rx::Stamp s{};s.actual=s.association_observed=true;s.epoch=1;s.sequence=1;
  s.tick20=s.available20=21600000;s.map_enclosure_ns=100;s.event=2;s.channel=13;
  assert(!client.receive(p,s,s.available20));
  assert(relay.selected(second,2,13,s.tick20,s.tick20+800,group));
  {
    auto publisher=relay;auto receiver=client;
    auto next=origin;next.issued=1100000000;next.expires=2750000000;
    uint8_t proof[16];assert(!rc7_origin_sign(proof,&next,&group));
    constexpr uint64_t report=22400000,next_tx=22800000,deadline=23400000,carrier_tx=23800000;
    auto foreign=root;++foreign.node[0].train;
    assert(!publisher.stage_origin(foreign,next,proof,report,deadline,group));
    proof[0]^=1;assert(!publisher.stage_origin(root,next,proof,report,deadline,group));proof[0]^=1;
    assert(!publisher.stage_origin(root,next,proof,21000000,deadline,group));
    assert(!publisher.stage_origin(root,next,proof,report,report,group));
    assert(publisher.stage_origin(root,next,proof,report,deadline,group));
    assert(!publisher.stage_origin(root,next,proof,report,2*deadline,group));
    assert(publisher.origin.issued==origin.issued&&publisher.original20==relay.original20);
    uint8_t early[190];assert(publisher.packet(early,next_tx,group));
    rc7_packet staged{};assert(!rc7_decode(&staged,early,190,&publisher.path,&group));
    assert(staged.origin.issued==next.issued&&staged.origin.expires==next.expires);
    // A controller repeat at the previous grant's local deadline has no time.
    assert(!publisher.selected(early,4,14,deadline,deadline+800,group));
    auto stamp=s;stamp.event=3;stamp.channel=14;stamp.sequence=2;stamp.tick20=stamp.available20=next_tx;
    assert(receiver.receive(staged,stamp,stamp.available20)); // Older correction in the early original.
    assert(receiver.receiver.clock.reference.origin.expires==origin.expires);
    assert(publisher.selected(early,3,14,next_tx,next_tx+800,group));
    auto mapped=map;mapped.tick=23500000;mapped.epoch=1175000000;
    assert(publisher.input(root,next,proof,mapped,23400000,1,23500000,0,100,200,group));
    stamp.event=4;stamp.channel=15;stamp.sequence=3;stamp.tick20=stamp.available20=carrier_tx;
    uint8_t carrier[190];assert(publisher.packet(carrier,carrier_tx,group));
    assert(!rc7_decode(&staged,carrier,190,&publisher.path,&group));
    assert(receiver.receive(staged,stamp,stamp.available20));
    assert(receiver.receiver.clock.reference.origin.expires==next.expires);
    assert(receiver.completed.stamp.tick20==next_tx);
  }
  {
    auto publisher=relay;
    auto receiver=client;
    auto renewed=origin;
    renewed.issued=1100000000;renewed.expires=renewed.issued+1650000000;
    renewed.frame=1062500000;
    auto updated=map;updated.tick=22400000;updated.epoch=1120000000;
    assert(publisher.input(root,renewed,nullptr,updated,22400000,1,22400000,0,100,200,group));
    uint8_t followup[190];assert(publisher.packet(followup,22800000,group));
    rc7_packet carrier{};
    assert(!rc7_decode(&carrier,followup,190,&publisher.path,&group)&&carrier.origin.issued==renewed.issued);
    assert(carrier.count&&carrier.correction[0].tx_ns<renewed.issued);
    auto stamp=s;stamp.sequence=2;stamp.tick20=stamp.available20=22800000;stamp.event=3;stamp.channel=14;
    assert(receiver.receive(carrier,stamp,stamp.available20));
    assert(receiver.receiver.clock.reference.origin.expires==origin.expires);
    updated.tick=53000000;updated.epoch=2650000000;
    const auto train=publisher.path.node[1].train;
    const auto before_expiry=updated.tick-1;
    auto earlier=updated;earlier.tick=before_expiry;earlier.epoch-=50;
    assert(publisher.input(root,renewed,nullptr,earlier,before_expiry,1,before_expiry,0,100,200,group));
    assert(publisher.ready(before_expiry));
    assert(publisher.input(root,renewed,nullptr,updated,updated.tick,1,updated.tick,0,100,200,group));
    assert(publisher.live(updated.tick)&&!publisher.ready(updated.tick));
    assert(publisher.response(response,client.request,8,updated.tick)&&!response.ready);
    assert(publisher.packet(followup,updated.tick,group));
    assert(!rc7_decode(&carrier,followup,190,&publisher.path,&group)&&!carrier.count);
    assert(publisher.selected(followup,4,15,updated.tick,updated.tick+800,group));
    assert(publisher.path.node[1].train==train&&publisher.ready(updated.tick+800));
    assert(publisher.response(response,client.request,8,updated.tick+800)&&response.ready);
  }
  uint8_t third[190];assert(relay.packet(third,22800000,group));
  assert(!rc7_decode(&p,third,190,&relay.path,&group));
  s.sequence=2;s.tick20=s.available20=22800000;s.event=3;s.channel=14;
  const auto* completed=client.receive(p,s,s.available20);
  assert(completed&&completed->stamp.event==2&&client.receiver.clock.reference.bound==UINT32_MAX);
  assert(client.receiver.clock.reference.parent_tx_ns==1080040000);
  // Same parent renewal preserves train, publication, and physical phase.
  const auto train=relay.path.node[1].train;
  auto next=map;next.tick=23000100;next.epoch=1150005000;
  assert(relay.input(root,origin,nullptr,next,23000000,1,23000100,0,100,200,group));
  assert(relay.path.node[1].train==train&&relay.publication==3);
  // The completed TX predates a newer parent map. Use its frozen
  // publication model, while requiring the current source to remain live.
  assert(!next.relative_at(21600000));
  assert(relay.selected(second,2,13,21600000,23000100,group));
  assert(relay.sent[0].tx_ns==1080040000&&relay.sent[0].age_us==80040);
  const auto held_original=relay.phase.original20();
  assert(!relay.input(root,origin,nullptr,next,23000000,1,23000100,0,100,200,group));
  assert(relay.phase.original20()==held_original);
  assert(!relay.live(33000000));
  // A map gap withdraws every correction/snapshot while preserving path,
  // train, physical synchronization and publication monotonicity.
  assert(relay.withdraw_time()&&!relay.withdraw_time());
  assert(relay.valid&&!relay.ready(33000000)&&!relay.sent[0].publication);
  uint8_t standby[190];assert(relay.packet(standby,33000000,group));
  assert(!rc7_decode(&p,standby,190,&relay.path,&group)&&!p.count&&p.train==train&&p.publication==4);
  auto recovered=next;recovered.tick=34000100;recovered.epoch=1700005000;
  assert(relay.input(root,origin,nullptr,recovered,34000000,1,34000100,0,100,200,group));
  assert(relay.path.node[1].train==train&&relay.publication==4&&!relay.ready(34000100));
  assert(!relay.selected(second,2,13,21600000,34000100,group)); // No revived pre-gap snapshot.
  auto idle=relay;const auto prior_path=idle.path;
  assert(idle.retire_publication()&&idle.live(34000100)&&!idle.ready(34000100));
  assert(idle.map.tick==relay.map.tick&&idle.original20==relay.original20&&idle.phase.original20()==relay.phase.original20());
  assert(idle.path.node[1].train==train+1&&!idle.publication&&!idle.sent[0].publication);
  assert(!rc7_path_same(&idle.path,&prior_path)&&!idle.selected(standby,4,12,34000100,34000100,group));
  uint8_t restarted[190];assert(idle.packet(restarted,34400000,group));
  assert(!rc7_decode(&p,restarted,190,&idle.path,&group)&&!p.count&&p.train==train+1&&p.publication==1);
  assert(idle.selected(restarted,5,12,34400000,34400800,group)&&idle.ready(34400000));
  assert(!idle.live(44000000)); // Train retirement never rebases upstream age.
  // RC1 may append RC2, while RC2 and a repeated identity cannot publish.
  Rc7RelayEstimate second_relay;
  assert(second_relay.input(relay.path,origin,relay.proof,recovered,34000000,1,34000100,1000,300,400,group));
  assert(second_relay.path.depth==2&&second_relay.path.node[2].slot==2);
  Rc7RelayEstimate third_relay;
  assert(!third_relay.input(second_relay.path,origin,relay.proof,recovered,34000000,1,34000100,0,500,600,group));
  assert(!third_relay.input(relay.path,origin,relay.proof,recovered,34000000,1,34000100,0,100,600,group));
  root.node[0].boot=23;auto changed=origin;changed.boot=23;
  assert(relay.input(root,changed,nullptr,recovered,34000001,1,34000100,0,100,200,group));
  assert(relay.path.node[1].train==train+1&&!relay.publication&&!relay.sent[0].publication);
  assert(!relay.selected(first,1,12,34000100,34000100,group));
  const auto placement_train=relay.path.node[1].train;
  assert(relay.select_slot(1)&&relay.valid&&relay.path.node[1].train==placement_train&&!relay.publication);
  assert(relay.select_slot(2)&&!relay.ready(34000100));
  assert(relay.input(root,changed,nullptr,recovered,34000002,1,34000100,0,100,200,group));
  assert(relay.path.node[1].slot==2&&relay.path.node[1].train==train+2);
  relay.fence();assert(!relay.ready(34000100)&&!relay.live(34000100));
  std::printf("PASS RC7 estimated functional server -> actual client codec match; UNKNOWN precision; renewal, stale-source, RC2, loop and boot fences; state=%zuB\n",sizeof relay);
}
