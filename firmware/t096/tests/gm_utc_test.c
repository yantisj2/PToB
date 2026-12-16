/* Actual production source/legacy JOIN/origin paths; synthetic UTC is unqualified. */
#include "precision.h"
#include "group_admission.h"
#include "radio_service.h"
#include "group_precision.h"
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
static struct r2_join_exchange exchange;
static bool gm7_server_only;
static struct r2_gm7_admission_source gm7_source;
static struct r2_group_client timing_context,coarse_context,client;
static struct r2_local_demand demand;
static uint64_t sequence;
static bool poor_direct,received_request,relay_allowed,relay_ready;
static struct r2_radio_precision precision;
static struct r2_relay_origin generic_origin;
static uint64_t generic_frame=1,updated_at;
static uint8_t generic_proof[32];
static struct r2_enrollment enrollment;
static unsigned own;
static uint32_t publication,train=1,last_published_capture;
static struct r2_radio_scope active_scope;
struct pt_output {uint8_t payload[190];size_t length;uint64_t payload_until;uint32_t payload_sequence;};
#include "gm_utc_under_test.h"
#include "rc_dynamic.h"
/* Exercise the signed GR3 adapter and the RC7 pending-original matcher.
 * Neither a new carrier nor its later expiry can extend the original. */
static void grant_boundary(unsigned repeat){
 struct rc7_receiver receiver={0};
 struct rc7_path path={.source_epoch=7,.node={{.id=100,.boot=500,.train=1,.epoch=1}}};
 struct rc5_admission admission={.parent_boot=500,.root_boot=500,.root_epoch=7,
  .parent_train=1,.parent_epoch=1,.now_tick=16000000,
  .root_lo_ns=999900000,.root_hi_ns=1000100000,.root_expires_ns=2400000000};
 assert(rc7_bind(&receiver,&path,200,true,1,&admission));
 struct r2_radio_precision gm={0};
 r2_radio_precision_scope(&gm,(struct r2_radio_scope){.boot=500,.source_epoch=7,
   .publication_epoch=1,.gm=true,.until_us=10000000},1);
 uint64_t previous_expiry=0;
 unsigned renewals=0;
 uint64_t deadlines[64]={0};
 uint32_t publications[64]={0};
 struct r2_relay_packet prepared={0};
 bool covered[64]={0};
 for(unsigned i=0;i<64;i++){
  uint64_t ns=1000000000ULL+62500000ULL*i,tick=(ns+1000000)*2/125;
  struct r2_precision_packet p={.boot=500,.source_epoch=7,.train=1,
   .publication=i+1,.capture_epoch=1,.created_ns=ns,.count=gm.sent_count,
   .expires_ns=2400000000ULL+1000000000ULL*(i/16)};
  memcpy(p.correction,gm.sent,sizeof p.correction);
  uint8_t ad[190];
  struct r2_relay_packet q;
  assert(!generic_encode(ad,&p));
  assert(!r2_group_relay_decode3(&q,ad,sizeof ad,&enrollment.group,enrollment.identity));
  assert((q.count!=0)==(i!=0));
  if(previous_expiry&&previous_expiry!=q.origin.expires_ns){
   assert((i%16==1 || (repeat && i%16==2))&&q.origin.created_ns==ns-(i%16)*62500000);
   assert(q.origin.expires_ns==p.expires_ns+250000000);
   assert(gm.sent[0].expires_ns==previous_expiry);
   renewals++;
  }
  previous_expiry=q.origin.expires_ns;
  /* Simulate the controller using the preceding prepared buffer. Slot
   * 15 followed by 16 also models two consecutive delayed updates. */
  bool stale=repeat && i==repeat;
  struct r2_relay_packet current=q;
  if(stale || (repeat==15 && i==16))q=prepared;
  prepared=current;
  for(unsigned j=0;j<q.count;j++){
   unsigned k=q.correction[j].event;
   assert(k<i && i-k<=3);
   if(i-k<=2)covered[k]=true;
  }
  if(i>=2 && !covered[i-2]){
   fprintf(stderr,"missing corrected event %u (delayed slot %u)\n",i-2,repeat);
   assert(covered[i-2]);
  }
  struct rc7_packet packet={.origin={.root=100,.boot=500,.epoch=7,
   .issued=q.origin.created_ns,.expires=q.origin.expires_ns,.frame=q.origin.frame_ns},
   .sender=100,.boot=500,.train=1,.epoch=1,.publication=q.route.publication,.count=q.count};
  assert(!rc7_origin_sign(packet.proof,&packet.origin,&enrollment.group));
  for(unsigned j=0;j<q.count;j++){
   const struct r2_relay_correction *c=&q.correction[j];
   packet.correction[j]=(struct rc5_correction){.publication=c->publication,
    .event=c->event,.channel=c->channel,.generation=c->generation,
    .tx_ns=c->ticks*125/2,.bound=RC5_UNKNOWN};
  }
  bool accepted=rc7_receive(&receiver,&packet,tick,i,5,tick+16000);
  assert(accepted==(i!=0 && !stale));
  if(accepted){
   unsigned k=receiver.clock.reference.event;
   assert(k==i-((repeat==15 && i==16)?2u:1u));
   assert(receiver.clock.reference.origin.expires==deadlines[k] &&
          receiver.clock.reference.publication==publications[k]);
  }
  struct r2_precision_packet original=p;
  original.created_ns=q.origin.created_ns;
  original.expires_ns=q.origin.expires_ns;
  original.publication=q.route.publication;
  original.count=q.count;
  for(unsigned j=0;j<q.count;j++)original.correction[j].ticks=q.correction[j].ticks;
  deadlines[i]=original.expires_ns;
  publications[i]=original.publication;
  assert(r2_radio_precision_tx(&gm,&original,(struct r2_capture){tick,1,R2_CAPTURE_RADIO},
    i,5,ns+1000000,i/16+1,p.expires_ns,ns/1000+1000));
  if(stale && i==17){
   /* Same old PDU after the new grant is prepared. Short source
    * coverage or a different origin must not qualify this event.
    * The preceding original still has its own independent witness. */
   struct r2_precision_packet next=p;
   next.created_ns+=62500000;
   next.publication++;
   memcpy(next.correction,gm.sent,sizeof next.correction);
   for(unsigned fault=0;fault<5;fault++){
    struct r2_precision_packet other=original;
    if(fault==1)other.boot++;
    if(fault==2)other.source_epoch++;
    if(fault==3)other.utc_offset_ns++;
    overlap_capture(&other,p.expires_ns-(fault==0),gm.sent[0].ticks+(fault==4));
    assert(!generic_encode(ad,&next));
    assert(!r2_group_relay_decode3(&q,ad,sizeof ad,&enrollment.group,enrollment.identity));
    assert(q.count==1 && q.correction[0].event==16);
    rollover.capture[0]=rollover.capture[1];
   }
  }
  overlap_capture(&original,p.expires_ns,gm.sent[0].ticks);
 }
 assert(renewals==3&&receiver.clock.accepted==(repeat?62u:63u));
 generic_origin=(struct r2_relay_origin){0};
 printf("GR3 delay case %u passed with %u pairs and three renewals\n",repeat,(unsigned)receiver.clock.accepted);
}
static void grant_fallback(void){
 /* A retry, missing capture, prior source deadline or scope change cannot
  * authorize the overlap. A restriction takes effect on this publication. */
 for(unsigned failure=0;failure<6;failure++){
  uint8_t ad[190];
  struct r2_relay_packet q;
  struct r2_precision_packet p={.boot=500,.source_epoch=7,.train=1,
   .publication=1,.capture_epoch=1,.created_ns=1000000000,.expires_ns=2400000000};
  generic_origin=(struct r2_relay_origin){0};
  assert(!generic_encode(ad,&p));
  p.created_ns=2000000000;
  p.expires_ns=3400000000;
  p.publication=2;
  p.count=1;
  p.correction[0]=(struct r2_precise_correction){1,1,5,31000000,1,2400000000};
  assert(!generic_encode(ad,&p)&&overlap_start==p.created_ns);
  struct r2_precision_packet original=p;
  original.created_ns=generic_origin.created_ns;
  original.expires_ns=generic_origin.expires_ns;
  if(failure!=0)overlap_capture(&original,failure==1?2400000000:p.expires_ns,32001000);
  p.publication=3;
  p.created_ns+=62500000;
  p.correction[0]=(struct r2_precise_correction){failure==2?1:2,2,5,
    failure==3?31999999:32001000,1,original.expires_ns};
  if(failure==4)p.source_epoch++;
  if(failure==5)p.expires_ns=2300000000;
  assert(!generic_encode(ad,&p)&&!overlap_start);
  assert(!r2_group_relay_decode3(&q,ad,sizeof ad,&enrollment.group,enrollment.identity));
  if(failure==5){
   assert(q.origin.created_ns==original.created_ns&&q.origin.expires_ns==2550000000);
  }else assert(!q.count&&q.origin.created_ns==p.created_ns);
 }
 generic_origin=(struct r2_relay_origin){0};
}
int main(void){
 struct r2_source_clock s;struct r2_pps_precision p;
 r2_source_clock_init(&s);r2_pps_precision_init(&p);
 struct r2_clock c;r2_clock_init(&c,0,R2_ASSOC_UNKNOWN);
 const int64_t base=INT64_C(1791504000000000000);uint64_t last_origin=0;unsigned renewals=0;
 enrollment.group=(struct r2_group_config){.id=7,.epoch=2,.psk={1,2,3}};
 exchange=(struct r2_join_exchange){.server=true,.peer=200,.peer_boot=600,.nonce=12,.remote_nonce=13};
 enrollment.identity[0]=100;enrollment.identity[1]=200;
 grant_boundary(0);
 for(unsigned i=14;i<=19;i++)grant_boundary(i);
 grant_fallback();
 struct r2_capture at={0};int64_t utc=0;uint64_t ns=0,gen=0;
 for(unsigned sec=0;sec<40;sec++){
  uint64_t tick=100+(uint64_t)sec*16000000;
  assert(r2_pps_precision_add(&p,(struct r2_capture){tick,1,R2_CAPTURE_PPS}));
  at=(struct r2_capture){tick+80000,1,R2_CAPTURE_NOW};
  if(!p.rate_valid)continue;
  assert(r2_source_clock_publish(&s,&p,at));assert(r2_source_clock_read(&s,at,&ns,&gen));
  int64_t jitter=sec==1?0:sec%2?40000000:-40000000;
  assert(r2_source_utc_bind(&s,at,base+(int64_t)ns+jitter,c.view.source_epoch,R2_ASSOC_UNKNOWN)==1);
  assert(s.utc_offset_ns==base&&s.utc_association==R2_ASSOC_UNKNOWN);
  assert(r2_source_utc_read(&s,at,c.view.source_epoch,&utc)&&utc==base+(int64_t)ns);
  uint64_t now=(uint64_t)sec*1000000+5000;
  c.view.valid=c.view.fix_active=c.view.pps_present=true;c.last_rmc=c.last_pps=(int64_t)now-5000;
  c.last_rmc_utc=(base+(int64_t)ns+jitter)/1000-5000;
  c.translated_epoch=c.view.source_epoch;c.translated_utc_us=utc/1000;c.translated_at_us=(int64_t)now;
  struct r2_network n={.relative_source=true,.identity=100,.boot=500,.root_boot=500,.self=0,.choice=0,.count=2,.ready=true,.name="UTC test",.publication=1,.map_bound_us=40000};
  n.view=local_source(&n,&c,now);n.service_until=n.view.valid_until_us;
  assert(n.view.available&&n.view.relative_ready&&!n.view.qualified);
  assert(n.service_until==(uint64_t)c.last_pps+R2_PPS_FRESH_US);
  struct r2_join_record join=message(&n,R2_JOIN_ACCEPT,now);
  assert(join.source_flags==1&&join.utc_us==(uint64_t)utc/1000);
  struct r2_join_time anchor;assert(r2_group_join_time(&anchor,&join,now-10000,now+10000,40000));
  assert(anchor.until<n.service_until&&anchor.utc_us==join.utc_us+10000);
  active_scope=(struct r2_radio_scope){.boot=500,.source_epoch=1234567,.local_source_epoch=c.view.source_epoch,.until_us=n.service_until,.gm=true};
  struct pt_output out={0};assert(!prepare_data(&s,at,now,&out));assert(out.length==190);
  struct r2_relay_packet decoded;assert(!r2_group_relay_decode3(&decoded,out.payload,out.length,&enrollment.group,enrollment.identity));
  assert(decoded.origin.utc_offset_ns==base&&decoded.origin.source_epoch==1234567);
  if(decoded.origin.created_ns!=last_origin){++renewals;last_origin=decoded.origin.created_ns;}
  /* Retries and fresh JOIN do not modify the authenticated offset. */
  assert(!prepare_data(&s,at,now,&out));assert(generic_origin.utc_offset_ns==base);
 }
 assert(renewals>=19);
 uint32_t old=c.view.source_epoch;int64_t offset=s.utc_offset_ns;
 assert(r2_source_utc_bind(&s,at,-1,old,R2_ASSOC_UNKNOWN)==0&&s.utc_offset_ns==offset);
 assert(!r2_source_utc_read(&s,(struct r2_capture){p.last+24000000,1,R2_CAPTURE_NOW},old,&utc));
 assert(!r2_source_utc_read(&s,(struct r2_capture){at.tick,2,R2_CAPTURE_NOW},old,&utc));
 assert(r2_source_utc_bind(&s,at,base+(int64_t)ns+750000000,old,R2_ASSOC_UNKNOWN)==1&&s.utc_offset_ns==offset);
 assert(r2_source_utc_bind(&s,at,base+(int64_t)ns+2000000000,old,R2_ASSOC_UNKNOWN)==1&&s.utc_offset_ns==offset);
 assert(r2_source_utc_bind(&s,at,base+(int64_t)ns+2000000001,old,R2_ASSOC_UNKNOWN)==-1);
 assert(!r2_source_utc_read(&s,at,old,&utc));r2_clock_source_fence(&c);assert(c.view.source_epoch==old+1);
 assert(r2_source_utc_bind(&s,at,base+(int64_t)ns+2100000000,c.view.source_epoch,R2_ASSOC_UNKNOWN)==1);
 assert(!r2_source_utc_read(&s,at,old,&utc));
 struct pt_output fenced={0};assert(prepare_data(&s,at,40005000,&fenced)==-ESTALE);
 assert(r2_source_utc_bind(&s,at,base+(int64_t)ns+2100000000,c.view.source_epoch,R2_ASSOC_PRECEDING_UTC_SECOND)==-1);
 r2_clock_source_fence(&c);
 assert(r2_source_utc_bind(&s,at,base+(int64_t)ns,c.view.source_epoch,R2_ASSOC_UNKNOWN)==1);
 /* Restart within the SAME hardware epoch resets relative zero, not identity. */
 r2_source_clock_invalidate(&s);assert(!s.utc_bound);
 assert(r2_pps_precision_add(&p,(struct r2_capture){p.last+16000000,1,R2_CAPTURE_PPS}));
 at=(struct r2_capture){p.last+80000,1,R2_CAPTURE_NOW};assert(r2_source_clock_publish(&s,&p,at));
 assert(r2_source_clock_read(&s,at,&ns,&gen)&&ns==5000000);
 assert(r2_source_utc_bind(&s,at,base+(int64_t)ns,c.view.source_epoch,R2_ASSOC_UNKNOWN)==-1);
 old=c.view.source_epoch;r2_clock_source_fence(&c);
 assert(r2_source_utc_bind(&s,at,base+(int64_t)ns,c.view.source_epoch,R2_ASSOC_UNKNOWN)==1);
 assert(!r2_source_utc_read(&s,at,old,&utc));
 /* Epoch exhaustion cannot silently reuse an interpretation. */
 c.view.source_epoch=UINT32_MAX;r2_clock_source_fence(&c);assert(c.fatal&&c.translated_epoch==0);
 puts("PASS 39 map revisions, >=19 signed origin renewals/retries, coherent legacy JOIN, unknown association, exact expiry, contradiction/association/same-capture restart fences");
}
