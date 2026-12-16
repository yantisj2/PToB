/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT. */
#define main shared_selector_fixture
#include "rc_startup_selection_test.c"
#undef main

static void check_marginal_handoff(void) {
  bind(true);
  sample(10, false);
  CHECK(parent_locked && upstream_usable);
  fake_now += RC_SEARCH_RELAY_MARGINAL_US;
  stream_sample.unstable = true;
  upstream_bad_since = fake_now - RC_SEARCH_RELAY_MARGINAL_US + RC_SEARCH_COLLECT_US;
  parent_usable_at = fake_now;
  struct rc_stream_row *current = rc_stream_find(&stream_history, 11, true, fake_now);
  CHECK(current);
  current->usable = current->delivery = 750;

  const uint64_t decision_at = fake_now + RC_SEARCH_COLLECT_US;
  CHECK(!parent_mobile_handoff(decision_at - 1, true));
  CHECK(parent_mobile_handoff(decision_at, true));
  candidate_since = fake_now;
  seen(11, true, true, -82, fake_now);
  seen(22, true, true, -79, fake_now);
  collect(fake_now);
  CHECK(!choose(decision_at)); /* Similar link quality keeps the incumbent. */

  fake_now = decision_at;
  prefer_rc1 = true;
  candidate_since = fake_now;
  seen(11, true, true, -82, fake_now);
  seen(33, true, true, -68, fake_now);
  bt_addr_le_t address = {{0}};
  candidate_seen(&address, 55, true, false, 2, -50, fake_now);
  collect(fake_now);
  CHECK(choose(fake_now + RC_SEARCH_COLLECT_US) == 33); /* Only the active better relay qualifies. */
  stream_sample.unstable = false;
  upstream_bad_since = 0;
  CHECK(!parent_mobile_search(fake_now + RC_SEARCH_COLLECT_US));
  CHECK(!choose(fake_now + RC_SEARCH_COLLECT_US));

  bind(true);
  sample(10, false);
  parent_synced = false;
  delivery_tick(fake_now, fake_now);
  const uint64_t outage_at = upstream_bad_since;
  CHECK(outage_at == fake_now);
  fake_now += 100000;
  parent_synced = true;
  delivery_tick(fake_now, fake_now);
  CHECK(upstream_usable && upstream_bad_since == outage_at);
  sample(10, false);
  CHECK(upstream_usable && !upstream_bad_since);
}

static void check_relay_recovery_window(void) {
  bind(true);
  /* Even a relay that has delivered time for less than a full lock window
   * gets time to repair an isolated sync loss. */
  sample(2, false);
  CHECK(!parent_locked && parent_usable_at && upstream_usable);
  const uint64_t last_worked = parent_usable_at;
  parent_synced = captured = tracking = false;
  delivery_tick(fake_now, fake_now);
  CHECK(!upstream_usable && !parent_mobile_search(last_worked + RC_SEARCH_RELAY_SCAN_US - 1));
  CHECK(parent_mobile_search(last_worked + RC_SEARCH_RELAY_SCAN_US));
  const uint64_t recover = last_worked + RC_SEARCH_RELAY_RECOVER_US;
  CHECK(!parent_mobile_handoff(recover - 1, true));
  CHECK(parent_mobile_handoff(recover, true));
  CHECK(!loss_due(last_worked + RC_STREAM_RELAY_OUTAGE_US - 1));
  CHECK(loss_due(last_worked + RC_STREAM_RELAY_OUTAGE_US));
  fake_now = recover - 1;
  parent_synced = captured = tracking = true;
  delivery_tick(fake_now, fake_now);
  CHECK(upstream_usable && parent_usable_at == fake_now);
  parent_synced = captured = tracking = false;
  delivery_tick(fake_now, fake_now);
  CHECK(!parent_mobile_handoff(recover + 1, true));
  CHECK(!loss_due(last_worked + RC_STREAM_RELAY_OUTAGE_US));
}

