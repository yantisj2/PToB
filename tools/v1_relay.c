/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "rc_dynamic.h"

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct rc7_path path_at(uint8_t depth) {
  const uint8_t phases[] = {0, 1, 2, 3, 1};
  struct rc7_path path = {.source_epoch = 7, .depth = depth};
  for (unsigned i = 0; i <= depth; ++i)
    path.node[i] = (struct rc7_node){.id = 10 + i, .boot = 20 + i,
       .train = 30 + i, .epoch = 40 + i, .slot = phases[i], .role = i != 0};
  return path;
}

struct sample {
  uint8_t locator[148], capability[216], request[216], response[216], timing[190], follow[190];
};
_Static_assert(sizeof(struct sample) == 1176, "unexpected padding");

static void produce(struct sample *s, const struct rc7_path *p,
                    const struct r2_group_config *g) {
  const struct rc7_node *n = &p->node[p->depth];
  struct rc7_control cap = {.type = RC7_CAPABILITY, .path = *p,
    .sender = n->id, .sender_boot = n->boot, .publishing = true,
    .next_challenge = 10, .tz = r2_tz_manual()};
  struct rc7_control req = {.type = RC7_REQUEST, .path = *p, .sender = 91,
    .sender_boot = 92, .target = n->id, .target_boot = n->boot,
    .challenge = 10, .nonce = 11, .sequence = 12, .lease_us = 1000000};
  struct rc7_control res = {.type = RC7_RESPONSE, .path = *p,
    .sender = n->id, .sender_boot = n->boot, .target = 91, .target_boot = 92,
    .challenge = 10, .nonce = 11, .sequence = 12, .lease_us = 1000000,
    .ready = true, .next_challenge = 13, .publication_floor = 1,
    .root_lo_ns = 1, .root_hi_ns = 1000000, .source_expires_ns = 1001000000};
  struct rc7_packet pkt = {.origin = {.root = p->node[0].id,
    .boot = p->node[0].boot, .epoch = 7, .issued = 1, .expires = 1001000000},
    .sender = n->id, .boot = n->boot, .train = n->train, .epoch = n->epoch,
    .depth = p->depth, .slot = n->slot, .publication = 2};
  assert(!rc7_capability_encode(s->locator, &cap, g));
  assert(!rc7_control_encode(s->capability, &cap, g));
  assert(!rc7_control_encode(s->request, &req, g));
  assert(!rc7_control_encode(s->response, &res, g));
  assert(!rc7_origin_sign(pkt.proof, &pkt.origin, g));
  assert(!rc7_encode(s->timing, &pkt, p, g));
  pkt.publication++;
  pkt.count = 1;
  pkt.correction[0] = (struct rc5_correction){.publication = 2,
      .event = UINT16_MAX, .channel = 5, .generation = 7, .age_us = 200000,
      .tx_ns = 1000000, .bound = UINT32_MAX};
  assert(!rc7_encode(s->follow, &pkt, p, g));
}

