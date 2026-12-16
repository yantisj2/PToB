/* Copyright 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
 * Host-only bridge interoperability fixture. No radio, enrollment or transport.
 * Inputs are admitted marker tick, PTP TAI ns and receiver observation tick.
 * The coarse bound, event metadata and client clocks below are synthetic. */
#include "rc_gm_adapter.h"
#include "ptp_rehearsal.h"
#include "bridge_source.h"
#include "bridge_permit.h"
#include <inttypes.h>
#include <assert.h>
#include <stdio.h>
#if defined(__ZEPHYR__) || defined(NDEBUG)
#error Host assertions required
#endif

static const struct r2_group_config group={.id=7,.epoch=1,.psk={42}};
static const uint64_t ids[4]={11};
static const struct rc5_routes routes={.count=2,.node={
    {.id=11,.transmitter=true},{.id=12,.slot=255}}};

static void trial(const struct shadow_map *m,uint64_t tick,uint64_t utc){
    const uint64_t end=m->tick+SHADOW_TTL;
    const uint64_t created=tick*125/2;
    const uint64_t rx=tick+160; /* Simulated 10 us transport */
    assert(tick+1000000<end);
    struct rc5_gm_context ctx={0};
    struct rc5_state state;
    rc5_init(&state,&routes,1);
    assert(shadow_join(&group,11,13,tick/16));
    struct r2_join_record a={.kind=R2_JOIN_ACCEPT,.sender=11,.receiver=12,
        .sender_boot=13,.receiver_boot=14,.client_nonce=15,.server_nonce=16,
        .sequence=2,.created_us=tick/16,.echo_us=tick/16-10,.root=11,.root_boot=13,
        .source_epoch=m->epoch,.publication=m->epoch,.utc_us=utc/1000,
        .remaining_us=(end-tick)/16,.source_flags=1,.name="Offline"};
    uint8_t join[R2_GROUP_JOIN_BYTES];
    assert(r2_group_join_encode(join,&a,&group)); /* No known bound */
    a.source_bound_us=40000; /* Fixture only */
    struct r2_join_record b;
    assert(!r2_group_join_encode(join,&a,&group));
    assert(!r2_group_join_decode(&b,join,sizeof join,&group));
    assert(rc5_gm_accept(&ctx,&b,tick/16-10,rx/16,rx));
    struct r2_relay_packet frame={
        .origin={.relay=1,.boot=13,.source_epoch=m->epoch,.created_ns=created,
            .frame_ns=created,.expires_ns=end*125/2,.utc_offset_ns=(int64_t)(utc-created)},
        .route={.boot=13,.train=m->epoch,.publication=1,.capture_epoch=1,
                .map_generation=m->epoch,.bound_ns=R2_RELAY_BOUND_UNKNOWN}};
    uint8_t proof[32],wire[R2_RELAY_AD_BYTES];
    assert(!r2_group_origin_sign3(proof,&frame.origin,&group,ids));
    struct rc5_packet packet;
    assert(!r2_group_relay_encode3(wire,&frame,proof,&group,ids));
    assert(rc5_gm_packet(&ctx,&state,&packet,wire,sizeof wire,&group,rx));
    assert(!rc5_receive(&state,&packet,rx,65535,5,rx+160));
    assert(!state.reference.valid);
    frame.route.publication=2;
    frame.count=1;
    frame.correction[0]=(struct r2_relay_correction){1,65535,5,tick,m->epoch};
    assert(!r2_group_relay_encode3(wire,&frame,proof,&group,ids));
    uint64_t next=rx+1000000;
    wire[40]^=1;
    assert(!rc5_gm_packet(&ctx,&state,&packet,wire,sizeof wire,&group,next));
    wire[40]^=1;
    assert(rc5_gm_packet(&ctx,&state,&packet,wire,sizeof wire,&group,next));
    struct rc5_state mismatch=state;
    struct rc5_packet wrong=packet;
    wrong.correction[0].channel++;
    assert(!rc5_receive(&mismatch,&wrong,next,0,6,next+160));
    assert(rc5_receive(&state,&packet,next,0,6,next+160));
    assert(state.reference.valid && state.reference.rx==rx);
    assert(state.reference.parent_tx_ns+state.reference.origin.utc_offset==utc);
    assert(state.reference.bound==RC5_UNKNOWN && state.valid_until<end+160);
    assert(!rc5_receive(&state,&packet,next,0,6,next+160));
    assert(!rc5_gm_packet(&ctx,&state,&packet,wire,sizeof wire,&group,rx+RC5_CONTEXT_TICKS));
}

