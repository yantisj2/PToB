/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
 * Post-decode simulation. No RF, authentication, oscillator or PLL model. */
#include "rc_dynamic.h"
#include "rc_gm_adapter.h"
#include "rc_phase_policy.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>

static struct rc7_receiver receiver;
#define timing receiver.clock
static struct rc5_clock local_clock;
static struct rc5_rate_fit fit = {.valid = true};
static struct rc5_origin current_origin;
static bool parent_relay, parent_known = true, holdover_expired;
static uint64_t parent_count0_at, discipline_at;
static void reset_local_fit(uint64_t hold) {
  local_clock = (struct rc5_clock){.hold_ticks = hold};
}
#include "owner.h"

static unsigned seed, trial, state, matches, fences;
static unsigned draw(void) {
  state ^= state << 13;
  state ^= state >> 17;
  state ^= state << 5;
  return state;
}
#define CHECK(expr)                                                            \
  do {                                                                         \
    if (!(expr)) {                                                             \
      fprintf(stderr, "seed %u trial %u line %d: %s\n", seed, trial, __LINE__, \
              #expr);                                                          \
      abort();                                                                 \
    }                                                                          \
  } while (0)

/* Inject compressed post-decode captures to wrap the history ring inside
 * one freshness window. These intervals deliberately stress storage, not RF. */
static void history(struct rc7_packet p, uint64_t start, uint16_t event) {
  unsigned count = RC5_HISTORY + 1 + draw() % 32;
  for (unsigned i = 0; i < count; i++) {
    p.publication = i + 1;
    uint64_t t = start + i * 100000;
    CHECK(!parent_receive_packet(&p, t, event + i, i % 37, t + 1));
  }
  CHECK(timing.evicted == count - RC5_HISTORY);
  uint64_t t = start + count * 100000;
  p.publication = count + 1;
  p.count = 2;
  unsigned older = draw() % (count - 1);
  unsigned newer = older + 1 + draw() % (count - older - 1);
  unsigned order = draw() % 2;
  for (unsigned k = 0; k < 2; k++) {
    unsigned i = k ? newer : older;
    p.correction[k ^ order] =
        (struct rc5_correction){.publication = i + 1,
                                .event = event + i,
                                .channel = i % 37,
                                .generation = 1,
                                .tx_ns = 1000000000 + i * 6250000,
                                .bound = RC5_UNKNOWN};
  }
  bool ok = parent_receive_packet(&p, t, event + count, 1, t + 1);
  CHECK(ok == (newer >= count - RC5_HISTORY));
  if (ok)
    CHECK(timing.reference.rx == start + newer * 100000 &&
          timing.reference.publication == newer + 1);
  unsigned accepted = timing.accepted;
  CHECK(!parent_receive_packet(&p, t, event + count, 1, t + 2));
  CHECK(timing.accepted == accepted);
}
static void run(void) {
  unsigned depth = 1 + draw() % 4;
  bool tx = draw() % 2;
  unsigned parent = depth - tx;
  struct rc7_path path = {.depth = parent, .source_epoch = 3};
  for (unsigned i = 0; i <= parent; i++)
    path.node[i] = (struct rc7_node){
        .id = i + 1,
        .boot = i + 2,
        .epoch = 4,
        .train = 1,
        .role = i > 0,
        .slot = i ? rc7_next_phase(path.node[i - 1].slot) : 0};
  const struct rc7_node *n = &path.node[parent];
  uint64_t start = UINT64_C(4294967296) - draw() % 1000000;
  struct rc5_admission a = {.parent_boot = n->boot,
                            .parent_epoch = 4,
                            .parent_train = 1,
                            .root_boot = 2,
                            .root_epoch = 3,
                            .now_tick = start,
                            .root_lo_ns = 999900000,
                            .root_hi_ns = 1000100000,
                            .root_expires_ns = 2500000000};
  receiver = (struct rc7_receiver){0};
  CHECK(rc7_bind(&receiver, &path, 99, tx, rc7_next_phase(n->slot), &a));
  select_hold(depth);
  uint64_t hold = depth >= 2 ? 12000000 : 8000000;
  CHECK(local_clock.hold_ticks == hold);
  parent_relay = parent != 0;
  parent_count0_at = 0;
  struct rc7_packet p = {.sender = n->id,
                         .boot = n->boot,
                         .train = 1,
                         .epoch = 4,
                         .slot = n->slot,
                         .depth = parent,
                         .publication = 1,
                         .origin = {.root = 1,
                                    .boot = 2,
                                    .epoch = 3,
                                    .issued = 1000000000,
                                    .expires = 2500000000}};
  uint16_t event = draw() % 2 ? UINT16_MAX : (uint16_t)draw();
  if (trial % 8 == 0) {
    history(p, start, event);
    parent_count0_at = 0;
    receiver = (struct rc7_receiver){0};
    CHECK(rc7_bind(&receiver, &path, 99, tx, rc7_next_phase(n->slot), &a));
  }
  uint8_t ch = draw() % 37;
  unsigned fault = draw() % 12;
  uint64_t delay = 1 + draw() % 50000;
  uint32_t age = draw() % 375001;
  uint64_t rx = start + 1000000;
  uint64_t now = rx + draw() % 50000;
  if (fault == 9) {
    /* Source expiry exactly at the upper coarse bound on completion. */
    uint64_t lo;
    CHECK(rc5_coarse_interval(&timing, now, &lo, &p.origin.expires));
  }
  if (fault != 0) {
    CHECK(!parent_receive_packet(&p, start, event, ch, start + delay));
    CHECK(!parent_receive_packet(&p, start, event, ch, start + delay + 1));
    CHECK(timing.head == 1);
  }
  p.publication = 2;
  p.count = 1;
  p.correction[0] = (struct rc5_correction){.publication = 1,
                                            .event = event,
                                            .channel = ch,
                                            .generation = 1,
                                            .tx_ns = 1000000000,
                                            .age_us = age,
                                            .bound = RC5_UNKNOWN};
  switch (fault) {
  case 0:
    break; /* Missing original. */
  case 1:
    p.correction[0].event++;
    break;
  case 2:
    p.correction[0].channel = (ch + 1) % 37;
    break;
  case 3:
    p.epoch++;
    break;
  case 4:
    p.origin.epoch++;
    break;
  case 5:
    p.train++;
    break;
  case 6:
    now = start + 8000000;
    break;
  case 7:
    now = timing.context_until;
    rx = now - 1;
    break;
  case 8:
    now = start + 7999999;
    break;
  default:
    break;
  }
  bool ok = parent_receive_packet(&p, rx, event + 1, ch, now);
  CHECK(ok == (fault == 8 || fault >= 10));
  CHECK(timing.accepted == (unsigned)ok);
  if (!ok) {
    CHECK(!timing.reference.valid);
    return;
  }
  matches++;
  CHECK(timing.reference.rx == start && timing.reference.completed_at == now);
  CHECK(timing.reference.original_available == start + delay);
  CHECK(!parent_receive_packet(&p, rx, event + 1, ch, now + 1));
  CHECK(timing.accepted == 1);
  struct rc5_rate rate = {.capture_ns = RC5_UNKNOWN};
  CHECK(rc5_clock_discipline(&local_clock, &timing, &fit, &rate));
  struct rc5_stamp stamp;
  CHECK(!rc5_clock_capture(&local_clock, &timing, now - 1, &stamp));
  CHECK(rc5_clock_capture(&local_clock, &timing, now + hold - 1, &stamp));
  CHECK(!rc5_clock_capture(&local_clock, &timing, now + hold, &stamp));
  CHECK(!rc5_clock_capture(&local_clock, &timing, now + hold + 1, &stamp));

  /* Seed a tracking PLL to isolate the service gate from acquisition. */
  local_clock.map[0].continuous = true;
  discipline_at = now;
  current_origin = timing.reference.origin;
  bool serving = precision_map_at(now, &stamp);
  CHECK(serving == (stamp.state == RC5_LOCKED));
  if (serving) {
    fences++;
    current_origin.expires = stamp.ns;
    CHECK(!precision_map_at(now, &stamp));
    current_origin = timing.reference.origin;
    p.count = 0;
    p.publication = 3;
    CHECK(!parent_receive_packet(&p, now + 1, event + 2, ch, now + 1));
    CHECK(parent_count0_at == now + 1 && !precision_map_at(now + 1, &stamp));
    p.publication = 2; /* Older carrier cannot undo the withdrawal. */
    p.count = 1;
    CHECK(!parent_receive_packet(&p, rx, event + 1, ch, now + 2));
    CHECK(parent_count0_at == now + 1);
  }
  /* Saturating session clipping even across the end of uint64_t. */
  uint64_t left = draw() % (hold * 2), at = UINT64_MAX - left;
  CHECK(rc_map_hold_until(at, at, hold, UINT64_MAX) ==
        (left < hold ? UINT64_MAX : at + hold));
}
int main(int argc, char **argv) {
  assert(argc == 3);
  seed = state = (unsigned)strtoul(argv[1], NULL, 10);
  unsigned count = (unsigned)strtoul(argv[2], NULL, 10);
  for (trial = 0; trial < count; trial++)
    run();
  printf("{\"seed\":%u,\"cases\":%u,\"matches\":%u,\"withdrawals\":%u,"
         "\"hardware\":false}\n",
         seed, count, matches, fences);
}
