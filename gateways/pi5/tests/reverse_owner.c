/* Jonathan Yantis MIT. Offline shared GM7 shadow and JOINv5 checks. */
#include "ptp_rehearsal.h"
#include <assert.h>
#include <stdio.h>
int main(void){
 struct r2_group_config g={.id=1,.epoch=1,.psk={3,4,5}};
 struct gm7_owner o;
 struct gm7_preparation p={0};
 struct shadow_map m={0};
 uint64_t now=16000000,ns=1800000000000000000ULL;
 assert(!gm7_owner_init(&o,&g,7,8,true,now/16));
 for(int i=0;i<525;i++,now+=3200000,ns+=200000000){
  assert(shadow_observe(&m,now,now+500000,ns,2));
  struct gm7_source s=shadow_source(&m,now+500000);
  assert(!gm7_can_promote_pps(&s));
  assert(!s.gnss_healthy&&!s.pps_healthy&&!s.measured_quality&&!s.commissioned_utc_association);
  gm7_owner_update(&o,&s,&p,s.sampled_us);
  assert(!o.serving&&!o.armed&&!o.reserved&&!gm7_owner_output(&o,s.sampled_us));
  assert(o.eligible==(i>=315));
  assert(shadow_join(&g,7,8,s.sampled_us));
 }
 uint64_t n=now/16;
 assert(o.initial_due);
 assert(gm7_owner_reserve(&o,n+1000,n+2000,n)<0);
 assert(gm7_owner_activate(&o,n+1000,n+2000,n)<0);
 assert(!o.serving&&!o.reserved);
 struct gm7_source lost=shadow_source(&m,now+3200000);
 gm7_owner_update(&o,&lost,&p,lost.sampled_us);
 assert(!o.eligible&&!o.initial_due);
 puts("PASS 525 exchanges, 60s dwell, loss, reservation and activation refusal");
}
