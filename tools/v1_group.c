/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "gm7_codec.h"
#include "group_join.h"
#include "group_precision.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#ifdef OWNER
#include "gm7_owner.h"
#include "source_monitor.h"
#endif

static struct r2_group_config group = {.id = UINT64_C(0x0102030405060708),
                                       .epoch = 1};
static const uint64_t ids[4] = {111, 222, 333, 444};

static void joins(bool emit) {
  struct r2_join_exchange server, client;
  assert(!r2_group_join_begin(&server, true, 22, 11, 202, 44, 1));
  assert(!r2_group_join_begin(&client, false, 11, 22, 101, 33, 1));
  client.request_at = 10;
  server.challenge_at = 20;
  client.proof_at = 30;
  struct r2_group_config wrong = group;
  wrong.id++;
  struct r2_tz_lease lease = {0};
  for (unsigned k = 1; k <= 5; k++) {
    bool from_client = k == 1 || k == 3;
    struct r2_join_record j = {.kind = k,
                               .sender = from_client ? 11 : 22,
                               .receiver = from_client ? 22 : 11,
                               .sender_boot = from_client ? 101 : 202,
                               .receiver_boot = k == 1        ? 0
                                                : from_client ? 202
                                                              : 101,
                               .client_nonce = 33,
                               .server_nonce = k == 1 ? 0 : 44,
                               .sequence = k,
                               .created_us = 10 * k,
                               .echo_us = 10 * (k - 1),
                               .demand = k == 3   ? 1
                                         : k == 4 ? 2
                                                  : 0,
                               .name = "fixture"};
    if (k == 4) {
      j.root = 11;
      j.root_boot = 101;
      j.source_epoch = 7;
      j.publication = 9;
      j.source_flags = 1;
      j.utc_us = 1791500000000000;
      j.remaining_us = 100000;
      j.source_bound_us = 500;
      j.tz = r2_tz_manual();
    }
    uint8_t w[R2_GROUP_JOIN_BYTES];
    assert(!r2_group_join_encode(w, &j, &group));
    if (emit) {
      assert(fwrite(w, 1, sizeof w, stdout) == sizeof w);
      continue;
    }
    uint8_t wire[sizeof w];
    assert(fread(wire, 1, sizeof wire, stdin) == sizeof wire &&
           !memcmp(wire, w, sizeof w));
    assert(r2_group_join_decode(&j, wire, sizeof wire, &wrong));
    assert(r2_group_join_decode(&j, wire, sizeof wire - 1, &group));
    assert(!r2_group_join_decode(&j, wire, sizeof wire, &group));
    struct r2_join_exchange *x = from_client ? &server : &client;
    if (k != 5) {
      for (int d = -1; d <= 1; ++d) {
        struct r2_join_exchange trial = *x;
        assert(!r2_group_join_receive(&trial, &j, x->until + d) == (d < 0));
      }
      struct r2_join_exchange exhausted = *x;
      exhausted.last_sequence = UINT64_MAX;
      assert(r2_group_join_receive(&exhausted, &j, k * 10 + 1));
      if (k > 1) {
        struct r2_join_record foreign = j;
        foreign.receiver_boot++;
        assert(r2_group_join_receive(x, &foreign, k * 10 + 1));
        foreign = j;
        foreign.client_nonce++;
        assert(r2_group_join_receive(x, &foreign, k * 10 + 1));
      }
      assert(!r2_group_join_receive(x, &j, k * 10 + 1));
    }
    assert(r2_group_join_receive(x, &j, k * 10 + 1));
    assert(r2_tz_observe(&lease, j.tz, 10 * k, 10 * k, 100));
    if (k == 4) {
      assert(client.accepted && server.proved && j.demand == 2 &&
             j.source_flags == 1);
      assert(r2_tz_current(&lease, 339).offset_min == -300 &&
             !r2_tz_current(&lease, 340).id);
    } else
      assert(!lease.value.id && lease.value.offset_min == INT16_MIN);
    for (size_t i = 0; i < sizeof wire; i++) {
      wire[i] ^= 1;
      assert(r2_group_join_decode(&j, wire, sizeof wire, &group));
      wire[i] ^= 1;
    }
    assert(!wire[141]);
    wire[141] = 1;
    assert(!r2_group_mac(wire + 152, &group, "PTOBTZJ5", wire, 152));
    assert(r2_group_join_decode(&j, wire, sizeof wire, &group));
  }
}

