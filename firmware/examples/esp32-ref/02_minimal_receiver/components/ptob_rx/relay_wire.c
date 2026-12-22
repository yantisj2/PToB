// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Receive-only RQ7 coarse revision 8 and RC7 profile 5. All integers little endian.
#include "relay_wire.h"
#include <string.h>

static bool zeros(const uint8_t *p, unsigned n)
{
    while (n--)
        if (*p++) return false;
    return true;
}

static bool header(const PtobTrust *t, const uint8_t *p, unsigned type)
{
    return p[1] == 255 && p[2] == 255 && p[3] == 255 && p[4] == 'R' && p[5] == 'Q' && p[6] == 8 &&
           p[7] == type && p[8] == 5 && !p[11] && ptob_get_le(p + 12, 4) == t->epoch && p[10] >= 1 &&
           p[10] <= 2;
}

bool ptob_relay_locator(const PtobTrust *t, uint64_t self, const uint8_t *ad, size_t len, PtobLocator *out)
{
    // T096/HT1 SID 13 contains flags, the service UUID, one RQ7 capability
    // and M1 in a single report. Bind the mesh ID to this capability only.
    static const uint8_t prefix[] = {
        2, 1, 6, 17, 7,
        0x07, 0x00, 0xbc, 0x51, 0xe2, 0xd4, 0x38, 0x8c,
        0x94, 0x4a, 0xc4, 0x76, 0x38, 0xe5, 0xf6, 0x48,
        149, 255
    };
    static const uint8_t m1[] = {13, 255, 255, 255, 'M', '1'};
    enum { CAP_BYTES = 148, MESH_AT = sizeof prefix + CAP_BYTES + sizeof m1 };
    if (!ad || len != MESH_AT + 8 || memcmp(ad, prefix, sizeof prefix) ||
        memcmp(ad + MESH_AT - sizeof m1, m1, sizeof m1))
        return false;
    const uint8_t *p = ad + sizeof prefix;
    const uint64_t mesh = ptob_get_le(ad + MESH_AT, 8);
    if (!mesh || p[0] != CAP_BYTES - 1 || !header(t, p, 1)) return false;
    if ((p[9] & ~2u) || !ptob_get_le(p + 32, 8) || !ptob_get_le(p + 40, 4) ||
        !ptob_authentic(t, mesh, "PTOBTZC8", p, 132, p + 132))
        return false;
    PtobLocator a = {.mesh = mesh,
                     .root = ptob_get_le(p + 44, 8),
                     .depth = p[10],
                     .source_epoch = (uint32_t)ptob_get_le(p + 40, 4),
                     .parent = ptob_get_le(p + 16, 8),
                     .parent_boot = ptob_get_le(p + 24, 8)};
    memcpy(a.path, p + 44, sizeof a.path);
    for (unsigned j = 0; j <= a.depth; ++j) {
        const uint8_t *node = a.path + 28 * j;
        uint64_t id = ptob_get_le(node, 8);
        if (!id || id == self || !ptob_get_le(node + 8, 8) || !ptob_get_le(node + 16, 4) ||
            !ptob_get_le(node + 20, 4) || node[25] != (j != 0) || node[26] || node[27] || node[24] > 3 ||
            (j ? node[24] <= node[-4] : node[24] != 0))
            return false;
        for (unsigned k = 0; k < j; ++k)
            if (id == ptob_get_le(a.path + 28 * k, 8)) return false;
    }
    const uint8_t *last = a.path + 28 * a.depth;
    if (a.parent != ptob_get_le(last, 8) || a.parent_boot != ptob_get_le(last + 8, 8) ||
        (a.depth == 1 && !zeros(last + 28, 28)))
        return false;
    a.parent_train = (uint32_t)ptob_get_le(last + 16, 4);
    a.parent_epoch = (uint32_t)ptob_get_le(last + 20, 4);
    *out = a;
    return true;
}

static bool control(const PtobTrust *t, const PtobLocator *a, const uint8_t *p, unsigned kind)
{
    return p[0] == 215 && header(t, p, kind) && p[10] == a->depth && ptob_get_le(p + 16, 8) == a->parent &&
           ptob_get_le(p + 32, 8) == a->parent_boot && ptob_get_le(p + 80, 4) == a->source_epoch &&
           !memcmp(p + 112, a->path, 84) && ptob_get_le(p + 72, 8) &&
           ptob_authentic(t, a->mesh, "PTOBTZR8", p, 200, p + 200);
}

bool ptob_relay_request(const PtobTrust *t, const PtobLocator *a, PtobDemand *d, const uint8_t cap[216],
                        uint8_t out[216])
{
    if (!control(t, a, cap, 1) || (cap[9] & ~2u) || !zeros(cap + 24, 8) || !zeros(cap + 40, 32) ||
        !zeros(cap + 84, 28) || !d->client || !d->boot || !d->nonce || !d->sequence ||
        ptob_get_le(cap + 72, 8) <= d->challenge)
        return false;
    d->challenge = ptob_get_le(cap + 72, 8);
    memset(out, 0, 216);
    memcpy(out, cap, 16);
    out[7] = 2;
    out[9] = 0;
    ptob_put_le(out + 16, 8, d->client);
    ptob_put_le(out + 24, 8, a->parent);
    ptob_put_le(out + 32, 8, d->boot);
    ptob_put_le(out + 40, 8, a->parent_boot);
    ptob_put_le(out + 48, 8, d->challenge);
    ptob_put_le(out + 56, 8, d->nonce);
    ptob_put_le(out + 64, 4, d->sequence);
    ptob_put_le(out + 68, 4, PTOB_RELAY_LEASE_US);
    ptob_put_le(out + 80, 4, a->source_epoch);
    memcpy(out + 112, a->path, 84);
    out[199] = 128; // Unknown TZ.
    return ptob_sign(t, a->mesh, "PTOBTZR8", out, 200, out + 200);
}

