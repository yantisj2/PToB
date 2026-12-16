/* Copyright 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#define MHAT_COMMISSIONED_BUILD 1
#include "gm7_owner.c"
#include "ptp_shadow.h"
#include <assert.h>
#include <stdio.h>

bool mhat_gm_permitted(void) { return false; }

int main(void) {
    struct gm7_owner o = {.identity=81,.boot=97,.serving=true,.now=100000000,
        .scope={.birth=1792800000000000,.founder=81,.term=1,.active=81,
                .boot=97,.timing_epoch=1,.source_gen=3,.capture_gen=4,.train=1}};
    o.peer[0]=(struct gm7_peer){.used=true,.identity=900,.boot=1000,.kind=GM7_STATUS,
        .flags=GM7_ELIGIBLE|GM7_SHADOW|GM7_CAPABLE|GM7_HOT,
        .received={.control_until=o.now+1000000,.control={
          .sender=900,.boot=1000,.sequence=1,.birth_us=o.scope.birth,
          .founder=81,.term=1,.active=81,.active_boot=97,.timing_epoch=1,
          .source_gen=3,.capture_gen=4,.train_gen=1,.shadow_gen=1,
          .priority1=128,.clock_class=2,.accuracy=255,.priority2=128,.variance=65535}}};
    o.source.ptp_shadow = true;
    o.source.physical_ready = o.source.utc_available = true;
    o.source.quality.priority1 = MHAT_GM_PRIORITY;
    o.source.sampled_us = o.now;
    o.source.until_us = o.now + 250000;
    o.source.utc_us = o.scope.birth + 5000000;
    assert(!gm7_can_promote_pps(&o.source));
    struct gm7_source gnss = {.gnss_healthy=true,.pps_healthy=true};
    assert(gm7_can_promote_pps(&gnss));
    assert(MHAT_GM_PRIORITY > o.peer[0].received.control.priority1);
    nominate(&o);
    const uint64_t start = o.now;
    assert(o.quality_better_since == start && !o.yield_ready);
    for (int i=1;i<=30;++i) {
        o.now += 1000000;
        o.source.sampled_us = o.now;
        o.source.until_us = o.now + 250000;
        o.source.utc_us += 1000000;
        o.peer[0].received.control_until = o.now + (i==30 ? 0 : 1000000);
        nominate(&o);
        assert(!o.yield_ready && o.quality_better_since == start);
    }
    struct gm7_owner fresh=o, lost=o;
    fresh.peer[0].received.control_until += 1000000;
    nominate(&fresh);
    assert(fresh.yield_ready);
    fresh.peer[0].flags &= ~GM7_HOT;
    nominate(&fresh);
    assert(!fresh.yield_ready && !fresh.quality_better_since);
    lost.now += 2000000;
    nominate(&lost);
    assert(!lost.yield_ready && !lost.quality_better_since);
    puts("PASS wired takeover, preference dwell, stale, renewed and revoked HOT");
    return 0;
}