static void check_mixed_relay_trace(uint64_t period, uint64_t fade, unsigned floor,
                                    uint64_t expected_handoff) {
  bind(true);
  sample(10, false);
  CHECK(parent_locked && upstream_usable);
  parent_min_hop = floor;
  const uint64_t start = fake_now;
  bt_addr_le_t address = {{0}};
  uint64_t switched = 0;
  for (unsigned i = 1; i <= 48u * 16u; i++) {
    fake_now = start + i * UINT64_C(62500);
    const uint64_t age = fake_now - start;
    tracking = (period ? age % period : age) >= fade;
    if (tracking)
      r2_link_quality_rx(&delivery, 1, (uint16_t)i, fake_now);
    delivery_tick(fake_now, fake_now);
    CHECK(upstream_usable == tracking);
    const bool search = parent_mobile_search(fake_now);
    if (search && !candidate_since)
      candidate_since = fake_now;
    if (!search) {
      candidate_since = 0;
      parent_search = (struct rc_search){0};
    }
    rc_search_observe(&parent_search, search, fake_now);
    candidate_seen(&address, 11, true, true, 2, -72, fake_now);
    candidate_seen(&address, 22, true, true, 1, -42, fake_now);
    CHECK(!loss_due(fake_now)); /* PA may remain up without supplying a map. */
    if (choose(fake_now)==22) {
      switched = age;
      break;
    }
  }
  if (expected_handoff)
    CHECK(switched >= expected_handoff && switched <= expected_handoff + 2000000);
  else
    CHECK(!switched);
}

static void check_loud_rc1_does_not_cycle(void) {
  bt_addr_le_t address = {{0}};
  clear();
  parent_min_hop = 1;
  prefer_rc1 = true;
  fake_now = 1000000;
  const uint64_t selection_at = fake_now + RC_SEARCH_COLLECT_US;
  candidate_seen(&address, 11, true, false, 1, -28, fake_now);
  candidate_seen(&address, 22, true, true, 2, -74, fake_now);
  collect(fake_now);
  CHECK(choose(selection_at)==22);

  candidate_seen(&address, 11, true, true, 1, -28, selection_at);
  struct rc_stream_row *good=rc_stream_obtain(&stream_history,22,true,selection_at);
  good->usable=good->delivery=970;
  good->usable_samples=good->delivery_samples=8;
  CHECK(choose(selection_at)==22);

  select_parent(11,true);
  parent_failure_record(fake_now,6);
  CHECK(rc_stream_blocked(&stream_history,11,true,fake_now+19999999));
  CHECK(!rc_stream_blocked(&stream_history,11,true,fake_now+20000000));
}

#if defined(R2_HT1) && !defined(R2_RC_PROFILE)
static void check_relay_return_after_cooldown(void) {
  clear();
  startup_attempted = true;
  const uint64_t start = UINT64_C(10000000);
  const uint64_t decision = start + RC_SEARCH_COLLECT_US;
  rc_stream_record_failure(&stream_history, 11, true, decision - 4000000, 5u);
  seen(11, true, true, -34, start);
  seen(22, true, true, -62, start);
  collect(start);
  CHECK(choose(decision) == 22); /* The stronger relay must respect cooldown. */

  const uint64_t retry = decision + UINT64_C(1000000);
  seen(11, true, true, -34, retry);
  seen(22, true, true, -62, retry);
  CHECK(choose(retry) == 11); /* Fresh signal can win after the cooldown. */

  seen(11, true, true, -58, retry + RC_SEARCH_LOCATOR_US);
  seen(22, true, true, -62, retry + RC_SEARCH_LOCATOR_US);
  CHECK(choose(retry + RC_SEARCH_LOCATOR_US) == 22); /* A small change is inconclusive. */
}
#endif

static void check_relay_withdrawn_during_search(void) {
  bind(false);
  sample(10, false);
  fake_now += RC_SEARCH_MARGINAL_US;
  upstream_bad_since = fake_now - RC_SEARCH_MARGINAL_US;
  stream_sample.unstable = true;
  parent_usable_at = fake_now;
  struct rc_stream_row *gm = rc_stream_find(&stream_history, 11, false, fake_now);
  CHECK(gm);
  gm->usable = gm->delivery = 650;
  candidate_since = fake_now;
  seen(11, false, false, -95, fake_now);
  seen(22, true, true, -20, fake_now);
  collect_silent(fake_now);
  fake_now += RC_SEARCH_COLLECT_US;
  parent_usable_at = fake_now - 500000; /* GM still delivered during collection. */
  CHECK(parent_mobile_handoff(fake_now, true));
  CHECK(!choose(fake_now));
  candidate_since = fake_now;
  collect(fake_now);
  fake_now += RC_SEARCH_COLLECT_US;
  seen(22, true, true, -20, fake_now);
  CHECK(choose(fake_now) == 22);
}

