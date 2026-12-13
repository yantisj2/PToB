/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "rc_dynamic.h"
#include "rc_slots.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static struct rc7_path path_at(uint8_t depth) {
  const uint8_t phases[] = {0, 1, 2, 3, 1};
  struct rc7_path path = {.source_epoch = 7, .depth = depth};
  for (unsigned i = 0; i <= depth; ++i)
    path.node[i] = (struct rc7_node){.id = 10 + i, .boot = 20 + i,
       .train = 30 + i, .epoch = 40 + i, .slot = phases[i], .role = i != 0};
  return path;
}

static void exchange(uint8_t depth, const struct r2_group_config *group) {
  struct rc7_path path = path_at(depth);
  struct rc7_path changed = path;
  changed.node[1].boot++;
  struct rc7_control cap = {.type = RC7_CAPABILITY, .path = path,
    .sender = path.node[depth].id, .sender_boot = path.node[depth].boot,
    .publishing = true, .next_challenge = 10, .tz = r2_tz_manual()};
  struct rc7_control decoded;
  uint8_t locator[148], control[216], timing[190], digest[16];
  assert(rc7_path_valid(&path));
  assert(!rc7_capability_encode_tz(locator, &cap, group));
  assert(locator[6] == 9);
  assert(!rc7_locator_decode_tz(&decoded, digest, locator, sizeof locator, group));
  assert(!rc7_path_valid(&decoded.path));
  assert(rc7_locator_matches(&decoded, digest, &path, group));
  assert(!rc7_locator_matches(&decoded, digest, &changed, group));
  assert(rc7_capability_decode_tz(&decoded, locator, sizeof locator, group));
  for (unsigned i = 0; i < sizeof locator; i++) {
    locator[i] ^= 1;
    assert(rc7_locator_decode_tz(&decoded, digest, locator, sizeof locator, group));
    locator[i] ^= 1;
  }
  assert(!rc7_control_encode_tz(control, &cap, group));
  assert(!rc7_control_decode_tz(&decoded, control, sizeof control, group));
  assert(rc7_path_same(&decoded.path, &path));
  for (unsigned i = 0; i < sizeof control; i++) {
    control[i] ^= 1;
    assert(rc7_control_decode_tz(&decoded, control, sizeof control, group));
    control[i] ^= 1;
  }
  struct rc7_control request = {.type = RC7_REQUEST, .path = path, .sender = 91,
    .sender_boot = 92, .target = cap.sender, .target_boot = cap.sender_boot,
    .challenge = 10, .nonce = 11, .sequence = 12, .lease_us = 1000000};
  assert(!rc7_control_encode_tz(control, &request, group));
  assert(rc7_control_decode_tz(&decoded, control, sizeof control, group));
  assert(rc7_control_decode_scoped_tz(&decoded, control, sizeof control, &changed, group));
  assert(!rc7_control_decode_scoped_tz(&decoded, control, sizeof control, &path, group));
  assert(decoded.nonce == request.nonce && rc7_path_same(&decoded.path, &path));
  request.sender = path.node[1].id;
  assert(rc7_control_encode_tz(control, &request, group));

  struct rc7_control response = {.type = RC7_RESPONSE, .path = path,
    .sender = cap.sender, .sender_boot = cap.sender_boot, .target = 91, .target_boot = 92,
    .challenge = 10, .nonce = 11, .sequence = 12, .lease_us = 1000000,
    .ready = true, .next_challenge = 13, .publication_floor = 1,
    .root_lo_ns = 1, .root_hi_ns = 1000000, .source_expires_ns = 100000000};
  assert(!rc7_control_encode_tz(control, &response, group));
  assert(!rc7_control_decode_scoped_tz(&decoded, control, sizeof control, &path, group));
  assert(decoded.ready && decoded.source_expires_ns == response.source_expires_ns);
  assert(rc7_control_decode_scoped_tz(&decoded, control, sizeof control, &changed, group));

  const struct rc7_node *last = &path.node[depth];
  struct rc5_admission admission = {.root_boot = path.node[0].boot,
    .root_epoch = path.source_epoch, .parent_boot = last->boot,
    .parent_train = last->train, .parent_epoch = last->epoch, .root_lo_ns = 1,
    .root_hi_ns = 1000000, .root_expires_ns = 100000000};
  struct rc7_receiver receiver = {0};
  assert(rc7_bind(&receiver, &path, 91, false, 255, &admission));
  assert(rc7_bind(&receiver, &path, 91, true, rc7_next_phase(last->slot), &admission) ==
         (depth < RC_DYNAMIC_MAX_DEPTH));

  struct rc7_packet packet = {.origin = {.root = path.node[0].id,
    .boot = path.node[0].boot, .epoch = 7, .issued = 1, .expires = 100000000},
    .sender = last->id, .boot = last->boot, .train = last->train, .epoch = last->epoch,
    .depth = depth, .slot = last->slot, .publication = 2};
  assert(!rc7_origin_sign(packet.proof, &packet.origin, group));
  assert(!rc7_encode(timing, &packet, &path, group));
  assert(!rc7_decode(&packet, timing, sizeof timing, &path, group));
  assert(rc7_decode(&packet, timing, sizeof timing, &changed, group));
}