PtobReply ptob_relay_reply(const PtobTrust *t, const PtobLocator *a, const PtobDemand *d,
                           const uint8_t p[216], uint64_t now, PtobGmAnchor *out)
{
    const uint64_t lease = ptob_get_le(p + 68, 4);
    if (!d->sent_us || now < d->sent_us || now - d->sent_us >= 2000000 || !control(t, a, p, 3) ||
        p[9] > 1 || ptob_get_le(p + 24, 8) != d->client || ptob_get_le(p + 40, 8) != d->boot ||
        ptob_get_le(p + 48, 8) != d->challenge || ptob_get_le(p + 56, 8) != d->nonce ||
        ptob_get_le(p + 64, 4) != d->sequence || lease > PTOB_RELAY_LEASE_US || lease <= now - d->sent_us ||
        d->sent_us > UINT64_MAX - lease)
        return RQ_INVALID;
    if (!p[9]) return zeros(p + 84, 28) ? RQ_PENDING : RQ_INVALID;
    const uint64_t lo = ptob_get_le(p + 88, 8), hi = ptob_get_le(p + 96, 8), end = ptob_get_le(p + 104, 8);
    const uint64_t guard = (now - d->sent_us) * 1001;
    if (!ptob_get_le(p + 84, 4) || hi < lo || end > INT64_MAX || end <= hi || end - hi > 1650000000 ||
        end - hi <= guard || hi - lo > 1200000000 || hi - lo + guard > 1200000000)
        return RQ_INVALID;
    const uint64_t radius = (hi - lo + guard + 1) / 2;
    // This is the relative root coordinate. UTC offset comes from the signed origin.
    *out = (PtobGmAnchor){.boot = ptob_get_le(a->path + 8, 8),
                          .epoch = a->source_epoch,
                          .train = a->parent_train,
                          .utc_ns = lo + radius,
                          .received_us = now,
                          .uncertainty_us = (uint32_t)((radius + 999) / 1000),
                          .bootstrap_until_us = now + (end - hi - guard) / 1002,
                          .lease_until_us = d->sent_us + lease,
                          .publication_floor = (uint32_t)ptob_get_le(p + 84, 4)};
    return RQ_READY;
}

bool ptob_rc7_read(const PtobTrust *t, const PtobLocator *a, const uint8_t *p, size_t n, PtobFrame *out)
{
    if (n != 190 || !a->depth || a->depth > 2 || p[0] != 189 || p[1] != 255 || p[2] != 255 || p[3] != 255 ||
        p[4] != 'R' || p[5] != 'C' || p[6] != 7 || p[7] > 2 || ptob_get_le(p + 8, 4) != t->epoch ||
        ptob_get_le(p + 12, 8) != a->root || ptob_get_le(p + 20, 8) != ptob_get_le(a->path + 8, 8) ||
        ptob_get_le(p + 28, 4) != a->source_epoch || ptob_get_le(p + 88, 8) != a->parent ||
        p[96] != a->depth || p[97] != a->path[28 * a->depth + 24] ||
        ptob_get_le(p + 98, 8) != a->parent_boot || ptob_get_le(p + 106, 4) != a->parent_train ||
        ptob_get_le(p + 114, 4) != a->parent_epoch || p[172] != 5 || p[173])
        return false;
    uint8_t path[89], body[190];
    ptob_put_le(path, 4, a->source_epoch);
    path[4] = a->depth;
    memcpy(path + 5, a->path, 84);
    if (!ptob_sign(t, a->mesh, "RC7PATHS", path, 89, body)) return false;
    memcpy(body + 16, p, 174);
    if (!ptob_authentic(t, a->mesh, "RC7PACKT", body, 190, p + 174) ||
        !ptob_authentic(t, a->mesh, "RC7ORIGN", p + 12, 60, p + 72))
        return false;
    PtobFrame f = {.boot = ptob_get_le(p + 20, 8),
                   .epoch = a->source_epoch,
                   .train = a->parent_train,
                   .created_ns = ptob_get_le(p + 32, 8),
                   .expires_ns = ptob_get_le(p + 40, 8),
                   .utc_offset_ns = ptob_get_le(p + 48, 8),
                   .publication = (uint32_t)ptob_get_le(p + 110, 4),
                   .capture_epoch = a->parent_epoch,
                   .count = p[7]};
    if (!f.publication || f.created_ns >= f.expires_ns || f.expires_ns > INT64_MAX ||
        f.expires_ns - f.created_ns > 1650000000 || f.utc_offset_ns > INT64_MAX - f.expires_ns ||
        ptob_get_le(p + 56, 8) > f.created_ns || !zeros(p + 64, 8) ||
        !zeros(p + 118 + 27 * f.count, 27 * (2 - f.count)))
        return false;
    for (unsigned i = 0; i < f.count; ++i) {
        const uint8_t *v = p + 118 + 27 * i;
        PtobCorrection *c = &f.correction[i];
        c->publication = (uint32_t)ptob_get_le(v, 4);
        c->event = (uint16_t)ptob_get_le(v + 4, 2);
        c->channel = v[6];
        c->inherited_us = (uint32_t)ptob_get_le(v + 11, 4);
        c->tx_ns = ptob_get_le(v + 15, 8);
        if (!c->publication || c->publication >= f.publication || c->channel > 36 ||
            !ptob_get_le(v + 7, 4) || !c->tx_ns || c->tx_ns > INT64_MAX || (i && !memcmp(v, p + 118, 7)))
            return false;
    }
    *out = f;
    return true;
}
