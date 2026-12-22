/* Copyright 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
 * Run production profile transitions against deterministic owner boundaries. */
#include <errno.h>
#include <stdlib.h>
#define RC_LOCAL_MESH 1
#define R2_REPLY_MS 2000
struct r2_identity { const char *silicon; uint64_t boot; };
struct r2_enrollment { struct r2_group_config group; bool rc7_leaf, rc7_exclude_direct_gm; };
struct r2_service_status { int error; bool profile_pending, active, closed; uint64_t profile_incarnation; };
static struct r2_identity physical={"a",91};
static struct r2_enrollment enrollment={.group={.id=101,.epoch=5,.psk={1,2,3}}};
static bool running=true, pending, target, resuming, rx_requested=true, rx_suspended;
static int failure, changes, rc_active=1, close_result, radio_error;
static uint64_t until, incarnation, next_mesh, radio_mesh=101, now=1000, proposal;
static unsigned rebinds, starts, withdrawals, scans, begun;
static bool quiet=true;
static uint64_t now_us(void) { return now; }
#define r2_switch_rc_active() rc_active
#define r2_shadow_normal_withdraw() (++withdrawals)
#define r2_dynamic_service_stop() ((void)0)
#define r2_normal_service_stop() ((void)0)
#define r2_dynamic_service_supervise() ((void)0)
#define r2_normal_service_supervise() ((void)0)
#define r2_dynamic_mesh_request() proposal
#define r2_normal_service_snapshot(s) (*(s)=(struct r2_service_status){.active=true,.profile_incarnation=99})
#define r2_watchdog_enable(v) ((void)0)
#define r2_dynamic_service_close_result() close_result
#define r2_normal_service_close_result() close_result
#define r2_uc_quiescent() quiet
#define r2_ble_rx_policy(v) 0
#define r2_profile_incarnation(boot,n) ((boot)+(n))
#define r2_dynamic_service_parent_target(parent,hop) 0
#define atomic_set(p,v) (*(p)=(v))
#define atomic_clear(p) (*(p)=0)
#define r2_dynamic_service_run(at) (++starts,0)
#define r2_normal_service_resume_gm(boot,n) (++starts,0)
static uint64_t test_parent, gm_proposal, expected_mesh=303;
uint64_t r2_gm7_mesh_request(void) { return gm_proposal; }
void r2_dynamic_mesh_begin(void) { ++begun; }
int r2_platform_discover(struct r2_group_config *g,uint64_t self,bool cold) {
    assert(!cold && self==10 && quiet && !close_result);
    assert(g->id==101); /* Always begin with trust, never the previous observation. */
    if (!scans) g->id=303; /* The second scan returns no reports. */
    ++scans;
    return 0;
}
int r2_gm7_mesh_select(uint64_t mesh) { assert(mesh==expected_mesh); gm_proposal=0; return 0; }
int r2_platform_rebind(const struct r2_group_config *g,uint64_t self) {
    assert(!close_result && quiet && withdrawals && self==10 && g->id!=radio_mesh);
    ++rebinds;
    return radio_error;
}
static int r2_dynamic_service_configure(const struct r2_identity *id,const struct r2_enrollment *e) {
    assert(id->boot!=physical.boot && e->group.id==radio_mesh && e->group.epoch==5);
    proposal=0;
    return 0;
}
#include "profile.inc"
static void profile_tests(void) {
    proposal=202;
    close_result=-EAGAIN;
    r2_service_supervise();
    assert(pending && withdrawals==1 && !starts && !rebinds);
    close_result=0;
    r2_service_supervise();
    assert(!pending && !failure && starts==1 && begun==1 && incarnation==92);
    assert(radio_mesh==202 && enrollment.group.id==101);
    assert(!transition(false,now/1000));
    r2_service_supervise();
    assert(scans==1 && radio_mesh==303 && resuming && !rc_active);
    r2_service_supervise();
    assert(!pending && changes==2 && !failure);
    /* A fresh GM restart misses G1. Retire the earlier 303 selection,
     * then accept a late authenticated discovery through the same drain. */
    expected_mesh=101;
    assert(!transition(false,now/1000));
    r2_service_supervise();
    assert(scans==2 && radio_mesh==101 && resuming && !rc_active);
    r2_service_supervise();
    assert(!pending && changes==3 && !failure && !next_mesh);
    expected_mesh=gm_proposal=404;
    close_result=-EAGAIN;
    r2_service_supervise();
    assert(pending && !target && starts==3 && radio_mesh==101);
    close_result=0;
    r2_service_supervise();
    assert(resuming && scans==2 && radio_mesh==404 && enrollment.group.id==101);
    r2_service_supervise();
    assert(!pending && !failure && changes==4 && !rc_active);
    assert(!transition(true,now/1000));
    quiet=false;
    r2_service_supervise();
    assert(failure==-EBUSY && rebinds==4 && starts==4);
    failure=0; quiet=true;
    assert(!transition(true,now/1000));
    now=until;
    r2_service_supervise();
    assert(failure==-ETIMEDOUT && rebinds==4 && starts==4);
    failure=0; radio_error=-EIO;
    assert(!transition(true,now/1000));
    r2_service_supervise();
    assert(failure==-EIO && rebinds==5 && starts==4 && radio_mesh==404);
}
