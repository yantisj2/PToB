/* SPDX-License-Identifier: Apache-2.0 */
#pragma once
#include "group_auth.h"
#include "precision_codec.h"
#include "relay_codec.h"
int r2_group_slot(const uint64_t ids[4], uint64_t id);
/* GRv3 authenticates the original held horizon and budget. */
int r2_group_origin_sign3(uint8_t proof[32],const struct r2_relay_origin *,
 const struct r2_group_config *,const uint64_t ids[4]);
int r2_group_relay_encode3(uint8_t ad[190],const struct r2_relay_packet *,
 const uint8_t proof[32],const struct r2_group_config *,const uint64_t ids[4]);
int r2_group_relay_decode3(struct r2_relay_packet *,const uint8_t *,size_t,
 const struct r2_group_config *,const uint64_t ids[4]);
