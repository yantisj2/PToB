/* Copyright 2026 Jonathan Yantis. SPDX-License-Identifier: MIT.
 * Only synthetic keys, epochs and targets. No real device input here. */
#include "bridge_permit.h"
#include <assert.h>
#include <stdio.h>
#if defined(__ZEPHYR__) || defined(NDEBUG)
#error Host assertions required
#endif
int main(void){
    const struct r2_group_config test={.id=1,.epoch=1,.psk={99}};
    uint64_t now=SHADOW_HZ*10;
    struct shadow_map m={.count=18,.tick=now-1000,.tai=1800000000000000000ULL,.peer=4,.epoch=5};
    uint32_t bound=0;bool continuous=true;
    uint8_t w[88]="GM01";
    r2_group_put(w+4,1,8);r2_group_put(w+12,2,8);r2_group_put(w+20,3,8);
    r2_group_put(w+28,4,8);r2_group_put(w+36,5,4);r2_group_put(w+40,now,8);
    r2_group_put(w+48,40000,4);r2_group_put(w+52,37,4);
    assert(!bridge_permit(w,&test,&m,now,1,2,3,true,&bound,&continuous));
    assert(!r2_group_mac(w+56,&test,"PTOBOP01",w,56));
    assert(bridge_permit(w,&test,&m,now,1,2,3,true,&bound,&continuous)&&bound==40000&&!continuous);
    for(unsigned i=0;i<72;i++){
        w[i]^=1;
        assert(!bridge_permit(w,&test,&m,now,1,2,3,true,&bound,&continuous));
        w[i]^=1;
    }
    assert(!bridge_permit(w,&test,&m,now,1,2,3,false,&bound,&continuous));
    assert(!bridge_permit(w,&test,&m,now,1,3,3,true,&bound,&continuous));
    assert(!bridge_permit(w,&test,&m,now,1,2,4,true,&bound,&continuous));
    assert(!bridge_permit(w,&test,&m,now+SHADOW_TTL,1,2,3,true,&bound,&continuous));
    w[3]='2';
    assert(!bridge_permit(w,&test,&m,now,1,2,3,true,&bound,&continuous));
    assert(!r2_group_mac(w+56,&test,"PTOBOP01",w,56));
    assert(bridge_permit(w,&test,&m,now,1,2,3,true,&bound,&continuous)&&continuous);
    assert(!bridge_permit(w,&test,&m,now,1,2,3,false,&bound,&continuous));
    assert(!bridge_permit(w,&test,&m,now+SHADOW_TTL,1,2,3,true,&bound,&continuous));
    for(unsigned n=0;n<3;n++){
        r2_group_put(w+48,n==0?0:n==1?50001:40000,4);
        if(n==2)r2_group_put(w+40,now-5*SHADOW_HZ,8);
        assert(!r2_group_mac(w+56,&test,"PTOBOP01",w,56));
        assert(!bridge_permit(w,&test,&m,now,1,2,3,true,&bound,&continuous));
    }
    w[3]='3';
    r2_group_put(w+40,now,8);
    r2_group_put(w+56,6,8);r2_group_put(w+64,7,8);
    assert(!r2_group_mac(w+72,&test,"PTOBOP01",w,72));
    assert(bridge_join(w,&test,&m,now,1,2,3,6,7,true,&bound,&continuous)&&continuous&&bound==40000);
    assert(!bridge_permit(w,&test,&m,now,1,2,3,true,&bound,&continuous));
    assert(!bridge_join(w,&test,&m,now,1,2,3,6,7,false,&bound,&continuous));
    assert(!bridge_join(w,&test,&m,now,1,2,3,1,7,true,&bound,&continuous));
    assert(!bridge_join(w,&test,&m,now,1,2,3,6,8,true,&bound,&continuous));
    assert(!bridge_join(w,&test,&m,now+SHADOW_TTL,1,2,3,6,7,true,&bound,&continuous));
    for(unsigned i=0;i<sizeof w;i++){
        w[i]^=1;
        assert(!bridge_join(w,&test,&m,now,1,2,3,6,7,true,&bound,&continuous));
        w[i]^=1;
    }
    puts("PASS synthetic operator gating, all permit byte mutations, scope, incumbent, quiet, time and bound");
}
