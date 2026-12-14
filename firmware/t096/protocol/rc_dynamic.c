/* SPDX-License-Identifier: Apache-2.0 */
#define RC_DYNAMIC_CODEC_IMPLEMENTATION
#include "rc_dynamic.h"
#include "../include/ht1_timing_diag.h"
#ifdef R2_TIMING_DIAGNOSTICS
static HT1_GAP_OUTLINE void ht1_match_note(struct rc7_receiver *s,uint32_t flags)
{
  HT1_GAP_OBSERVE(*s,flags);
}
#define HT1_MATCH_NOTE(flags) ht1_match_note(s,flags)
#else
#define HT1_MATCH_NOTE(flags) ((void)0)
#endif
#include <errno.h>
#include <string.h>
#define PUT r2_group_put
#define GET r2_group_get
static bool zero(const uint8_t *p, size_t n) {
  uint8_t bits = 0;
  while (n--)
    bits |= *p++;
  return !bits;
}
enum { LegacyPathBytes = 84, FullPathBytes = 140, NodeBytes = 28 };
static void node_write(uint8_t *w, const struct rc7_node *n) {
  PUT(w, n->id, 8);
  PUT(w + 8, n->boot, 8);
  PUT(w + 16, n->train, 4);
  PUT(w + 20, n->epoch, 4);
  w[24] = n->slot;
  w[25] = n->role;
  w[26] = w[27] = 0;
}
static bool node_read(struct rc7_node *n, const uint8_t *w) {
  if (w[26] || w[27])
    return false;
  *n = (struct rc7_node){.id = GET(w, 8), .boot = GET(w + 8, 8),
                        .train = GET(w + 16, 4), .epoch = GET(w + 20, 4),
                        .slot = w[24], .role = w[25]};
  return true;
}
static void path_write(uint8_t *p, const struct rc7_path *s, size_t bytes) {
  for (unsigned i = 0; i < bytes / NodeBytes; ++i)
    node_write(p + NodeBytes * i, &s->node[i]);
}
static bool node_same(const struct rc7_node *a, const struct rc7_node *b) {
  return a->id == b->id && a->boot == b->boot && a->train == b->train &&
         a->epoch == b->epoch && a->slot == b->slot && a->role == b->role;
}
bool rc7_path_empty(const struct rc7_path *s) {
  static const struct rc7_node empty;
  if (!s || s->source_epoch || s->depth)
    return false;
  for (unsigned i = 0; i < RC_DYNAMIC_PATH_NODES; ++i)
    if (!node_same(&s->node[i], &empty))
      return false;
  return true;
}
bool rc7_path_valid(const struct rc7_path *s) {
  if (!s || !s->source_epoch || s->depth > RC_DYNAMIC_MAX_DEPTH)
    return false;
  for (unsigned i = 0; i < RC_DYNAMIC_PATH_NODES; i++) {
    const struct rc7_node *n = &s->node[i];
    if (i > s->depth) {
      if (n->id || n->boot || n->train || n->epoch || n->slot || n->role)
        return false;
      continue;
    }
    if (!n->id || !n->boot || !n->train || !n->epoch ||
        n->role != (i ? 1 : 0) || (!i && n->slot) ||
        (i && !rc7_phase_legal(i, s->node[i - 1].slot, n->slot)))
      return false;
    for (unsigned j = 0; j < i; j++)
      if (n->id == s->node[j].id)
        return false;
  }
  return true;
}
bool rc7_path_same(const struct rc7_path *a, const struct rc7_path *b) {
  if (!a || !b || a->source_epoch != b->source_epoch || a->depth != b->depth)
    return false;
  for (unsigned i = 0; i < RC_DYNAMIC_PATH_NODES; ++i)
    if (!node_same(&a->node[i], &b->node[i]))
      return false;
  return true;
}
int rc7_path_mac(uint8_t out[16], const struct rc7_path *s,
                 const struct r2_group_config *g) {
  uint8_t body[5 + FullPathBytes];
  if (!rc7_path_valid(s))
    return -EINVAL;
  PUT(body, s->source_epoch, 4);
  body[4] = s->depth;
  const bool deep = s->depth > RC7_LEGACY_DEPTH;
  const size_t bytes = deep ? FullPathBytes : LegacyPathBytes;
  path_write(body + 5, s, bytes);
  return r2_group_mac(out, g, deep ? "RC7PATH4" : "RC7PATHS", body, 5 + bytes);
}
static bool origin_valid(const struct rc5_origin *o) {
  return o && o->root && o->boot && o->epoch && o->expires > o->issued &&
         o->expires - o->issued <= RC_DYNAMIC_SOURCE_NS &&
         o->frame <= o->issued && (!o->hold_us) == (!o->hold_ns) &&
         o->hold_us <= 10000000 && o->hold_ns != UINT32_MAX;
}
static void origin_write(uint8_t *p, const struct rc5_origin *o) {
  PUT(p, o->root, 8);
  PUT(p + 8, o->boot, 8);
  PUT(p + 16, o->epoch, 4);
  PUT(p + 20, o->issued, 8);
  PUT(p + 28, o->expires, 8);
  PUT(p + 36, (uint64_t)o->utc_offset, 8);
  PUT(p + 44, o->frame, 8);
  PUT(p + 52, o->hold_us, 4);
  PUT(p + 56, o->hold_ns, 4);
}
static void origin_read(struct rc5_origin *o, const uint8_t *p) {
  *o = (struct rc5_origin){.root = GET(p, 8),
                           .boot = GET(p + 8, 8),
                           .epoch = GET(p + 16, 4),
                           .issued = GET(p + 20, 8),
                           .expires = GET(p + 28, 8),
                           .utc_offset = (int64_t)GET(p + 36, 8),
                           .frame = GET(p + 44, 8),
                           .hold_us = GET(p + 52, 4),
                           .hold_ns = GET(p + 56, 4)};
}
int rc7_origin_sign(uint8_t out[16], const struct rc5_origin *o,
                    const struct r2_group_config *g) {
  uint8_t body[60];
  if (!origin_valid(o))
    return -EINVAL;
  origin_write(body, o);
  return r2_group_mac(out, g, "RC7ORIGN", body, 60);
}
static bool control_valid(const struct rc7_control *c) {
  if (!c || !c->sender || !c->sender_boot || c->type < 1 || c->type > 3 ||
      c->operation > 1 || (c->operation && c->type != RC7_REQUEST) ||
      (c->ready && c->type != RC7_RESPONSE) ||
      (c->publishing && c->type != RC7_CAPABILITY))
    return false;
  bool path = rc7_path_valid(&c->path);
  if (!path && !rc7_path_empty(&c->path))
    return false;
  if (c->type == RC7_CAPABILITY) {
    if (c->target || c->target_boot || c->challenge || c->nonce ||
        c->sequence || c->lease_us || !c->next_challenge)
      return false;
  } else if (!c->target || c->target == c->sender || !c->target_boot ||
             !c->challenge || !c->nonce || !c->sequence || !c->lease_us ||
             c->lease_us > RC_DYNAMIC_LEASE_US ||
             (c->type == RC7_REQUEST ? c->next_challenge != 0
                                     : c->next_challenge == 0))
    return false;
  if (path) {
    const struct rc7_node *n = &c->path.node[c->path.depth];
    uint64_t endpoint = c->type == RC7_REQUEST ? c->target : c->sender,
             boot = c->type == RC7_REQUEST ? c->target_boot : c->sender_boot;
    if (n->id != endpoint || n->boot != boot)
      return false;
    if (c->type != RC7_CAPABILITY)
      for (unsigned i = 0; i <= c->path.depth; i++)
        if (c->path.node[i].id ==
            (c->type == RC7_REQUEST ? c->sender : c->target))
          return false;
  }
  if (c->publishing && !path)
    return false;
  if (c->ready) {
    if (!path || !c->publication_floor || c->root_hi_ns < c->root_lo_ns ||
        c->root_hi_ns - c->root_lo_ns > 1200000000 ||
        c->source_expires_ns <= c->root_hi_ns ||
        c->source_expires_ns - c->root_hi_ns > RC_DYNAMIC_SOURCE_NS)
      return false;
  } else if (c->publication_floor || c->root_lo_ns || c->root_hi_ns ||
             c->source_expires_ns)
    return false;
  return true;
}
static void control_header_write(uint8_t *ad, const struct rc7_control *c,
                                 const struct r2_group_config *g) {
  memset(ad, 0, 112);
  ad[0] = 211;
  ad[1] = ad[2] = ad[3] = 255;
  ad[4] = 'R';
  ad[5] = 'Q';
  ad[6] = 7;
  ad[7] = c->type;
  ad[8] = 5;
  ad[9] = c->ready | (c->publishing << 1);
  ad[10] = c->path.depth;
  ad[11] = c->operation;
  PUT(ad + 12, g->epoch, 4);
  PUT(ad + 16, c->sender, 8);
  PUT(ad + 24, c->target, 8);
  PUT(ad + 32, c->sender_boot, 8);
  PUT(ad + 40, c->target_boot, 8);
  PUT(ad + 48, c->challenge, 8);
  PUT(ad + 56, c->nonce, 8);
  PUT(ad + 64, c->sequence, 4);
  PUT(ad + 68, c->lease_us, 4);
  PUT(ad + 72, c->next_challenge, 8);
  PUT(ad + 80, c->path.source_epoch, 4);
  PUT(ad + 84, c->publication_floor, 4);
  PUT(ad + 88, c->root_lo_ns, 8);
  PUT(ad + 96, c->root_hi_ns, 8);
  PUT(ad + 104, c->source_expires_ns, 8);
}
int rc7_control_encode(uint8_t ad[212], const struct rc7_control *c,
                       const struct r2_group_config *g) {
  if (!ad || !r2_group_valid(g) || !control_valid(c) ||
      c->path.depth > RC7_LEGACY_DEPTH)
    return -EINVAL;
  control_header_write(ad, c, g);
  path_write(ad + 112, &c->path, LegacyPathBytes);
  return r2_group_mac(ad + 196, g, "RC7LOCAL", ad, 196);
}
static void control_header_read(struct rc7_control *c, const uint8_t *ad) {
  *c = (struct rc7_control){.type = ad[7],
                            .ready = ad[9] & 1,
                            .publishing = ad[9] & 2,
                            .operation = ad[11],
                            .sender = GET(ad + 16, 8),
                            .target = GET(ad + 24, 8),
                            .sender_boot = GET(ad + 32, 8),
                            .target_boot = GET(ad + 40, 8),
                            .challenge = GET(ad + 48, 8),
                            .nonce = GET(ad + 56, 8),
                            .sequence = GET(ad + 64, 4),
                            .lease_us = GET(ad + 68, 4),
                            .next_challenge = GET(ad + 72, 8),
                            .publication_floor = GET(ad + 84, 4),
                            .root_lo_ns = GET(ad + 88, 8),
                            .root_hi_ns = GET(ad + 96, 8),
                            .source_expires_ns = GET(ad + 104, 8)};
  c->path.depth = ad[10];
  c->path.source_epoch = GET(ad + 80, 4);
}
int rc7_control_decode(struct rc7_control *c, const uint8_t *ad, size_t n,
                       const struct r2_group_config *g) {
  if (!c || !ad || !r2_group_valid(g) || n != 212 || ad[0] != 211 ||
      ad[1] != 255 || ad[2] != 255 || ad[3] != 255 || ad[4] != 'R' ||
      ad[5] != 'Q' || ad[6] != 7 || ad[8] != 5 || (ad[9] & ~3u) ||
      GET(ad + 12, 4) != g->epoch)
    return -EINVAL;
  if (!r2_group_verify(ad + 196, g, "RC7LOCAL", ad, 196))
    return -EACCES;
  control_header_read(c, ad);
  if (c->path.depth > RC7_LEGACY_DEPTH)
    return -EINVAL;
  for (unsigned i = 0; i < LegacyPathBytes / NodeBytes; ++i)
    if (!node_read(&c->path.node[i], ad + 112 + NodeBytes * i))
      return -EINVAL;
  return control_valid(c) ? 0 : -EINVAL;
}
static const unsigned cap_offset[4] = {0, 32, 72, 112};
static const unsigned cap_length[4] = {24, 8, 12, 100};
int rc7_capability_encode(uint8_t out[144], const struct rc7_control *c,
                          const struct r2_group_config *g) {
  uint8_t canonical[212];
  if (!out || !c || c->type != RC7_CAPABILITY ||
      rc7_control_encode(canonical, c, g))
    return -EINVAL;
  if (!zero(canonical + 24, 8) || !zero(canonical + 40, 32) ||
      !zero(canonical + 84, 28))
    return -EINVAL;
  unsigned at = 0;
  for (unsigned i = 0; i < 4; i++) {
    memcpy(out + at, canonical + cap_offset[i], cap_length[i]);
    at += cap_length[i];
  }
  return 0;
}
int rc7_capability_decode(struct rc7_control *c, const uint8_t *wire, size_t n,
                          const struct r2_group_config *g) {
  uint8_t canonical[212] = {0};
  if (!c || !wire || n != 144 || wire[0] != 211 || wire[1] != 255 ||
      wire[2] != 255 || wire[3] != 255 || wire[4] != 'R' || wire[5] != 'Q' ||
      wire[6] != 7 || wire[7] != RC7_CAPABILITY || wire[8] != 5 ||
      (wire[9] & ~2u) || wire[11])
    return -EINVAL;
  unsigned at = 0;
  for (unsigned i = 0; i < 4; i++) {
    memcpy(canonical + cap_offset[i], wire + at, cap_length[i]);
    at += cap_length[i];
  }
  return rc7_control_decode(c, canonical, sizeof canonical, g);
}
static bool packet_valid(const struct rc7_packet *p,
                         const struct rc7_path *path) {
  if (!p || !rc7_path_valid(path) || !origin_valid(&p->origin) ||
      p->count > RC7_REFERENCES || !p->publication)
    return false;
  const struct rc7_node *n = &path->node[path->depth], *root = &path->node[0];
  if (p->origin.root != root->id || p->origin.boot != root->boot ||
      p->origin.epoch != path->source_epoch || p->sender != n->id ||
      p->boot != n->boot || p->train != n->train || p->epoch != n->epoch ||
      p->depth != path->depth || p->slot != n->slot)
    return false;
  for (unsigned i = 0; i < p->count; i++) {
    const struct rc5_correction *c = &p->correction[i];
    if (!c->publication || c->publication >= p->publication ||
        c->channel > 36 || !c->generation)
      return false;
    for (unsigned j = 0; j < i; ++j)
      if (c->publication == p->correction[j].publication &&
          c->event == p->correction[j].event &&
          c->channel == p->correction[j].channel)
        return false;
  }
  return true;
}
#ifdef R2_RC_DIVERSITY
/* SID 14. The authenticated path already binds both endpoint identities,
 * boots, epochs, sender slot and train. Carry only the variable origin tail.
 * Never cache a proof across packets or renew the age of an older reference. */
