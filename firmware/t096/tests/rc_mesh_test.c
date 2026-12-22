/* Copyright 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "rc_mesh.h"
#include "group_join.h"
#include <assert.h>
#include <stdio.h>
#include "rc_mesh_profile.h"

int main(void) {
    const struct r2_group_config trust={.epoch=5,.psk={1,2,3}};
    struct r2_group_config a=trust,b=trust;
    a.id=101; b.id=202;
    uint8_t g1[23]={'G','1',1}, addr[16];
    r2_group_put(g1+11,trust.epoch,4);
    r2_group_put(g1+15,9,8);
    for (unsigned i=0;i<2;i++) {
        const struct r2_group_config *g=i?&b:&a;
        r2_group_put(g1+3,g->id,8);
        r2_group_pair_key(addr,g,9,9);
        addr[5]|=0xc0;
        assert(rc_mesh_g1(&trust,g1,sizeof g1,true,addr,10)==g->id);
        assert(!rc_mesh_g1(&trust,g1,22,true,addr,10));
        assert(!rc_mesh_g1(&trust,g1,23,false,addr,10));
        assert(!rc_mesh_g1(&trust,g1,23,true,addr,9));
        g1[11]++;
        assert(!rc_mesh_g1(&trust,g1,23,true,addr,10));
        g1[11]--;
        addr[0]^=1;
        assert(!rc_mesh_g1(&trust,g1,23,true,addr,10));
    }
    struct rc_mesh_trial t={0};
    rc_mesh_offer(&t,a.id,a.id,100,50);
    rc_mesh_offer(&t,a.id,b.id,149,50);
    assert(t.until==150&&!t.request);
    rc_mesh_offer(&t,a.id,a.id,150,50);
    rc_mesh_offer(&t,a.id,b.id,150,50);
    assert(t.request==b.id);
    /* A reboot has no active trial. The first local report can replace A. */
    t=(struct rc_mesh_trial){0};
    rc_mesh_offer(&t,a.id,b.id,1,50);
    assert(t.request==b.id&&!trust.id);
    struct r2_join_record r={.kind=R2_JOIN_REQUEST,.capabilities=3,.control=1,
        .sender=10,.receiver=9,.sender_boot=91,.client_nonce=1,.sequence=1,
        .created_us=100,.name="fixture"}, decoded;
    uint8_t wire[R2_GROUP_JOIN_BYTES];
    assert(!r2_group_join_encode(wire,&r,&a));
    assert(r2_group_join_decode(&decoded,wire,sizeof wire,&b));
    assert(!r2_group_join_encode(wire,&r,&b));
    assert(!r2_group_join_decode(&decoded,wire,sizeof wire,&b));
    struct r2_join_exchange server;
    assert(!r2_group_join_begin(&server,true,9,10,92,2,100));
    assert(!r2_group_join_receive(&server,&decoded,101));
    assert(!server.proved&&!server.accepted);
    profile_tests();
    puts("PASS local mesh discovery, bounded replacement and fresh admission");
}
