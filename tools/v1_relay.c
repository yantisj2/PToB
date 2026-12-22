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
  uint8_t locator[148], capability[216], request[216], response[216], timing[190];
};
_Static_assert(sizeof(struct sample) == 986, "unexpected padding");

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
    .root_lo_ns = 1, .root_hi_ns = 1000000, .source_expires_ns = 100000000};
  struct rc7_packet pkt = {.origin = {.root = p->node[0].id,
    .boot = p->node[0].boot, .epoch = 7, .issued = 1, .expires = 100000000},
    .sender = n->id, .boot = n->boot, .train = n->train, .epoch = n->epoch,
    .depth = p->depth, .slot = n->slot, .publication = 2};
  assert(!rc7_capability_encode(s->locator, &cap, g));
  assert(!rc7_control_encode(s->capability, &cap, g));
  assert(!rc7_control_encode(s->request, &req, g));
  assert(!rc7_control_encode(s->response, &res, g));
  assert(!rc7_origin_sign(pkt.proof, &pkt.origin, g));
  assert(!rc7_encode(s->timing, &pkt, p, g));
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
  assert(c.type == RC7_RESPONSE && c.ready && c.source_expires_ns == 100000000);
  assert(!rc7_control_decode(&c, s->capability, 216, g));
  assert(rc7_path_same(&c.path, &p));
  assert(rc7_control_decode(&c, s->capability, 216, &wrong));
  assert(rc7_control_decode(&c, s->capability, 212, g));
  assert(rc7_decode(&pkt, s->timing, 190, &changed, g));
  assert(rc7_decode(&pkt, s->timing, 190, &p, &wrong));
  assert(rc7_decode(&pkt, s->timing, 158, &p, g));
  assert(!rc7_decode(&pkt, s->timing, 190, &p, g));
  assert(pkt.depth == depth && pkt.publication == 2);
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