enum { OriginTail = 12, Proof = 52, Publication = 68, References = 72,
       ReferenceBytes = 25, Profile = 172, Tag = 174 };
_Static_assert(References + RC7_REFERENCES * ReferenceBytes == Profile,
               "fixed diversity packet");
_Static_assert(RC5_LOCK_US <= (1u << 18), "age must fit beside channel");

static void encode_reference(uint8_t *w, const struct rc5_correction *c) {
  PUT(w, c->publication, 4);
  PUT(w + 4, c->event, 2);
  PUT(w + 6, (c->age_us << 6) | c->channel, 3);
  PUT(w + 9, c->generation, 4);
  PUT(w + 13, c->tx_ns, 8);
  PUT(w + 21, c->bound, 4);
}

int rc7_encode(uint8_t ad[190], const struct rc7_packet *p,
               const struct rc7_path *path, const struct r2_group_config *g) {
  uint8_t proof[16], body[190], origin[60];
  if (!ad || !packet_valid(p, path) || rc7_origin_sign(proof, &p->origin, g) ||
      memcmp(proof, p->proof, 16) || rc7_path_mac(body, path, g))
    return -EINVAL;
  memset(ad, 0, 190);
  ad[0] = 189;
  ad[1] = ad[2] = ad[3] = 255;
  ad[4] = 'R';
  ad[5] = 'D';
  ad[6] = 1;
  ad[7] = p->count;
  PUT(ad + 8, g->epoch, 4);
  origin_write(origin, &p->origin);
  memcpy(ad + OriginTail, origin + 20, 40);
  memcpy(ad + Proof, proof, 16);
  PUT(ad + Publication, p->publication, 4);
  for (unsigned i = 0; i < p->count; ++i) {
    if (p->correction[i].age_us >= RC5_LOCK_US)
      return -EINVAL;
    encode_reference(ad + References + ReferenceBytes * i, &p->correction[i]);
  }
  ad[Profile] = RC_DYNAMIC_PROFILE;
  memcpy(body + 16, ad, Tag);
  return r2_group_mac(ad + Tag, g, "RC7DIV01", body, sizeof body);
}