int main(int argc, char **argv) {
  assert(argc == 2);
  for (unsigned i = 0; i < 32; i++)
    group.psk[i] = i;
  if (!strcmp(argv[1], "join")) {
    joins(false);
    assert(getchar() == EOF);
    return 0;
  }
  if (!strcmp(argv[1], "emit")) {
    joins(true);
    return 0;
  }
  uint8_t w[256], out[256];
  size_t n = fread(w, 1, sizeof w, stdin);
  assert(n && n < sizeof w && feof(stdin));
  if (!strcmp(argv[1], "retired")) {
    group.id = UINT64_C(0x123456789abcdef0);
    group.epoch = 0x01020304;
    struct r2_relay_packet packet;
    struct r2_join_record join;
    assert(r2_group_relay_decode3(&packet, w, n, &group, ids));
    assert(r2_group_join_decode(&join, w, n, &group));
    return 0;
  }
  if (!strcmp(argv[1], "gr")) {
    group.id = UINT64_C(0x123456789abcdef0);
    group.epoch = 0x01020304;
    struct r2_group_config wrong = group;
    wrong.id++;
    struct r2_relay_packet p;
    uint8_t proof[32];
    assert(n == 190 && r2_group_relay_decode3(&p, w, n, &wrong, ids));
    assert(r2_group_relay_decode3(&p, w, n - 1, &group, ids));
    assert(!r2_group_relay_decode3(&p, w, n, &group, ids));
    uint64_t foreign[4];
    memcpy(foreign, ids, sizeof ids);
    foreign[p.origin.root]++;
    struct r2_relay_packet scratch;
    assert(r2_group_relay_decode3(&scratch, w, n, &group, foreign));
    uint8_t bad[190];
    memcpy(bad, w, n);
    bad[7] = 0;
    bad[136] = 1;
    assert(!r2_group_mac(bad + 174, &group, "PTOBG3R3", bad, 174));
    assert(r2_group_relay_decode3(&scratch, bad, n, &group, ids));
    assert(!r2_group_origin_sign3(proof, &p.origin, &group, ids));
    assert(!r2_group_relay_encode3(out, &p, proof, &group, ids));
    assert(!memcmp(w, out, n));
    for (size_t i = 0; i < n; i++) {
      w[i] ^= 1;
      assert(r2_group_relay_decode3(&p, w, n, &group, ids));
      w[i] ^= 1;
    }
  } else {
    struct gm7_packet p;
    struct r2_group_config wrong = group;
    wrong.epoch++;
    assert(gm7_decode(&p, w, n, &wrong) && gm7_decode(&p, w, n - 1, &group));
#ifdef SUBSET
    if (w[5] > GM7_WITHDRAW) {
      assert(gm7_decode(&p, w, n, &group));
      return 0;
    }
#endif
    assert(!gm7_decode(&p, w, n, &group));
    uint8_t bad[256];
    memcpy(bad, w, n);
    assert(!bad[10] && !bad[11]);
    bad[10] = 1;
    assert(!r2_group_mac(bad + n - 16, &group, "PTOBTZ04", bad, n - 16));
    struct gm7_packet scratch;
    assert(gm7_decode(&scratch, bad, n, &group));
    if (!strcmp(argv[1], "zone")) {
      p.body.control.tz = r2_tz_manual();
      assert(!gm7_encode(out, sizeof out, &p, &group));
      assert(fwrite(out, 1, n, stdout) == n);
      return 0;
    }
    if (!strcmp(argv[1], "hot")) {
      struct gm7_control *c = &p.body.control;
      p.kind = GM7_STATUS;
      p.flags = GM7_ELIGIBLE | GM7_SHADOW | GM7_CAPABLE | GM7_HOT;
      c->sender = c->hot = 902;
      c->boot = c->hot_boot = 903;
      c->shadow_gen = 1;
      c->source_valid_us = 0;
      assert(!gm7_encode(out, sizeof out, &p, &group));
      assert(fwrite(out, 1, n, stdout) == n);
      return 0;
    }
    assert(!gm7_encode(out, sizeof out, &p, &group));
    assert(!memcmp(w, out, n));
    if (p.kind <= GM7_WITHDRAW) {
      struct r2_tz_lease lease = {0};
      assert(r2_tz_observe(&lease, p.body.control.tz, 1, 2, R2_TZ_GM_PERIOD_US));
      for (int d = -1; d <= 1; d++) {
        struct r2_tz t = r2_tz_current(&lease, 750001 + d);
        if (w[162] && d < 0)
          assert(t.id == 2 && t.offset_min == -300);
        else
          assert(!t.id && t.offset_min == INT16_MIN);
      }
      memcpy(bad, w, n);
      bad[162] = 1;
      bad[164] = 1;
      assert(!r2_group_mac(bad + n - 16, &group, "PTOBTZ04", bad, n - 16));
      assert(!gm7_decode(&scratch, bad, n, &group));
      assert(!scratch.body.control.tz.id && scratch.body.control.tz.offset_min == INT16_MIN);
#ifdef OWNER
      struct gm7_peer_control peer = {0};
      uint64_t start, until, deadline = 100 + p.body.control.max_age_us;
      for (int d = -1; d <= 1; d++)
        assert(!gm7_control_check(&peer, &p, 100, deadline + d, &start, &until) == (d < 0));
      peer.control = p.body.control;
      assert(gm7_control_check(&peer, &p, 100, 100, &start, &until));
      peer.control.sequence = UINT64_MAX;
      assert(gm7_control_check(&peer, &p, 100, 100, &start, &until));
#endif
    }
#ifdef OWNER
    uint8_t ad[GM7_MAX_AD_BYTES];
    assert(!gm7_ad_encode(ad, sizeof ad, &p, &group));
    struct r2_role_record r = {.sender = 11,
                               .sender_boot = 22,
                               .root = 11,
                               .root_boot = 22,
                               .created_us = 1,
                               .source_epoch = 1,
                               .sequence = 1,
                               .valid_us = 100,
                               .flags = R2_ROLE_SERVING};
    uint8_t gs[R2_ROLE_AD_BYTES];
    assert(!r2_role_encode(gs, &r, &group));
    assert(r2_role_decode(&r, ad, n + 4, &group));
    assert(!r2_role_decode(&r, gs, sizeof gs, &group));
    struct mhat_role_monitor monitor = {0};
    assert(mhat_role_observe(&monitor, group.id, &r, 100, 100));
    assert(!mhat_role_observe(&monitor, group.id, &r, 100, 101));
    assert(!mhat_role_observe(&monitor, group.id, &r, 100, 200));
    assert(monitor.accepted == 1 && monitor.replayed == 1 &&
           monitor.expired == 1);
    struct gm7_owner owner;
    assert(!gm7_owner_init(&owner, &group, 81, 97, true, 100));
    assert(gm7_owner_receive(&owner, gs, sizeof gs, NULL, 100, 100));
    assert(!owner.scope.active && !owner.serving && !owner.armed);
    if (p.kind > GM7_WITHDRAW) {
      assert(!gm7_owner_receive(&owner, ad, n + 4, NULL, 101, 101));
      /* ACTIVE observations can suppress duplicate service without granting time. */
      assert(!owner.selected.sequence && !owner.selected_until && !owner.serving && !owner.armed);
      struct gm7_peer_control peer = {0};
      uint64_t start, until;
      assert(gm7_control_check(&peer, &p, 100, 100, &start, &until));
      assert(!gm7_control_diagnostic(&peer, &p, 100, 100, &until));
      assert(gm7_control_diagnostic(&peer, &p, 100, 101, &until));
      assert(!gm7_control_live(&peer, 100) &&
             !gm7_control_timing_current(&peer));
    }
#endif
    for (size_t i = 0; i < n; i++) {
      w[i] ^= 1;
      assert(gm7_decode(&p, w, n, &group));
      w[i] ^= 1;
    }
  }
  assert(fwrite(out, 1, n, stdout) == n);
}
