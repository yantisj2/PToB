/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "runtime.h"
#include <string.h>

_Static_assert(PS_DATA + PS_ROWS * PS_ROW == PS_COMMIT, "page geometry");

static bool target_ok(enum ps_target t) { return t >= PS_T096 && t <= PS_TWATCH; }

bool ps_offset(enum ps_target t, enum ps_kind k, unsigned bank, uint32_t *offset)
{
    if (!target_ok(t) || bank > 1 || !offset) return false;
    uint32_t base;
    if (k == PS_ENROLL) base = (t == PS_T096 || t == PS_HT1) ? 0xdf000 : 0;
#ifdef R2_USB_MINIMAP
    else if (t == PS_HT1 && k == PS_MAP) base = 0xd5000;
#endif
    else if (t == PS_HT1) return false;
    else if (k == PS_MAP) base = t == PS_T096 ? 0xd5000 : 0x4000;
    else if (k == PS_PREFS && t != PS_T096) base = 0x2000;
    else return false;
    *offset = base + bank * PS_PAGE;
    return true;
}

static uint32_t word(const uint8_t *p)
{
    return p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static uint64_t number(const uint8_t *p)
{
    return word(p) | ((uint64_t)word(p + 4) << 32);
}

static bool filled(const uint8_t *p, unsigned n, uint8_t value)
{
    while (n--) if (*p++ != value) return false;
    return true;
}

static uint32_t crc(uint32_t c, const uint8_t *p, unsigned n)
{
    while (n--) {
        c ^= *p++;
        for (unsigned i = 0; i < 8; ++i)
            c = (c >> 1) ^ ((c & 1) ? 0xedb88320u : 0);
    }
    return c;
}

/* Strict UTF-8 and the same forbidden code points as the draft P1 model. */
static bool name_ok(const uint8_t *p, unsigned n)
{
    if (!n || n > 24) return false;
    while (n) {
        unsigned c = *p++;
        --n;
        if (c >= 128) {
            if (c < 0xc2 || c > 0xf4) return false;
            unsigned extra = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
            unsigned min = extra == 1 ? 128 : extra == 2 ? 2048 : 65536;
            if (n < extra) return false;
            n -= extra;
            c &= 63u >> extra;
            while (extra--) {
                if ((*p & 0xc0) != 0x80) return false;
                c = (c << 6) | (*p++ & 63);
            }
            if (c < min || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff)) return false;
        }
        if (c < 32 || (c >= 127 && c <= 159) || (c >= 0x2028 && c <= 0x202e) ||
            (c >= 0x2066 && c <= 0x2069)) return false;
    }
    return true;
}

static bool rows_ok(const uint8_t *p, unsigned count);

static bool enrollment_ok(const uint8_t *p, enum ps_target target)
{
    uint32_t sum = crc(UINT32_MAX, p, 124);
    if (target == PS_HT1) {
        /* The two credential pages also hold the HT1 display projection.
         * Menu settings remain exclusively in the existing append-only page. */
        if (memcmp(p, "PTOBHT01", 8) || word(p+8) != 0x0ffc0001 ||
            !filled(p+102, 22, 0) || !filled(p+128, PS_DATA-128, 255) ||
            (p[40] == 2 && p[100]) || !rows_ok(p, p[100])) return false;
        sum = crc(sum, p+128, PS_COMMIT-128);
    } else if (memcmp(p, "PTOBPRV1", 8) || word(p+8) != 0x00800001 ||
               p[100] || !filled(p+102, 22, 0) || !filled(p+128, PS_COMMIT-128, 255)) return false;
    if (~sum != word(p+124)) return false;
    if (p[101] && ((p[101] != 9 && p[101] != 10 && p[101] != 11) || !p[43])) return false;
    if (p[43]) {
        bool nordic = target == PS_T096 || target == PS_HT1;
        bool supported = nordic;
#if !defined(PTOB_ESP_P1) || defined(PTOB_ESP_LORA_PROFILES)
        supported |= target == PS_HV4 || target == PS_N30 || target == PS_W12 || target == PS_TWATCH;
#endif
        if (!supported || p[40] != 1 || p[43] > 3 ||
            (p[43] == 2 && (!nordic || p[41] != 1))) return false;
    }
    if (p[40] == 2) return filled(p+28, 12, 0) && filled(p+41, 59, 0);
    return p[40] == 1 && number(p+28) && word(p+36) &&
        (p[41] == 2 || (p[41] == 1 && (target == PS_T096 || target == PS_HT1
#if !defined(PTOB_ESP_P1) || defined(PTOB_HV4_GM)
          || target == PS_HV4
#endif
        ))) &&
        name_ok(p+44, p[42]) && filled(p+44+p[42], 24-p[42], 0) &&
        !filled(p+68, 32, 0);
}