int rc7_decode(struct rc7_packet *p, const uint8_t *ad, size_t n,
               const struct rc7_path *path, const struct r2_group_config *g) {
  uint8_t body[190], proof[16], origin[60];
  if (!p || !ad || !r2_group_valid(g) || n != 190 || ad[0] != 189 ||
      ad[1] != 255 || ad[2] != 255 || ad[3] != 255 || ad[4] != 'R' ||
      ad[5] != 'D' || ad[6] != 1 || ad[7] > RC7_REFERENCES ||
      GET(ad + 8, 4) != g->epoch || ad[Profile] != RC_DYNAMIC_PROFILE ||
      ad[Profile + 1] || rc7_path_mac(body, path, g))
    return -EINVAL;
  memcpy(body + 16, ad, Tag);
  if (!r2_group_verify(ad + Tag, g, "RC7DIV01", body, sizeof body))
    return -EACCES;
  const struct rc7_node *sender = &path->node[path->depth];
  PUT(origin, path->node[0].id, 8);
  PUT(origin + 8, path->node[0].boot, 8);
  PUT(origin + 16, path->source_epoch, 4);
  memcpy(origin + 20, ad + OriginTail, 40);
  *p = (struct rc7_packet){.sender = sender->id, .boot = sender->boot,
      .train = sender->train, .epoch = sender->epoch, .slot = sender->slot,
      .depth = path->depth, .publication = GET(ad + Publication, 4), .count = ad[7]};
  origin_read(&p->origin, origin);
  memcpy(p->proof, ad + Proof, 16);
  if (rc7_origin_sign(proof, &p->origin, g) || memcmp(proof, p->proof, 16))
    return -EACCES;
  for (unsigned i = 0; i < p->count; ++i) {
    const uint8_t *w = ad + References + ReferenceBytes * i;
    uint32_t packed = GET(w + 6, 3);
    if ((packed >> 6) >= RC5_LOCK_US)
      return -EINVAL;
    p->correction[i] = (struct rc5_correction){
        .publication = GET(w, 4), .event = GET(w + 4, 2), .channel = packed & 63,
        .age_us = packed >> 6, .generation = GET(w + 9, 4),
        .tx_ns = GET(w + 13, 8), .bound = GET(w + 21, 4)};
  }
  unsigned used = References + ReferenceBytes * p->count;
  return zero(ad + used, Profile - used) && packet_valid(p, path) ? 0 : -EINVAL;
}
#else
int rc7_encode(uint8_t ad[190], const struct rc7_packet *p,
               const struct rc7_path *path, const struct r2_group_config *g) {
  uint8_t proof[16], body[190];
  if (!ad || !packet_valid(p, path) || rc7_origin_sign(proof, &p->origin, g) ||
      memcmp(proof, p->proof, 16) || rc7_path_mac(body, path, g))
    return -EINVAL;
  memset(ad, 0, 190);
  ad[0] = 189;
  ad[1] = ad[2] = ad[3] = 255;
  ad[4] = 'R';
  ad[5] = 'C';
  ad[6] = 7;
  ad[7] = p->count;
  PUT(ad + 8, g->epoch, 4);
  origin_write(ad + 12, &p->origin);
  memcpy(ad + 72, p->proof, 16);
  PUT(ad + 88, p->sender, 8);
  ad[96] = p->depth;
  ad[97] = p->slot;
  PUT(ad + 98, p->boot, 8);
  PUT(ad + 106, p->train, 4);
  PUT(ad + 110, p->publication, 4);
  PUT(ad + 114, p->epoch, 4);
  for (unsigned i = 0; i < p->count; i++) {
    uint8_t *w = ad + 118 + 27 * i;
    const struct rc5_correction *c = &p->correction[i];
    PUT(w, c->publication, 4);
    PUT(w + 4, c->event, 2);
    w[6] = c->channel;
    PUT(w + 7, c->generation, 4);
    PUT(w + 11, c->age_us, 4);
    PUT(w + 15, c->tx_ns, 8);
    PUT(w + 23, c->bound, 4);
  }
  ad[172] = 5;
  memcpy(body + 16, ad, 174);
  return r2_group_mac(ad + 174, g, "RC7PACKT", body, 190);
}
int rc7_decode(struct rc7_packet *p, const uint8_t *ad, size_t n,
               const struct rc7_path *path, const struct r2_group_config *g) {
  uint8_t body[190], proof[16];
  if (!p || !ad || !r2_group_valid(g) || n != 190 || ad[0] != 189 ||
      ad[1] != 255 || ad[2] != 255 || ad[3] != 255 || ad[4] != 'R' ||
      ad[5] != 'C' || ad[6] != 7 || ad[7] > 2 || GET(ad + 8, 4) != g->epoch ||
      ad[172] != 5 || ad[173] || rc7_path_mac(body, path, g))
    return -EINVAL;
  memcpy(body + 16, ad, 174);
  if (!r2_group_verify(ad + 174, g, "RC7PACKT", body, 190))
    return -EACCES;
  memset(p, 0, sizeof *p);
  origin_read(&p->origin, ad + 12);
  memcpy(p->proof, ad + 72, 16);
  p->count = ad[7];
  p->sender = GET(ad + 88, 8);
  p->depth = ad[96];
  p->slot = ad[97];
  p->boot = GET(ad + 98, 8);
  p->train = GET(ad + 106, 4);
  p->publication = GET(ad + 110, 4);
  p->epoch = GET(ad + 114, 4);
  if (rc7_origin_sign(proof, &p->origin, g) || memcmp(proof, p->proof, 16))
    return -EACCES;
  for (unsigned i = 0; i < 2; i++) {
    const uint8_t *w = ad + 118 + 27 * i;
    if (i >= p->count) {
      if (!zero(w, 27))
        return -EINVAL;
      continue;
    }
    p->correction[i] = (struct rc5_correction){.publication = GET(w, 4),
                                               .event = GET(w + 4, 2),
                                               .channel = w[6],
                                               .generation = GET(w + 7, 4),
                                               .age_us = GET(w + 11, 4),
                                               .tx_ns = GET(w + 15, 8),
                                               .bound = GET(w + 23, 4)};
  }
  return packet_valid(p, path) ? 0 : -EINVAL;
}
#endif
bool rc7_bind(struct rc7_receiver *s, const struct rc7_path *path,
              uint64_t self, bool tx, uint8_t slot,
              const struct rc5_admission *a) {
  if (!s || !rc5_admission_valid(a) || !self || !rc7_path_valid(path) ||
      path->depth + (tx ? 1u : 0u) > RC_DYNAMIC_MAX_DEPTH)
    return false;
  struct rc5_routes routes = {.count = path->depth + 2, .dynamic = true};
  for (unsigned i = 0; i <= path->depth; i++) {
    const struct rc7_node *p = &path->node[i];
    if (p->id == self)
      return false;
    routes.node[i] = (struct rc5_node){.id = p->id,
                                       .parent = i ? i - 1 : 0,
                                       .slot = p->slot,
                                       .depth = i,
                                       .transmitter = true};
  }
  unsigned own = routes.count - 1;
  routes.node[own] = (struct rc5_node){.id = self,
                                       .parent = own - 1,
                                       .slot = tx ? slot : 255,
                                       .depth = path->depth + (tx ? 1 : 0),
                                       .transmitter = tx};
  if (!rc5_routes_valid(&routes))
    return false;
  const struct rc7_node *p = &path->node[path->depth], *r = &path->node[0];
  if (a->parent_boot != p->boot || a->parent_train != p->train ||
      a->parent_epoch != p->epoch || a->root_boot != r->boot ||
      a->root_epoch != path->source_epoch)
    return false;
  bool same = s->clock.bound && s->self == self && s->transmitter == tx &&
              rc7_path_same(&s->path, path);
  if (same && a->publication_floor < s->clock.admission.publication_floor)
    return false;
  uint32_t seen_publication = s->clock.publication_high;
  uint16_t seen_event = s->clock.event_high;
  bool event_seen = s->clock.event_seen;
  if (!same)
    rc5_init(&s->clock, &routes, own);
  if (!rc5_bind(&s->clock, a))
    return false;
  if (same) {
    /* A renewed floor fences new originals. It must not pretend that a
     * higher publication was already received and suppress valid follow-ups
     * for originals saved before the renewal. */
    s->clock.publication_high = seen_publication;
    s->clock.event_high = seen_event;
    s->clock.event_seen = event_seen;
  }
  s->clock.routes = routes;
  s->path = *path;
  s->self = self;
  s->transmitter = tx;
  return true;
}
static bool fresh(struct rc7_receiver *s, uint64_t tick, uint64_t ns,
                  uint64_t expires) {
  uint64_t lo, hi;
  if (!rc5_coarse_interval(&s->clock, tick, &lo, &hi) || hi > UINT64_MAX - 100000) {
    HT1_MATCH_NOTE(HT1_GAP_FRESHNESS);
    return false;
  }
  if (ns < (lo > 100000 ? lo - 100000 : 0) || ns > hi + 100000) {
    HT1_MATCH_NOTE(HT1_GAP_FRESHNESS);
    return false;
  }
  if (expires <= hi) {
    HT1_MATCH_NOTE(HT1_GAP_SOURCE_EXPIRED);
    return false;
  }
  return true;
}
bool rc7_receive(struct rc7_receiver *s, const struct rc7_packet *p,
                 uint64_t rx, uint16_t event, uint8_t channel, uint64_t now) {
  struct rc5_state *c = s ? &s->clock : NULL;
  if (!c || !c->bound || !packet_valid(p, &s->path) ||
      now >= c->context_until || rx > now || now - rx >= 8000000 ||
      channel > 36 || p->publication < c->publication_high) {
    if (c) {
      ++c->rejected;
#ifdef R2_TIMING_DIAGNOSTICS
      const unsigned flags=(!c->bound || now >= c->context_until ? HT1_GAP_PERMISSION : 0) |
          (rx > now || now - rx >= 8000000 ? HT1_GAP_TIMESTAMP_AGE : 0) |
          (p && p->publication < c->publication_high ? HT1_GAP_PUBLICATION : 0);
      HT1_MATCH_NOTE(flags ? flags : HT1_GAP_SCOPE);
#endif
    }
    return false;
  }
  bool accepted = false;
  for (unsigned i = 0; i < p->count; i++)
    for (unsigned j = 0; j < RC5_HISTORY; j++) {
      struct rc5_pending *q = &c->pending[j];
      const struct rc5_correction *k = &p->correction[i];
      if (!q->used || q->packet.publication != k->publication ||
          q->event != k->event || q->channel != k->channel)
        continue;
      const bool stale = now < q->rx || now - q->rx >= 8000000;
      if (stale || !fresh(s, q->rx, k->tx_ns, q->packet.origin.expires)) {
        q->used = false;
        ++c->rejected;
        HT1_MATCH_NOTE(stale ? HT1_GAP_TIMESTAMP_AGE : 0);
        continue;
      }
      uint64_t lo, hi;
      const bool interval = rc5_coarse_interval(c, now, &lo, &hi);
      if (!interval || hi >= q->packet.origin.expires) {
        q->used = false;
        ++c->rejected;
        HT1_MATCH_NOTE(interval ? HT1_GAP_SOURCE_EXPIRED : HT1_GAP_FRESHNESS);
        continue;
      }
      if ((!c->reference.valid || q->rx > c->reference.rx) &&
          k->tx_ns >= c->last_parent_ns) {
        struct rc5_reference *ref = &c->reference;
        ref->origin = q->packet.origin;
        ref->rx = q->rx;
        ref->completed_at = now;
        ref->generation = k->generation;
        ref->age_us = k->age_us;
        ref->parent_tx_ns = k->tx_ns;
        ref->bound = k->bound;
        ref->valid = true;
        ref->original_available = q->available;
        ref->followup_rx = rx;
        ref->publication = k->publication;
        ref->event = k->event;
        ref->channel = k->channel;
        memcpy(ref->proof, q->packet.proof, sizeof ref->proof);
        c->last_parent_ns = k->tx_ns;
        ++c->accepted;
        accepted = true;
        HT1_MATCH_NOTE(HT1_GAP_PAIR);
      } else {
        HT1_MATCH_NOTE(HT1_GAP_NONMONOTONIC);
      }
      q->used = false;
    }
  /* A renewal floor governs new originals, never previously admitted captures.
   */
  if (p->publication <= c->admission.publication_floor) {
    HT1_MATCH_NOTE(HT1_GAP_PUBLICATION);
    return accepted;
  }
  for (unsigned j = 0; j < RC5_HISTORY; j++) {
    struct rc5_pending *q = &c->pending[j];
    if (q->packet.publication == p->publication && q->event == event &&
        q->channel == channel) {
      HT1_MATCH_NOTE(HT1_GAP_PUBLICATION);
      return accepted;
    }
  }
  if (p->publication == c->publication_high && c->event_seen &&
      (uint16_t)(event - c->event_high) >= 32768) {
    ++c->rejected;
    HT1_MATCH_NOTE(HT1_GAP_PUBLICATION);
    return accepted;
  }
  c->publication_high = p->publication;
  c->event_high = event;
  c->event_seen = true;
  struct rc5_pending *q = &c->pending[c->head++ % RC5_HISTORY];
  if (q->used)
    ++c->evicted;
  *q = (struct rc5_pending){
      .packet = {.origin = p->origin, .publication = p->publication},
      .rx = rx,
      .available = now,
      .event = event,
      .channel = channel,
      .used = true};
  memcpy(q->packet.proof, p->proof, 16);
  HT1_MATCH_NOTE(HT1_GAP_ORIGINAL);
  return accepted;
}
#undef HT1_MATCH_NOTE