/* A sub-second fade can arrive while an earlier fade is still inside the
 * eight-second window. An isolated expired sample must not discard the GM. */
static void check_direct_fades(void) {
  bind(false);
  sample(10,false);
  CHECK(parent_locked);
  for (unsigned i=0;i<16*20;i++) {
    fake_now+=62500;
    tracking=(i%32)<27;
    delivery_tick(fake_now,fake_now);
    CHECK(!parent_mobile_handoff(fake_now,parent_mobile_search(fake_now)));
  }
  tracking=false;
  for (unsigned i=0;i<160;i++) {
    fake_now+=62500;
    delivery_tick(fake_now,fake_now);
  }
  CHECK(parent_mobile_handoff(fake_now,parent_mobile_search(fake_now)));
}

/* Fresh signed GM evidence can rescue an admitted but persistently
 * unusable relay. A healthy relay, hop floor or cooldown still wins. */
static void check_stranded_relay(void) {
  bind(true);
  parent_wait(3);
  sample(40,true);
  CHECK(!parent_locked && stream_sample.unstable && !relay_fallback);
  seen(22,false,false,-55,fake_now);
  candidate_find(22,false)->serving=true;
  CHECK(rc_gm_hint_observe(&gm_failover,22,100,1,1,fake_now/1000,fake_now/1000,2000000,false,false));
  CHECK(!parent_failover_candidate(fake_now));
  gm_failover.observed_ms=RC_GM_ROAM_DWELL_MS;
  CHECK(parent_failover_candidate(fake_now));
  parent_min_hop=1;
  CHECK(!parent_failover_candidate(fake_now));
  parent_min_hop=0;
  rc_stream_gm_recovery_failed(&stream_history,22,fake_now);
  CHECK(!parent_failover_candidate(fake_now));
}