static bool unpack(const uint8_t *p, char *out)
{
    unsigned bits = 0, value = 0;
    bool padding = false, visible = false;
    for (unsigned i = 0; i < 24; ++i) {
        if (bits < 7) {
            value |= (unsigned)*p++ << bits;
            bits += 8;
        }
        unsigned c = value & 127;
        bits -= 7;
        value >>= 7;
        if (!c) padding = true;
        else {
            if (padding || !((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                (c >= '0' && c <= '9') || c == ' ' || c == '_' || c == '.' || c == '-'))
                return false;
            visible |= c != ' ';
        }
        if (out) out[i] = (char)c;
    }
    if (out) out[24] = 0;
    return visible;
}

static bool display_ok(const uint8_t *p, enum ps_target target, enum ps_kind kind)
{
    if (memcmp(p, "PTOBDSP1", 8) || word(p+8) != 0x0ffc0001 || !number(p+28) ||
        p[36] != target || p[37] != kind || p[38] > PS_ROWS ||
        (kind == PS_PREFS && p[38]) || !filled(p+39, 85, 0) ||
        ~crc(crc(UINT32_MAX, p, 124), p+128, PS_COMMIT-128) != word(p+124))
        return false;
    /* byte 128: N30 orientation, byte 129: T096 battery (unknown/absent/present). */
    if (p[128] > (target == PS_N30 && kind == PS_PREFS ? 1 : 0) ||
        p[129] > (target == PS_T096 ? 2 : 0) || !filled(p+130, PS_DATA-130, 0))
        return false;
    return rows_ok(p, p[38]);
}

static bool rows_ok(const uint8_t *p, unsigned count)
{
    if (count > PS_ROWS) return false;
    uint64_t previous = 0;
    const uint8_t *row = p+PS_DATA;
    for (unsigned i = 0; i < count; ++i, row += PS_ROW) {
        uint64_t id = number(row);
        if (id <= previous || !unpack(row+8, NULL)) return false;
        previous = id;
    }
    return filled(row, (PS_ROWS-count)*PS_ROW, 255);
}

static const struct ps_pair *pair(const struct ps_store *s, enum ps_kind k)
{
    uint32_t offset;
    if (!s || !s->device || !ps_offset(s->target, k, 0, &offset)) return NULL;
    const struct ps_pair *b = k == PS_ENROLL ? &s->enrollment : k == PS_MAP ? &s->map : &s->prefs;
    return b->page[0] && b->page[1] && b->page[0] != b->page[1] ? b : NULL;
}

#ifdef R2_USB_MINIMAP
/* HT1 only. Its name rows stay inside enrollment. The separate display
 * banks contain a complete north-up chart with bounded previous-row runs. */
static bool chart_ok(const uint8_t *p)
{
    unsigned n = word(p+8), lat_span = word(p+44), lon_span = word(p+48);
    if (memcmp(p,"PTOBCH01",8) || n > PS_COMMIT-4-56 ||
        ps_checksum(p,PS_COMMIT-4) != word(p+PS_COMMIT-4) ||
        word(p+36)+850000000u > 1700000000u ||
        lat_span < 3000 || lat_span > 400000 || lon_span < 7500 || lon_span > 11000000 ||
        word(p+40)+1800000000u-lon_span >= 3600000000u-2*lon_span ||
        word(p+52)-50u > 4950 || !filled(p+56+n,PS_COMMIT-4-56-n,255)) return false;
    unsigned x=0, y=0;
    for (unsigned i=0; i<n; i++) {
        unsigned token=p[56+i], m=token&15, w=(token>>4)+1;
        if (m>=9) {
            if (!y) return false;
            if (m<12) w+=(m-9)*16;
            else {
                int shift=(m<14?1:2)*(m&1?1:-1);
                if ((int)x+shift<0 || (int)(x+w)+shift>160) return false;
            }
        }
        x+=w;
        if (x>160) return false;
        if (x==160) { x=0; y++; }
    }
    return !x && y==64;
}
#endif

static bool valid(const struct ps_store *s, enum ps_kind k, const uint8_t *p)
{
#ifdef R2_USB_MINIMAP
    if (s->target == PS_HT1 && k == PS_MAP)
        return number(p+12) && number(p+20) == s->device && chart_ok(p);
#endif
    return number(p+12) && number(p+20) == s->device &&
        (k == PS_ENROLL ? enrollment_ok(p, s->target) : display_ok(p, s->target, k));
}

uint32_t ps_checksum(const uint8_t *p, unsigned n) { return ~crc(UINT32_MAX,p,n); }

bool ps_candidate(const struct ps_store *s, enum ps_kind k, const uint8_t page[PS_PAGE])
{
    if (!page || !pair(s,k) || word(page+PS_COMMIT) != UINT32_MAX || !valid(s,k,page))
        return false;
    struct ps_view v = ps_scan(s,k);
    if ((v.state != PS_EMPTY && v.state != PS_ACTIVE && v.state != PS_STALE) ||
        v.generation == UINT64_MAX || number(page+12) != v.generation+1) return false;
    if (k == PS_ENROLL) return true;
    v = ps_scan(s,PS_ENROLL);
    return v.state == PS_ACTIVE && number(page+28) == v.generation;
}

static struct ps_view scan_pair(const struct ps_store *s, enum ps_kind k)
{
    const struct ps_view bad = {PS_QUARANTINE, 0, -1};
    const struct ps_pair *b = pair(s, k);
    if (!b) return bad;
    struct ps_view selected = {PS_EMPTY, 0, -1};
    unsigned dirty = 0;
    for (int i = 0; i < 2; ++i) {
        const uint8_t *p = b->page[i];
        if (filled(p, PS_PAGE, 255)) continue;
        ++dirty;
        uint32_t commit = word(p+PS_COMMIT);
        if (commit == UINT32_MAX) continue;
        if (commit || !valid(s, k, p)) return bad;
        uint64_t gen = number(p+12);
        if (gen == selected.generation) return bad;
        if (gen > selected.generation) {
            selected.bank = i;
            selected.generation = gen;
            selected.state = k == PS_ENROLL && p[40] == 2 ? PS_EMPTY : PS_ACTIVE;
        }
    }
    if (dirty > (unsigned)(selected.bank >= 0)) selected.state = PS_CLEANUP;
    return selected;
}

struct ps_view ps_scan(const struct ps_store *s, enum ps_kind k)
{
    struct ps_view view = scan_pair(s, k);
    if (k != PS_ENROLL && view.state == PS_ACTIVE) {
        struct ps_view e = scan_pair(s, PS_ENROLL);
        if (e.state != PS_ACTIVE || number(pair(s,k)->page[view.bank]+28) != e.generation)
            view.state = PS_STALE;
    }
    return view;
}

static void index_map(struct ps_runtime *rt, const struct ps_store *s,
                      struct ps_view e)
{
    const uint8_t *p;
    if (s->target == PS_HT1) {
        p = s->enrollment.page[e.bank];
        rt->count = p[100];
    } else {
        struct ps_view v = ps_scan(s, PS_MAP);
        if (v.state != PS_ACTIVE) return;
        p = s->map.page[v.bank];
        rt->count = p[38];
        if (s->target == PS_T096) rt->battery = (int)p[129] - 1;
    }
    rt->rows = p+PS_DATA;
}

enum ps_state ps_boot(const struct ps_store *s, struct ps_runtime *rt, struct ps_keys keys)
{
    if (!rt || !keys.group || !keys.epoch || !keys.secret) return PS_QUARANTINE;
    memset(rt,0,sizeof(*rt));
    rt->battery = -1;
    memset(keys.secret,0,32);
    *keys.group = 0;
    *keys.epoch = 0;
    struct ps_view e = ps_scan(s,PS_ENROLL);
    if (e.state != PS_ACTIVE) return e.state;
    const uint8_t *p = s->enrollment.page[e.bank];
    rt->role = p[41];
    rt->lora = p[43];
    rt->lora_profile = p[101];
    memcpy(rt->name,p+44,p[42]);
    index_map(rt,s,e);
    if (s->target == PS_N30) {
        struct ps_view v = ps_scan(s,PS_PREFS);
        rt->clockwise = v.state != PS_ACTIVE || !s->prefs.page[v.bank][128];
    }
    *keys.group = number(p+28);
    *keys.epoch = word(p+36);
    memcpy(keys.secret,p+68,32);
    return PS_ACTIVE;
}

bool ps_alias(const struct ps_runtime *rt, uint64_t id, char out[25])
{
    if (!out) return false;
    out[0] = 0;
    if (!id || !rt || !rt->rows || rt->count > PS_ROWS) return false;
    unsigned lo = 0, hi = rt->count;
    while (lo < hi) {
        unsigned mid = lo + (hi-lo)/2;
        const uint8_t *row = rt->rows+mid*PS_ROW;
        uint64_t key = number(row);
        if (id == key) return unpack(row+8, out);
        if (id < key) hi = mid;
        else lo = mid+1;
    }
    return false;
}

bool ps_lookup(const struct ps_store *s, uint64_t id, char out[25])
{
    struct ps_runtime rt = {0};
    struct ps_view e = ps_scan(s,PS_ENROLL);
    if (e.state == PS_ACTIVE) index_map(&rt,s,e);
    return ps_alias(&rt,id,out);
}

/* No retry or automatic cleanup after an ambiguous operation. The caller must
 * keep service withdrawn until a fresh scan, even when we return false. */
bool ps_replace(const struct ps_store *s, enum ps_kind k, uint64_t expected,
                const struct ps_io *io)
{
    struct ps_view old = ps_scan(s, k);
    if (!io || !io->source || !io->program || !io->erase ||
        (old.state != PS_EMPTY && old.state != PS_ACTIVE && old.state != PS_STALE) ||
        expected != old.generation || expected == UINT64_MAX) return false;
    const struct ps_pair *b = pair(s, k);
    if (!b) return false;
    unsigned dst = old.bank == 0 ? 1 : 0;
    const uint8_t *p = b->page[dst];
    if (!filled(p, PS_PAGE, 255)) return false;
    unsigned len = k == PS_ENROLL && s->target != PS_HT1 ? 128 : PS_COMMIT;
    uint32_t scratch[32];
    uint8_t *buf = (uint8_t *)scratch;
    bool ok = false;
    for (unsigned pos = 0; pos < len; pos += sizeof(scratch)) {
        unsigned n = len-pos < sizeof(scratch) ? len-pos : sizeof(scratch);
        if (!io->source(io->ctx, pos, buf, n)) goto done;
        if (!pos) {
            if (number(buf+12) != expected+1 || number(buf+20) != s->device) goto done;
            if (k != PS_ENROLL) {
                struct ps_view e = scan_pair(s, PS_ENROLL);
                if (e.state != PS_ACTIVE || number(buf+28) != e.generation) goto done;
            }
        }
        if (!io->program(io->ctx, k, dst, pos, buf, n) || memcmp(p+pos, buf, n)) goto done;
    }
    if (!valid(s,k,p) || word(p+PS_COMMIT) != UINT32_MAX) goto done;
    scratch[0] = 0;
    if (!io->program(io->ctx, k, dst, PS_COMMIT, buf, 4) ||
        word(p+PS_COMMIT) || !valid(s,k,p)) goto done;
    if (old.bank >= 0 && (!io->erase(io->ctx,k,old.bank) ||
        !filled(b->page[old.bank], PS_PAGE, 255))) goto done;
    struct ps_view fresh = ps_scan(s,k);
    ok = fresh.bank == (int)dst && fresh.generation == expected+1 &&
         (fresh.state == PS_ACTIVE || fresh.state == PS_EMPTY);
done:
    for (unsigned i = 0; i < sizeof(scratch); ++i) ((volatile uint8_t *)buf)[i] = 0;
    return ok;
}

bool ps_reconcile(const struct ps_store *s, enum ps_kind k, struct ps_view expected,
                  const struct ps_io *io)
{
    struct ps_view v = ps_scan(s,k);
    if (!io || !io->erase || v.state != PS_CLEANUP || expected.state != PS_CLEANUP ||
        v.bank != expected.bank || v.generation != expected.generation) return false;
    const struct ps_pair *b = pair(s,k);
    /* Never erase the selected generation. No guess if both are pending. */
    int victim = v.bank >= 0 ? 1-v.bank : filled(b->page[0], PS_PAGE, 255) ? 1 : 0;
    if (v.bank < 0 && !filled(b->page[1-victim], PS_PAGE, 255)) return false;
    if (!io->erase(io->ctx,k,victim) || !filled(b->page[victim], PS_PAGE, 255)) return false;
    struct ps_view fresh = ps_scan(s,k);
    return fresh.bank == v.bank && fresh.generation == v.generation &&
        (fresh.state == PS_ACTIVE || fresh.state == PS_EMPTY || fresh.state == PS_STALE);
}