/* Deep connected capability uses fields that are zero in a capability.
 * Requests and responses carry its path MAC on the same authenticated ACL. */
static void deep_tail_write(uint8_t *wire, const uint8_t *tail) {
  static const unsigned offsets[] = {24, 40, 84};
  static const unsigned lengths[] = {8, 32, 16};
  for (unsigned i = 0; i < sizeof offsets / sizeof *offsets; ++i) {
    memcpy(wire + offsets[i], tail, lengths[i]);
    tail += lengths[i];
  }
}
static int deep_control_encode(uint8_t *out, const struct rc7_control *c,
                               const struct r2_group_config *g) {
  if (!out || !r2_group_valid(g) || !control_valid(c))
    return -EINVAL;
  control_header_write(out, c, g);
  out[0] = 215;
  out[6] = 9;
  if (c->type == RC7_CAPABILITY) {
    uint8_t tail[FullPathBytes - LegacyPathBytes];
    path_write(out + 112, &c->path, LegacyPathBytes);
    for (unsigned i = 3; i < RC_DYNAMIC_PATH_NODES; ++i)
      node_write(tail + (i - 3) * NodeBytes, &c->path.node[i]);
    deep_tail_write(out, tail);
  } else {
    if (rc7_path_mac(out + 112, &c->path, g))
      return -EINVAL;
    memset(out + 128, 0, 68);
  }
  r2_tz_put(out + 196, c->tz);
  return r2_group_mac(out + 200, g, "PTOBTZR9", out, 200);
}
static bool deep_prefix(const uint8_t *w, const struct r2_group_config *g) {
  return w[1] == 255 && w[2] == 255 && w[3] == 255 && w[4] == 'R' &&
         w[5] == 'Q' && w[8] == 5 && !(w[9] & ~3u) &&
         w[10] > RC7_LEGACY_DEPTH && w[10] <= RC_DYNAMIC_MAX_DEPTH &&
         GET(w + 12, 4) == g->epoch;
}
static int deep_control_decode(struct rc7_control *c, const uint8_t *w,
                               const struct rc7_path *scope,
                               const struct r2_group_config *g) {
  if (!c || w[0] != 215 || !r2_group_valid(g) || !deep_prefix(w, g))
    return -EINVAL;
  if (!r2_group_verify(w + 200, g, "PTOBTZR9", w, 200))
    return -EACCES;
  if (w[7] == RC7_CAPABILITY) {
    uint8_t canonical[112], tail[FullPathBytes - LegacyPathBytes];
    memcpy(canonical, w, sizeof canonical);
    memset(canonical + 24, 0, 8);
    memset(canonical + 40, 0, 32);
    memset(canonical + 84, 0, 16);
    control_header_read(c, canonical);
    memcpy(tail, w + 24, 8);
    memcpy(tail + 8, w + 40, 32);
    memcpy(tail + 40, w + 84, 16);
    for (unsigned i = 0; i < RC_DYNAMIC_PATH_NODES; ++i) {
      const uint8_t *node = i < 3 ? w + 112 + i * NodeBytes
                                  : tail + (i - 3) * NodeBytes;
      if (!node_read(&c->path.node[i], node))
        return -EINVAL;
    }
  } else {
    uint8_t digest[16];
    control_header_read(c, w);
    if (!scope || scope->depth != c->path.depth ||
        scope->source_epoch != c->path.source_epoch ||
        !zero(w + 128, 68) || rc7_path_mac(digest, scope, g) ||
        memcmp(digest, w + 112, sizeof digest))
      return -EACCES;
    c->path = *scope;
  }
  c->tz = r2_tz_get(w + 196);
  return control_valid(c) ? 0 : -EINVAL;
}