#if defined(R2_RC_PROFILE) && !defined(R2_MHAT)
static void check_changed_root(void) {
  bind(true);
  parent_wait(3);
  fake_now=10000000;
  parent_usable_at=fake_now-1499999;
  parent_locked=true;
  upstream_usable=false;
  current_origin.root=11;current_origin.boot=90;
  seen(22,false,false,-55,fake_now);
  candidate_find(22,false)->serving=true;
  CHECK(rc_gm_hint_observe(&gm_failover,22,100,1,1,10000,10000,2000000,false,false));
  CHECK(!parent_failover_candidate(fake_now));
  ++fake_now;
  CHECK(parent_failover_candidate(fake_now));
  current_origin.root=22;current_origin.boot=100;
  CHECK(!parent_failover_candidate(fake_now));
  current_origin.boot=99;
  CHECK(parent_failover_candidate(fake_now));
  upstream_usable=true;
  CHECK(!parent_failover_candidate(fake_now));
  upstream_usable=false;parent_min_hop=1;
  CHECK(!parent_failover_candidate(fake_now));
  parent_min_hop=0;
  CHECK(!parent_failover_candidate(fake_now+2000000));
  rc_gm_attempted(&gm_failover,10020,false);
  rc_gm_short_reply(&gm_failover,22,99,1,10100);
  CHECK(!(gm_failover.flags&RC_GM_SHORT_REPLY));
  rc_gm_short_reply(&gm_failover,22,100,1,10100);
  CHECK(!rc_gm_expedited(&gm_failover,10500));
  CHECK(!rc_gm_hint_observe(&gm_failover,22,100,1,1,10500,10500,2000000,false,false));
  CHECK(rc_gm_hint_observe(&gm_failover,22,100,1,2,10300,10300,2000000,false,false));
  CHECK(!rc_gm_expedited(&gm_failover,10300));
  struct rc_gm_failover late=gm_failover;
  CHECK(rc_gm_hint_observe(&late,22,100,1,3,16100,16100,2000000,false,false));
  CHECK(!rc_gm_expedited(&late,16100));
  CHECK(rc_gm_hint_observe(&gm_failover,22,100,1,3,10600,10600,2000000,false,false));
  CHECK(rc_gm_expedited(&gm_failover,10600));
  rc_gm_attempted(&gm_failover,10600,true);
  CHECK(!rc_gm_expedited(&gm_failover,10601));
  CHECK(!rc_gm_reserve_available(&gm_failover,70599));
  CHECK(rc_gm_reserve_available(&gm_failover,70600));
}
#endif
static void check_weak_gm_collection(void) {
  for(unsigned recovery=0;recovery<2;recovery++){
    clear();
    startup_attempted=recovery;
    fake_now=1000000;
    seen(22,false,false,-86,fake_now);
    candidate_find(22,false)->serving=true;
    CHECK(rc_gm_hint_observe(&gm_failover,22,100,1,1,1000,1000,2000000,false,false));
    CHECK(!choose(fake_now)); /* No expedited admission on weak evidence. */
    collect(fake_now);
    fake_now+=RC_SEARCH_COLLECT_US;
    seen(22,false,false,-86,fake_now);
    CHECK(rc_gm_hint_observe(&gm_failover,22,100,1,2,fake_now/1000,fake_now/1000,2000000,false,false));
    /* The last room's healthy history cannot establish current coverage. */
    if(recovery){
      struct rc_stream_row *row=rc_stream_obtain(&stream_history,22,false,fake_now);
      row->usable_samples=32;
      row->usable=1000;
    }
    seen(33,true,true,-52,fake_now);
    CHECK(choose(fake_now)==33);
    candidate_find(33,true)->fresh=false;
    CHECK(choose(fake_now)==22); /* Direct remains available without a relay. */
  }
  clear();
  seen(22,false,false,-70,1000000);
  seen(33,true,true,-45,1000000);
  collect(1000000);
  CHECK(choose(1000000+RC_SEARCH_COLLECT_US)==22);
  clear();
  seen(22,false,false,-88,1000000);
  seen(33,true,false,-42,1000000); /* Rooted, waiting for demand. */
  collect(1000000);
  CHECK(choose(1000000+RC_SEARCH_COLLECT_US)==33);
}