static void pairing(const struct rc7_path *p, const struct rc7_control *res,
                    const struct rc7_packet *original, const struct rc7_packet *follow) {
  const struct rc7_node *parent = &p->node[p->depth];
  struct rc5_admission a = {.parent_boot = parent->boot, .root_boot = p->node[0].boot,
      .root_epoch = p->source_epoch, .parent_train = parent->train,
      .parent_epoch = parent->epoch, .publication_floor = res->publication_floor,
      .now_tick = 100, .root_lo_ns = res->root_lo_ns, .root_hi_ns = res->root_hi_ns,
      .root_expires_ns = res->source_expires_ns};
  struct rc7_receiver saved = {0};
  assert(rc7_bind(&saved, p, res->target, false, 0, &a));
  assert(!rc7_receive(&saved, original, 100, UINT16_MAX, 5, 100));
  assert(saved.clock.head == 1 && !saved.clock.reference.valid);
  assert(!rc7_receive(&saved, original, 100, UINT16_MAX, 5, 101));
  assert(saved.clock.head == 1);
  struct rc7_receiver r = saved;
  assert(!rc7_receive(&r, original, 102, 0, 5, 102));
  assert(r.clock.head == 2 && r.clock.event_high == 0);
  assert(!rc7_receive(&r, original, 103, 32768, 5, 103));
  assert(r.clock.head == 2);
  for (int d = -1; d <= 1; d++) {
    r = saved;
    uint64_t now = 100 + 8000000 + d;
    assert(rc7_receive(&r, follow, now, 0, 5, now) == (d < 0));
    assert(r.clock.reference.valid == (d < 0));
    assert(!rc7_receive(&r, follow, now, 0, 5, now));
    if (d < 0)
      assert(r.clock.accepted == 1 && r.clock.reference.age_us == 200000 &&
             r.clock.reference.bound == UINT32_MAX);
#ifdef W12
    /* W12 alone accepts a carrier without an RF capture. Local limit is inclusive. */
    r = saved;
    assert(rc7_receive_corrections(&r, follow, 100 + 4000000 + d) == (d <= 0));
#endif
    r = saved;
    r.clock.context_until = 1000;
    assert(rc7_receive(&r, follow, 999, 0, 5, 1000 + d) == (d < 0));
    r = saved;
    uint64_t lo, hi;
    assert(rc5_coarse_interval(&r.clock, 1000, &lo, &hi));
    r.clock.pending[0].packet.origin.expires = hi + d;
    assert(rc7_receive(&r, follow, 1000, 0, 5, 1000) == (d > 0));
  }
  r = saved;
  struct rc7_path changed = *p;
  changed.node[0].boot++;
  assert(!rc7_bind(&r, &changed, res->target, false, 0, &a));
  a.root_boot++;
  assert(rc7_bind(&r, &changed, res->target, false, 0, &a));
  assert(!rc7_receive(&r, follow, 110, 0, 5, 110));
  assert(!r.clock.reference.valid && !r.clock.pending[0].used);
}

static void malformed(const struct sample *s, const struct rc7_path *p,
                      const struct r2_group_config *g) {
  struct sample bad = *s;
  struct rc7_packet pkt;
  struct rc7_control c;
  uint8_t body[190];
  assert(!rc7_path_mac(body, p, g));
  for (unsigned i = 118; i <= 173; ++i) {
    if (i == 172) continue;
    assert(!s->timing[i]);
    bad.timing[i] = 1;
    memcpy(body + 16, bad.timing, 174);
    assert(!r2_group_mac(bad.timing + 174, g, "RC7PACKT", body, 190));
    assert(rc7_decode(&pkt, bad.timing, 190, p, g));
    bad.timing[i] = 0;
  }
  bad.capability[9] |= 128;
  const char *domain = p->depth > 2 ? "PTOBTZR9" : "PTOBTZR8";
  assert(!r2_group_mac(bad.capability + 200, g, domain, bad.capability, 200));
  assert(rc7_control_decode(&c, bad.capability, 216, g));
  bad = *s;
  bad.capability[196] = 1; /* UTC with nonzero offset */
  assert(rc7_control_decode(&c, bad.capability, 216, g));
  assert(!r2_group_mac(bad.capability + 200, g, domain, bad.capability, 200));
  assert(!rc7_control_decode(&c, bad.capability, 216, g));
  assert(!c.tz.id && c.tz.offset_min == INT16_MIN);
#ifndef SHALLOW_ONLY
  if (p->depth > 2) {
    assert(!bad.request[128]);
    bad.request[128] = 1;
    assert(!r2_group_mac(bad.request + 200, g, domain, bad.request, 200));
    assert(rc7_control_decode_scoped_tz(&c, bad.request, 216, p, g));
  }
#endif
}