/* The original grant ends 300 ms after the previous edge. Compare two
 * marker cadences with the same 100 ms label delay across a timer wrap.
 * An on-time label for the next edge cannot fill an expired old map. */
static void renewal_margin(unsigned period_ms,unsigned delay_us,bool continuous){
    struct shadow_map m={0};
    struct r2_source_clock source={0};
    uint64_t t=UINT32_MAX-(SHADOW_MIN-1)*SHADOW_HZ/5-16000;
    const uint64_t base=UINT64_C(1800000000000000000);
    struct r2_capture at={0,1,R2_CAPTURE_NOW};
    for(unsigned i=0;i<SHADOW_MIN;i++,t+=SHADOW_HZ/5){
        at.tick=t+320000;
        assert(shadow_observe(&m,t,at.tick,base+t*125/2,1));
        assert(bridge_publish(&source,&m,at)==(i+1==SHADOW_MIN));
    }
    uint64_t until=m.tick+SHADOW_TTL;
    t=m.tick+period_ms*16000;
    at.tick=t+delay_us*16;
    assert((at.tick<until)==continuous);
    assert(shadow_observe(&m,t,at.tick,base+t*125/2,1));
    assert(bridge_publish(&source,&m,at)==continuous);
    int64_t utc;
    assert(r2_source_utc_read(&source,at,m.epoch,&utc)==continuous);
    at.tick=t+SHADOW_TTL;
    assert(!r2_source_utc_read(&source,at,m.epoch,&utc));
}

int main(void){
    renewal_margin(200,99999,true);
    renewal_margin(200,100000,false);
    renewal_margin(140,100000,true);
    renewal_margin(140,124999,true);
    assert(bridge_phase_slew(0)==0);
    assert(bridge_phase_slew(2000)==2000 && bridge_phase_slew(2001)==2005);
    assert(bridge_phase_slew(10000)==42000);
    for(int64_t e=1;e<=50000;e++){
        int64_t rate=bridge_phase_slew(e);
        assert(rate>0 && rate<=5*e && bridge_phase_slew(-e)==-rate);
    }
    uint64_t edge,tai,tick,utc;
    unsigned labels=0,pairs=0;
    struct r2_source_clock source={0};
    uint64_t worst=0;
    struct r2_capture previous={0};
    int64_t previous_utc=0;
    struct shadow_map m={0};
    while(scanf("%" SCNu64 " %" SCNu64 " %" SCNu64,&edge,&tai,&tick)==3){
        ++labels;
        assert(shadow_observe(&m,edge,tick,tai,1));
        struct r2_capture now={tick,1,R2_CAPTURE_NOW};
        bool ready=shadow_utc(&m,tick,&utc);
        assert(bridge_publish(&source,&m,now)==ready);
        if(!ready){previous.tick=0;continue;}
        int64_t projected;
        if(previous.tick){
            assert(r2_source_utc_read(&source,previous,m.epoch,&projected));
            assert(projected==previous_utc);
        }
        assert(r2_source_utc_read(&source,now,m.epoch,&projected));
        previous=now;previous_utc=projected;
        uint64_t error=projected>(int64_t)utc?(uint64_t)projected-utc:utc-(uint64_t)projected;
        if(error>worst)worst=error;
        assert(error<=50000&&!source.utc_association);
        now.tick=edge+SHADOW_TTL;
        assert(!r2_source_utc_read(&source,now,m.epoch,&projected));
        trial(&m,tick,(uint64_t)previous_utc);
        ++pairs;
        assert(!shadow_utc(&m,edge+SHADOW_TTL,&utc));
    }
    assert(feof(stdin)&&pairs);
    printf("Native clock replay peak difference %" PRIu64 " ns (internal)\n",worst);
    printf("PASS %u labels, %u epochs, %u independent simulated client pairs\n",labels,m.epoch,pairs);
}