/* The TZ outer MAC covers the projected capability bytes directly. */
static void tz_locator_header_write(uint8_t *out, const struct rc7_control *c,
                                    const struct r2_group_config *g) {
  uint8_t canonical[112];
  control_header_write(canonical, c, g);
  unsigned at = 0;
  for (unsigned i = 0; i < 3; ++i) {
    memcpy(out + at, canonical + cap_offset[i], cap_length[i]);
    at += cap_length[i];
  }
  out[0] = 147;
}
static void tz_locator_header_read(struct rc7_control *c, const uint8_t *w) {
  uint8_t canonical[112] = {0};
  unsigned at = 0;
  for (unsigned i = 0; i < 3; ++i) {
    memcpy(canonical + cap_offset[i], w + at, cap_length[i]);
    at += cap_length[i];
  }
  control_header_read(c, canonical);
  c->tz = r2_tz_get(w + 128);
}

int rc7_locator_decode_tz(struct rc7_control *c, uint8_t digest[16],
                          const uint8_t *w, size_t n,
                          const struct r2_group_config *g) {
  if (!c || !digest || !w || n != 148)
    return -EINVAL;
  memset(digest, 0, 16);
  if (w[6] != 9)
    return rc7_capability_decode_tz(c, w, n, g);
  if (w[0] != 147 || !r2_group_valid(g) || !deep_prefix(w, g) ||
      w[7] != RC7_CAPABILITY || (w[9] & ~2u) || w[11] || !zero(w + 116, 12))
    return -EINVAL;
  if (!r2_group_verify(w + 132, g, "PTOBTZC9", w, 132))
    return -EACCES;
  tz_locator_header_read(c, w);
  struct rc7_node *root = &c->path.node[0], *own = &c->path.node[w[10]];
  if (!node_read(root, w + 44) || !node_read(own, w + 72) ||
      !root->id || !root->boot || !root->train || !root->epoch || root->slot ||
      root->role || !own->id || !own->boot || !own->train || !own->epoch ||
      own->role != 1 || !own->slot || own->slot > RC7_RELAY_PHASES ||
      root->id == own->id || c->sender != own->id || c->sender_boot != own->boot ||
      !c->next_challenge || !c->path.source_epoch)
    return -EINVAL;
  memcpy(digest, w + 100, 16);
  return 0;
}

