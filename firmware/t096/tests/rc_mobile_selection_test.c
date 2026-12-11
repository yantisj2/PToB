/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT. */
#define main shared_selector_fixture
#include "rc_startup_selection_test.c"
#undef main

static void check_marginal_handoff(void) {
  bind(true);
  sample(10, false);
  CHECK(parent_locked && upstream_usable);
  stream_sample.unstable = true;
  upstream_bad_since = fake_now - 5000000;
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
  CHECK(choose(fake_now + RC_SEARCH_COLLECT_US) == 55);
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

#ifdef R2_HT1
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

int main(void) {
  const uint32_t grace_us[] = {12000000, 35000000, 12000000, 8000000};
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
  upstream_bad_since = fake_now;
  CHECK(!parent_mobile_search(fake_now + 749999));
  fake_now += 750000;
  CHECK(parent_mobile_search(fake_now) && !loss_due(fake_now));
  forced_parent = 11;
  CHECK(!parent_mobile_search(fake_now));
  forced_parent = 0;
  exclude_direct = true;
  CHECK(!parent_mobile_search(fake_now));
  exclude_direct = false;

  /* Early recovery ignores the current, direct and stale candidates. */
  prefer_rc1 = true;
  candidate_since = fake_now;
  bt_addr_le_t address = {{0}};
  seen(11, true, true, -25, fake_now);
  candidate_seen(&address, 22, true, false, 2, -25, fake_now);
  seen(33, false, false, -25, fake_now);
  seen(44, true, true, -20, fake_now - RC_SEARCH_LOCATOR_US);
  for (unsigned i = 0; i <= 48; ++i)
    rc_search_observe(&parent_search, true, fake_now + i * 62500);
  CHECK(choose(fake_now + RC_SEARCH_COLLECT_US) == 22);
  candidate_seen(&address, 22, true, false, 3, -25, fake_now);
  CHECK(choose(fake_now + RC_SEARCH_COLLECT_US) == 22);
  candidate_seen(&address, 22, true, false, 4, -25, fake_now);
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
#ifdef R2_HT1
  check_relay_return_after_cooldown();
#endif
  puts("PASS RC mobile recovery tries stronger idle RC2-RC4 during sustained marginal timing and retains healthy parents");
}
