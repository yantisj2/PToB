/* Copyright 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include "group_auth.h"
#include "rc_admission_policy.h"
#include <string.h>

/* G1 is an untrusted hint. A canonical address filters irrelevant meshes
 * before trying them. Only a new JOIN and proof can authorize time. */
static inline uint64_t rc_mesh_g1(const struct r2_group_config *trust,
    const uint8_t *p, size_t len, bool connectable, const uint8_t addr[6],
    uint64_t self)
{
    if (len != 23 || p[0] != 'G' || p[1] != '1' ||
        !rc_admission_g1_direct(p[2], connectable) ||
        r2_group_get(p + 11, 4) != trust->epoch)
        return 0;
    struct r2_group_config trial = *trust;
    trial.id = r2_group_get(p + 3, 8);
    uint64_t sender = r2_group_get(p + 15, 8);
    if (!trial.id || !sender || sender == self)
        return 0;
    uint8_t expected[16];
    r2_group_pair_key(expected, &trial, sender, sender);
    expected[5] |= 0xc0;
    return memcmp(expected, addr, 6) ? 0 : trial.id;
}

/* A running mesh may be replaced only by draining and configuring a new
 * owner. Repeated hints never extend the original acquisition deadline. */
struct rc_mesh_trial { uint64_t until, request; };
static inline void rc_mesh_offer(struct rc_mesh_trial *s,uint64_t current,
    uint64_t observed,uint64_t now,uint64_t budget)
{
    if (!observed || s->request || now < s->until) return;
    if (observed != current) s->request=observed;
    else if (!s->until) s->until=now+budget;
}

int r2_platform_discover(struct r2_group_config *, uint64_t self, bool cold);
int r2_gm7_mesh_select(uint64_t mesh);
uint64_t r2_gm7_mesh_request(void);
void r2_dynamic_mesh_begin(void);
int r2_platform_rebind(const struct r2_group_config *, uint64_t self);
uint64_t r2_dynamic_mesh_request(void);
