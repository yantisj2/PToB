/* Copyright(c)2026 Jonathan Yantis. SPDX-License-Identifier: MIT
 * Actual source/owner/cycle/reservation; fake public HAL/kernel/RF only. */
#define main historical_service_cases
#include "gm7_service_test.c"
#undef main

static void re_election_setup(bool retained) {
  setup(false);
  memset(&fake_timing, 0, sizeof fake_timing);
  primary_frame = diag_frame = status_cycle = UINT64_MAX;
  phase_known = false;
  last_phase = last_enclosure = 0;
  if (retained) {
    owner.scope = (struct gm7_scope){.birth = UINT64_C(1792800000000000),
                                     .founder = 99, .term = 4,
                                     .active = 99, .boot = 77,
                                     .timing_epoch = 8, .source_gen = 8,
                                     .capture_gen = 4, .train = 8};
    owner.selected = (struct gm7_control){.birth_us = owner.scope.birth,
                                           .founder = 99, .term = 4,
                                           .active = 99, .active_boot = 77};
    owner.selected_contact = 30000000;
  }
  tick_to(66020000);
  healthy_input();
}
static void current_peer(bool incumbent) {
  struct gm7_peer *p = &owner.peer[0];
  p->used = true;
  p->identity = incumbent ? 99 : 1;
  p->boot = 77;
  p->kind = incumbent ? GM7_ANNOUNCE : GM7_STATUS;
  p->flags = GM7_ELIGIBLE | GM7_CAPABLE;
  p->received = (struct gm7_peer_control){
      .control_until=fake_hf+2000000,
      .control=owner.selected};
  struct gm7_control *c=&p->received.control;
  c->sequence=1;c->max_age_us=2000010;
  c->timing_epoch=8;
  c->sender = p->identity;
  c->boot = p->boot;
  c->source_gen = 8;
  c->capture_gen = 4;
  c->train_gen = 8;
  c->sent_mono_us = fake_hf - 10;
  c->sent_utc_us = UINT64_C(1792800000000000) + fake_hf - 10;
  c->priority1 = c->priority2 = 128;
  c->clock_class = 2;
  c->accuracy = 255;
  c->variance = 65535;
}
static unsigned roster_updates;
void r2_radio_service_roster(const struct r2_enrollment *path) {
  assert(path->group.id==group.id && path->identity[0]==identity && !path->identity[1]);
  ++roster_updates;
}
void r2_relay_service_roster(const struct r2_enrollment *path) {
  r2_radio_service_roster(path);
}
static void missed_scan(void) {
  re_election_setup(false);
  owner.quiet=false;
  struct r2_group_config other=group;
  other.id++;
  struct gm7_packet p={.group=other.id,.key_epoch=other.epoch,
      .kind=GM7_ANNOUNCE,.flags=GM7_ELIGIBLE,
      .body.control={.sender=99,.active=99,.boot=77,.active_boot=77,
          .birth_us=UINT64_C(1792800000000000),.founder=99,.term=1,
          .timing_epoch=8,.source_gen=8,.capture_gen=4,.train_gen=8,
          .sequence=1,.sent_mono_us=fake_hf-10000,
          .sent_utc_us=UINT64_C(1792800000000000)+fake_hf-10000,
          .max_age_us=2750000,.source_valid_us=1500000,.clock_class=2}};
  fake_rx_count=1;
  fake_rx[0]=(struct r2_gm7_rx){.raw=(uint32_t)((fake_hf-10)*16),
                              .epoch=4,.length=GM7_CONTROL_BYTES+4};
  assert(!gm7_ad_encode(fake_rx[0].ad,sizeof fake_rx[0].ad,&p,&other));
  cycle(&service_work);
  assert(r2_gm7_mesh_request()==other.id && group.id!=other.id);
  assert(!owner.selected_until && !owner.scope.active && !fake_join.serving);
  assert(r2_gm7_mesh_select(other.id)==-EBUSY && !roster_updates);
  r2_service_stop();
  assert(!r2_gm7_mesh_request());
  fake_ble_closed=fake_pt_closed=fake_relay_closed=true;
  /* The fake controller completes its final cancellation. */
  memset(fake_native_live,0,sizeof fake_native_live);
  assert(!r2_gm7_mesh_select(other.id) && roster_updates==2 && group.id==other.id);
  puts("PASS missed startup scan, late authenticated GM7 discovery and closed-owner rebind");
}
int main(void) {
  re_election_setup(false);
  cycle(&service_work);
  assert(owner.reserved && fake_native_live[GM7_PRIMARY]);
  finish(GM7_PRIMARY, true, true);
  assert(owner.serving && owner.scope.active == identity);
  puts("PASS initial start without retained root");

  re_election_setup(true);
  cycle(&service_work);
  assert(owner.eligible && owner.initial_due && owner.reserved &&
         fake_native_live[GM7_PRIMARY] && !owner.serving &&
         diagnostic.reservation_stage == RESERVE_NATIVE);
  assert(phase_known && last_enclosure == 100);
  finish(GM7_PRIMARY, true, true);
  assert(owner.serving && !owner.reserved && owner.scope.active == identity &&
         owner.scope.birth == UINT64_C(1792800000000000) &&
         owner.scope.founder == 99 && owner.scope.term == 5);
  puts("PASS expired remote root/no delivered map: actual first ANN completes "
       "local re-election and inherits original lineage/next term");

  re_election_setup(true);
  current_peer(true);
  cycle(&service_work);
  assert(owner.eligible && !owner.initial_due && !owner.reserved &&
         !owner.serving && !fake_native_live[GM7_PRIMARY]);
  puts("PASS live incumbent prevents local initial election");

  re_election_setup(true);
  current_peer(false);
  cycle(&service_work);
  assert(owner.eligible && !owner.initial_due && !owner.reserved &&
         !fake_native_live[GM7_PRIMARY]);
  puts("PASS better current eligible candidate retains election rank");

  re_election_setup(true);
  owner.quiet = false;
  owner.selected_contact = fake_hf - 1000000;
  cycle(&service_work);
  assert(!owner.initial_due && !owner.reserved && !fake_native_live[GM7_PRIMARY]);
  puts("PASS original quiet/backoff must elapse");

  re_election_setup(true);
  input.view.fix_active = false;
  cycle(&service_work);
  assert(!owner.eligible && !owner.initial_due && !owner.reserved &&
         !fake_native_live[GM7_PRIMARY]);
  puts("PASS missing independent local GNSS never starts");

  re_election_setup(true);
  r2_source_clock_invalidate(&functional_source);
  input.translated_epoch = 3;
  input.translated_utc_us = INT64_C(1792800000000000) + fake_hf;
  input.translated_at_us = (int64_t)fake_kernel;
  cycle(&service_work);
  assert(owner.eligible && !owner.source.physical_ready && !owner.initial_due &&
         !owner.reserved && !fake_native_live[GM7_PRIMARY]);
  puts("PASS coarse UTC without physical source map cannot elect");

  re_election_setup(true);
  fake_poll_advance = 1600000;
  cycle(&service_work);
  assert(fake_hf > owner.source.until_us && !owner.reserved &&
         !owner.serving && !fake_native_live[GM7_PRIMARY]);
  puts("PASS blocking elapsed work cannot extend original source horizon");

  /* Existing actual production RF/HOT and negative-copy cases retain their
   * original scopes, native admission/end windows and fixed deadlines. */
  missed_scan();
  prospective_blackout();
  negative_phase_cases();
  puts("PASS existing HOT blackout and bounded negative-phase scheduling");
  return 0;
}