int main(void) {
  check_weak_gm_collection();
  check_direct_fades();
  check_relay_withdrawn_during_search();
  check_stranded_relay();
#if defined(R2_RC_PROFILE) && !defined(R2_MHAT)
  check_changed_root();
#endif
#ifdef R2_HT1
  const uint32_t grace_us[] = {12000000, 35000000, RC_SEARCH_RELAY_SYNC_US, RC_SEARCH_RELAY_SYNC_US};
#else
  const uint32_t grace_us[] = {30000000, 75000000, RC_SEARCH_RELAY_SYNC_US, RC_SEARCH_RELAY_SYNC_US};
#endif
  for (unsigned stage = 0; stage < sizeof grace_us / sizeof grace_us[0]; ++stage) {
    bind(true);
    parent_admission = stage;
    fake_now += grace_us[stage] - 1;
    CHECK(!parent_mobile_search(fake_now));
    ++fake_now;
    CHECK(parent_mobile_search(fake_now));
    CHECK(parent_acquiring(fake_now) && !loss_due(fake_now));
  }

  bind(true);
  sample(10, false);
  CHECK(parent_locked && upstream_usable);
  fake_now += 15000000;
  CHECK(!parent_mobile_search(fake_now));
  upstream_usable = false;
  parent_usable_at = fake_now;
  upstream_bad_since = fake_now;
  CHECK(!parent_mobile_search(fake_now + RC_SEARCH_RELAY_SCAN_US - 1));
  fake_now += RC_SEARCH_RELAY_SCAN_US;
  CHECK(parent_mobile_search(fake_now) && !loss_due(fake_now));
  forced_parent = 11;
  CHECK(!parent_mobile_search(fake_now));
  forced_parent = 0;
  exclude_direct = true;
  CHECK(!parent_mobile_search(fake_now));
  exclude_direct = false;
  CHECK(!parent_mobile_handoff(fake_now,true));
  fake_now=parent_usable_at+RC_SEARCH_RELAY_RECOVER_US;
  CHECK(parent_mobile_handoff(fake_now,true));

  /* Early recovery ignores the current, direct and stale candidates. */
  prefer_rc1 = true;
  candidate_since = fake_now;
  bt_addr_le_t address = {{0}};
  seen(11, true, true, -25, fake_now);
  candidate_seen(&address, 22, true, false, 2, -25, fake_now);
  seen(33, false, false, -25, fake_now);
  seen(44, true, true, -20, fake_now - RC_SEARCH_LOCATOR_US);
  collect(fake_now);
  CHECK(choose(fake_now + RC_SEARCH_COLLECT_US) == 22);
  candidate_seen(&address, 22, true, false, 3, -25, fake_now + RC_SEARCH_COLLECT_US);
  CHECK(choose(fake_now + RC_SEARCH_COLLECT_US) == 22);
  candidate_seen(&address, 22, true, false, 4, -25, fake_now + RC_SEARCH_COLLECT_US);
  CHECK(choose(fake_now + RC_SEARCH_COLLECT_US) == 22);
  CHECK(parent_known && !parent_failed);
  fake_now += RC_SEARCH_COLLECT_US;
  candidate_since = fake_now;
  parent_search = (struct rc_search){0};
  candidate_seen(&address, 55, true, true, 2, -25, fake_now); /* RC2 */
  seen(66, true, true, -70, fake_now); /* RC1 */
  CHECK(!choose(fake_now + RC_SEARCH_COLLECT_US - 1));
  collect(fake_now);
  CHECK(choose(fake_now + RC_SEARCH_COLLECT_US) == 55);
  upstream_usable = true;
  parent_usable_at = fake_now + RC_SEARCH_COLLECT_US;
  stream_sample.unstable = true; /* Eight-second quality window is still unhealthy. */
  CHECK(parent_mobile_search(fake_now + RC_SEARCH_COLLECT_US));
  CHECK(!choose(fake_now + RC_SEARCH_COLLECT_US));
  stream_sample.unstable = false;
  upstream_bad_since = 0;
  CHECK(!parent_mobile_search(fake_now + RC_SEARCH_COLLECT_US));

  clear();
  prefer_rc1 = true;
  candidate_seen(&address, 55, true, false, 0, -38, 1000000);
  candidate_seen(&address, 66, true, false, 1, -38, 1000000);
  collect(1000000);
  CHECK(choose(1000000 + RC_SEARCH_COLLECT_US) == 66);

  bind(true);
  parent_usable_at=fake_now;
  for (unsigned failure = 0; failure < 3; ++failure) {
    uint64_t delay = UINT64_C(5000000) << failure;
    parent_failed = false;
    parent_failure_record(fake_now, 6);
    CHECK(rc_stream_blocked(&stream_history, 11, true, fake_now + delay - 1));
    CHECK(!rc_stream_blocked(&stream_history, 11, true, fake_now + delay));
    fake_now += delay;
  }
  bind(false);
  parent_failure_record(fake_now, 5);
  CHECK(rc_stream_blocked(&stream_history, 11, false, fake_now + 9999999));
  CHECK(!rc_stream_blocked(&stream_history, 11, false, fake_now + 10000000));
  check_marginal_handoff();
  check_relay_recovery_window();
  check_mixed_relay_trace(6000000, 1000000, 1, 0); /* Brief fades, louder RC1 available. */
  check_mixed_relay_trace(20000000, 4500000, 1, 0); /* A fade long enough to trigger the old fast roam. */
  check_mixed_relay_trace(0, 60000000, 1, RC_SEARCH_RELAY_RECOVER_US);
  check_mixed_relay_trace(0, 60000000, 2, 0); /* The same RC1 is below the floor. */
  check_loud_rc1_does_not_cycle();
#if defined(R2_HT1) && !defined(R2_RC_PROFILE)
  check_relay_return_after_cooldown();
#endif
  puts("PASS RC mobile recovery tries stronger idle RC2-RC4 during sustained marginal timing and retains healthy parents");
}