static void consume(const struct sample *s, unsigned depth, const struct r2_group_config *g) {
  struct rc7_control c;
  struct rc7_packet pkt;
  assert(s->locator[6] == (depth > 2 ? 9 : 8));
  if (depth > RC_DYNAMIC_MAX_DEPTH) {
    struct rc7_path short_path = path_at(2);
    assert(rc7_capability_decode(&c, s->locator, 148, g));
    assert(rc7_control_decode(&c, s->capability, 216, g));
    assert(rc7_control_decode(&c, s->request, 216, g));
    assert(rc7_control_decode(&c, s->response, 216, g));
    assert(rc7_decode(&pkt, s->timing, 190, &short_path, g));
    return;
  }
  struct rc7_path p = path_at(depth), changed = p;
  changed.node[1].boot++;
  struct r2_group_config wrong = *g;
  wrong.id++;
  if (depth <= 2) {
    assert(!rc7_capability_decode(&c, s->locator, 148, g));
    assert(rc7_path_same(&c.path, &p));
    assert(!rc7_control_decode(&c, s->request, 216, g));
    assert(c.type == RC7_REQUEST && c.nonce == 11);
    assert(!rc7_control_decode(&c, s->response, 216, g));
  }
#ifndef SHALLOW_ONLY
  else {
    uint8_t digest[16];
    assert(!rc7_locator_decode_tz(&c, digest, s->locator, 148, g));
    assert(rc7_locator_matches(&c, digest, &p, g));
    assert(!rc7_locator_matches(&c, digest, &changed, g));
    assert(rc7_control_decode_scoped_tz(&c, s->request, 216, &changed, g));
    assert(!rc7_control_decode_scoped_tz(&c, s->request, 216, &p, g));
    assert(c.type == RC7_REQUEST && c.nonce == 11);
    assert(!rc7_control_decode_scoped_tz(&c, s->response, 216, &p, g));
  }
#endif
  assert(c.type == RC7_RESPONSE && c.ready && c.source_expires_ns == 1001000000);
  struct rc7_control response = c;
  assert(!rc7_control_decode(&c, s->capability, 216, g));
  assert(c.tz.id == 2 && c.tz.offset_min == -300);
  struct r2_tz_lease lease = {0};
  assert(r2_tz_observe(&lease, c.tz, 1, 2, R2_TZ_RC_PERIOD_US));
  for (int d = -1; d <= 1; d++)
    assert(!!r2_tz_current(&lease, 300001 + d).id == (d < 0));
  assert(r2_tz_observe(&lease, response.tz, 3, 3, R2_TZ_RC_PERIOD_US));
  r2_tz_renew(&lease, 4, R2_TZ_RC_PERIOD_US);
  assert(!r2_tz_current(&lease, 4).id);
  assert(rc7_path_same(&c.path, &p));
  assert(rc7_control_decode(&c, s->capability, 216, &wrong));
  assert(rc7_control_decode(&c, s->capability, 212, g));
  assert(rc7_decode(&pkt, s->timing, 190, &changed, g));
  assert(rc7_decode(&pkt, s->timing, 190, &p, &wrong));
  assert(rc7_decode(&pkt, s->timing, 158, &p, g));
  assert(!rc7_decode(&pkt, s->timing, 190, &p, g));
  assert(pkt.depth == depth && pkt.publication == 2);
  struct rc7_packet follow;
  assert(!rc7_decode(&follow, s->follow, 190, &p, g));
  pairing(&p, &response, &pkt, &follow);
  malformed(s, &p, g);
}

int main(int argc, char **argv) {
  assert(argc == 3);
  const unsigned depth = atoi(argv[2]);
  assert(depth >= 1 && depth <= 4);
  const struct r2_group_config group = {.id = 23, .epoch = 19, .psk = {1}};
  struct sample s = {0};
  if (!strcmp(argv[1], "emit")) {
    assert(depth <= RC_DYNAMIC_MAX_DEPTH);
    struct rc7_path p = path_at(depth);
    produce(&s, &p, &group);
    assert(fwrite(&s, sizeof s, 1, stdout) == 1);
  } else {
    assert(!strcmp(argv[1], "read"));
    assert(fread(&s, sizeof s, 1, stdin) == 1 && getchar() == EOF);
    consume(&s, depth, &group);
  }
}
