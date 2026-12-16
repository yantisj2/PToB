// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Local trial. A terminal notice for one admitted PA path. No timing fields.
#pragma once
#include "r2/rc7/protocol/rc_dynamic.h"
#include <string.h>

static inline bool withdrawal_encode(uint8_t out[190], const struct rc7_path *path,
    unsigned failed_depth, uint32_t publication,const struct r2_group_config *group) {
  if (!rc7_path_valid(path) || !failed_depth || failed_depth>path->depth || !publication)
    return false;
  memset(out,0,190);
  out[0]=189;out[1]=out[2]=out[3]=255;out[4]='R';out[5]='W';out[6]=1;
  out[7]=failed_depth;r2_group_put(out+8,group->epoch,4);
  const struct rc7_node *own=&path->node[path->depth];
  r2_group_put(out+12,path->node[0].id,8);
  r2_group_put(out+20,path->node[0].boot,8);
  r2_group_put(out+28,path->source_epoch,4);
  if(rc7_path_mac(out+32,path,group))return false;
  r2_group_put(out+88,own->id,8);out[96]=path->depth;out[97]=own->slot;
  r2_group_put(out+98,own->boot,8);r2_group_put(out+106,own->train,4);
  r2_group_put(out+110,publication,4);r2_group_put(out+114,own->epoch,4);
  out[172]=5;
  return !r2_group_mac(out+174,group,"RC7WDRAW",out,174);
}
static inline bool withdrawal_receive(const uint8_t *in,size_t len,const struct rc7_receiver *receiver,
    uint64_t tick,const struct r2_group_config *group) {
  if(len!=190 || !receiver->clock.bound || tick<receiver->clock.admission.now_tick ||
     tick>=receiver->clock.context_until || !in[7] || in[7]>receiver->path.depth)
    return false;
  uint32_t pub=(uint32_t)r2_group_get(in+110,4);
  if(pub<=receiver->clock.publication_high || pub<=receiver->clock.admission.publication_floor)
    return false;
  uint8_t expected[190];
  return withdrawal_encode(expected,&receiver->path,in[7],pub,group) &&
         !memcmp(in,expected,174) && r2_group_verify(in+174,group,"RC7WDRAW",in,174);
}