bool rc7_locator_matches(const struct rc7_control *c, const uint8_t digest[16],
                          const struct rc7_path *path,
                          const struct r2_group_config *g) {
  if (!c || !path)
    return false;
  if (c->path.depth <= RC7_LEGACY_DEPTH)
    return rc7_path_same(&c->path, path);
  uint8_t expected[16];
  return digest && c->path.depth == path->depth &&
         c->path.source_epoch == path->source_epoch &&
         !rc7_path_mac(expected, path, g) && !memcmp(digest, expected, 16) &&
         node_same(&c->path.node[0], &path->node[0]) &&
         node_same(&c->path.node[path->depth], &path->node[path->depth]);
}

int rc7_capability_encode_tz(uint8_t out[148], const struct rc7_control *c,
                             const struct r2_group_config *g) {
  if (!out || !r2_group_valid(g) || !control_valid(c) || c->type != RC7_CAPABILITY)
    return -EINVAL;
  tz_locator_header_write(out, c, g);
  bool deep = c->path.depth > RC7_LEGACY_DEPTH;
  out[6] = deep ? 9 : 8;
  if (deep) {
    node_write(out + 44, &c->path.node[0]);
    node_write(out + 72, &c->path.node[c->path.depth]);
    if (rc7_path_mac(out + 100, &c->path, g))
      return -EINVAL;
    memset(out + 116, 0, 12);
  } else {
    path_write(out + 44, &c->path, LegacyPathBytes);
  }
  r2_tz_put(out + 128, c->tz);
  return r2_group_mac(out + 132, g, deep ? "PTOBTZC9" : "PTOBTZC8", out, 132);
}
static bool shallow_prefix(const uint8_t *w, const struct r2_group_config *g) {
  return w[1] == 255 && w[2] == 255 && w[3] == 255 && w[4] == 'R' &&
         w[5] == 'Q' && w[6] == 8 && w[8] == 5 &&
         w[10] <= RC7_LEGACY_DEPTH && GET(w + 12, 4) == g->epoch;
}
static bool shallow_path_read(struct rc7_path *path, const uint8_t *wire) {
  for (unsigned i = 0; i < LegacyPathBytes / NodeBytes; ++i)
    if (!node_read(&path->node[i], wire + i * NodeBytes))
      return false;
  return true;
}
int rc7_capability_decode_tz(struct rc7_control *c, const uint8_t *w, size_t n,
                             const struct r2_group_config *g) {
  if (!c || !w || n != 148 || w[0] != 147 || !r2_group_valid(g) ||
      !shallow_prefix(w, g) || w[7] != RC7_CAPABILITY || (w[9] & ~2u) || w[11])
    return -EINVAL;
  if (!r2_group_verify(w + 132, g, "PTOBTZC8", w, 132))
    return -EACCES;
  tz_locator_header_read(c, w);
  return shallow_path_read(&c->path, w + 44) && control_valid(c) ? 0 : -EINVAL;
}