static void rate_window(void) {
  struct rc5_rate_fit fit={0};
  struct rc5_reference ref={.valid=true};
  for(unsigned i=0;i<48;i++){
    /* Uneven packet loss, a wrapped ring and a +1000 ppb receiver. */
    uint64_t k=i+i/3;
    ref.rx=100+k*1000001;
    ref.parent_tx_ns=1000+k*62500000;
    bool ready=rc5_rate_add(&fit,&ref);
    assert(ready==(k>=8));
    if(ready)assert(fit.valid && fit.ppb==1000);
  }
  assert(!rc5_rate_add(&fit,&ref) && fit.valid);
  ref.rx+=1000001+4;
  ref.parent_tx_ns+=62500000;
  assert(rc5_rate_add(&fit,&ref));
  /* A single 250 ns endpoint error must not steer the entire clock. */
  assert(fit.ppb>1000 && fit.ppb<1100);
  uint32_t rms;
  assert(rc5_rate_rms(&fit,&rms) && rms>0);
  ref.rx+=2000000;
  ref.parent_tx_ns+=62500000;
  assert(!rc5_rate_add(&fit,&ref) && !fit.valid);
  assert(!rc5_rate_rms(&fit,&rms));
}

int main(void) {
  rate_window();
  struct r2_group_config group = {.id = 23, .epoch = 19, .psk = {1}};
  exchange(3, &group);
  exchange(4, &group);
  struct rc7_path path = path_at(4);
  assert(!rc7_can_extend(&path));
  path.node[4].slot = path.node[3].slot;
  assert(!rc7_path_valid(&path));
  path = path_at(4);
  path.depth = 5;
  assert(!rc7_path_valid(&path));
  assert(rc7_phase_steps(3, 1) * RC7_PHASE_NS == 31250000);

  struct rc_slots slots;
  /* Both extendable phases are occupied. A free phase 3 would strand RC1. */
  rc_slots_init(&slots, 1, 0);
  slots.preferred_max_slot = 2;
  assert(rc_slots_begin(&slots, 0, false, 0));
  rc_slots_listen(&slots, 0, true);
  for (uint64_t at = 1; at <= 2; ++at) {
    rc_slots_seen(&slots, 1, -50, at);
    rc_slots_seen(&slots, 2, -76, at);
  }
  rc_slots_listen(&slots, RC_SLOT_STARTUP_SCAN_US, true);
  assert(rc_slots_finish(&slots, RC_SLOT_STARTUP_SCAN_US, 0));
  assert(slots.target == 2 && slots.available);
  path = path_at(1);
  path.node[1].slot = slots.target;
  assert(rc7_path_valid(&path) && rc7_can_extend(&path));
  path.node[1].slot = 3;
  assert(rc7_path_valid(&path) && !rc7_can_extend(&path));

  rc_slots_init(&slots, 1, 3);
  slots.cyclic = true;
  assert(rc_slots_begin(&slots, 0, false, 0));
  rc_slots_listen(&slots, 0, true);
  for (uint64_t at = 1; at <= 2; ++at) {
    rc_slots_seen(&slots, 1, -50, at);
    rc_slots_seen(&slots, 2, -76, at);
  }
  rc_slots_listen(&slots, RC_SLOT_STARTUP_SCAN_US, true);
  assert(rc_slots_finish(&slots, RC_SLOT_STARTUP_SCAN_US, 0));
  assert(slots.target == 2);
  puts("PASS RC3/RC4 full lineage, scoped control, timing MAC, terminal role and phase reuse");
}