int rc7_control_encode_tz(uint8_t out[216], const struct rc7_control *c,
                           const struct r2_group_config *g) {
  if (c && c->path.depth > RC7_LEGACY_DEPTH)
    return deep_control_encode(out, c, g);
  if (!out || !r2_group_valid(g) || !control_valid(c))
    return -EINVAL;
  control_header_write(out, c, g);
  out[0] = 215;
  out[6] = 8;
  path_write(out + 112, &c->path, LegacyPathBytes);
  r2_tz_put(out + 196, c->tz);
  return r2_group_mac(out + 200, g, "PTOBTZR8", out, 200);
}
int rc7_control_decode_scoped_tz(struct rc7_control *c, const uint8_t *w,
                                  size_t n, const struct rc7_path *scope,
                                  const struct r2_group_config *g) {
  if (!c || !w || n != 216 || w[0] != 215 || !r2_group_valid(g))
    return -EINVAL;
  if (w[6] == 9)
    return deep_control_decode(c, w, scope, g);
  if (!shallow_prefix(w, g) || (w[9] & ~3u))
    return -EINVAL;
  if (!r2_group_verify(w + 200, g, "PTOBTZR8", w, 200))
    return -EACCES;
  control_header_read(c, w);
  c->tz = r2_tz_get(w + 196);
  return shallow_path_read(&c->path, w + 112) && control_valid(c) ? 0 : -EINVAL;
}
int rc7_control_decode_tz(struct rc7_control *c, const uint8_t *w, size_t n,
                           const struct r2_group_config *g) {
  return rc7_control_decode_scoped_tz(c, w, n, NULL, g);
}
