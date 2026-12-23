/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "esp_setup.h"
#include "mbedtls/sha256.h"
#include <inttypes.h>
#include <stdio.h>
#include <string.h>

static void wipe(void *data, size_t n)
{
    volatile uint8_t *p = data;
    while (n--) *p++ = 0;
}

void ps_setup_cancel(struct ps_setup *s)
{
    wipe(s->page, sizeof s->page);
    wipe(s->digest, sizeof s->digest);
    s->used = s->action = 0;
    s->link = 0;
}

static bool live(void *ctx)
{
    const struct ps_setup *s = ctx;
    return s->link && s->link == s->connection() && s->millis() < s->expires;
}

static uint64_t little(const uint8_t *p, unsigned count)
{
    uint64_t v = 0;
    while (count) v = (v << 8) | p[--count];
    return v;
}

static unsigned nibble(char c)
{
    if (c >= '0' && c <= '9') return c-'0';
    if (c >= 'a' && c <= 'f') return c-'a'+10;
    return 16;
}

static const char *request(struct ps_setup *s, const char *line, size_t n,
                           uint8_t raw[88])
{
    if (n < 50 || n > 178 || n%2 || memcmp(line,"P4",2)) return "FRAME";
    for (size_t i = 2; i < n; i += 2) {
        unsigned hi = nibble(line[i]), lo = nibble(line[i+1]);
        if (hi > 15 || lo > 15) return "FRAME";
        raw[i/2-1] = (hi << 4) | lo;
    }
    unsigned len = raw[19];
    if (n != 50+2*len || ps_checksum(raw,20+len) != little(raw+20+len,4)) return "CRC";
    struct ps_store *store = &s->backend->store;
    if (!s->next || s->next > UINT16_MAX || little(raw,8) != store->device ||
        little(raw+8,8) != s->boot || little(raw+16,2) != s->next) return "BIND";
    ++s->next;
    char op = raw[18];
    uint8_t *body = raw+20;
    if (op == 'A' && !len) return "ABORT";
    if (!s->action) {
        if (op == 'B' && !len) return "REBOOT";
        if (len != 40 || !(op == 'E' || op == 'R' || op == 'M' ||
            (op == 'P' && store->target == PS_N30))) return "BEGIN";
        s->kind = op == 'M' ? PS_MAP : op == 'P' ? PS_PREFS : PS_ENROLL;
        struct ps_view v = ps_scan(store,s->kind);
        if (v.state == PS_QUARANTINE || v.state == PS_CLEANUP ||
            v.generation != little(body,8)) return "STATE";
        uint64_t now = s->millis();
        if (now > UINT64_MAX-60000) return "EXPIRED";
        s->link = s->connection();
        s->expires = now+60000;
        s->action = op;
        s->expected = v.generation;
        memcpy(s->digest,body+8,32);
        memset(s->page,255,sizeof s->page);
        return "OK";
    }
    if (!live(s)) return "EXPIRED";
    unsigned size = s->kind == PS_ENROLL ? 128 : PS_COMMIT;
    if (op == 'W' && len && s->used+len <= size) {
        memcpy(s->page+s->used,body,len);
        s->used += len;
        return "OK";
    }
    if (op != 'K' || len != 1 || *body != s->action) return "ORDER";
    uint8_t digest[32];
    bool valid = s->used == size && !mbedtls_sha256(s->page,size,digest,0) &&
                 !memcmp(s->digest,digest,32) && ps_candidate(store,s->kind,s->page) &&
                 (s->kind != PS_ENROLL || s->page[40] == (s->action == 'R' ? 2 : 1));
    wipe(digest,sizeof digest);
    if (!valid) return "INVALID";
    if (!ps_esp_replace(s->backend,s->kind,s->expected,s->page,live,s)) {
        s->backend = NULL; /* Ambiguous result. Inspect after reboot. */
        return "UNCERTAIN";
    }
    return "SAVED";
}

int ps_setup_line(struct ps_setup *s, const char *source, const char *line,
                  size_t length, char *out, size_t capacity)
{
    if (!s || !s->backend || !s->backend->partition || !s->boot ||
        !s->millis || !s->connection || !s->connection() || !line || !out ||
        !source || strlen(source)!=64 || strspn(source,"0123456789abcdef")!=64 ||
        !length || line[length-1]!='\n' || capacity<384) return 0;
    int n;
    if (length==9 && !memcmp(line,"identify\n",9)) {
        ps_setup_cancel(s);
        const struct ps_store *store = &s->backend->store;
        struct ps_view e = ps_scan(store,PS_ENROLL), m = ps_scan(store,PS_MAP);
        struct ps_view p = ps_scan(store,PS_PREFS);
        n = snprintf(out,capacity,
            "{\"target\":\"%s\",\"source\":\"%s\",\"silicon\":\"%016" PRIx64
            "\",\"boot\":\"%016" PRIx64 "\",\"setup\":true,\"p4\":1,\"next\":%" PRIu32
            ",\"storage\":%u,\"generation\":%" PRIu64 ",\"map_state\":%u,\"map_generation\":%" PRIu64
            ",\"prefs_state\":%u,\"prefs_generation\":%" PRIu64 "}\n",
            store->target==PS_N30?"n30":store->target==PS_HV4?"hv4":
            store->target==PS_SS3?"ss3":store->target==PS_CORESE?"corese":
            store->target==PS_TWATCH?"twatch":"w12",source,store->device,s->boot,s->next,
            (unsigned)e.state,e.generation,(unsigned)m.state,m.generation,(unsigned)p.state,p.generation);
    } else {
        uint8_t raw[88];
        const char *result = request(s,line,length-1,raw);
        wipe(raw,sizeof raw);
        if (strcmp(result,"OK")) ps_setup_cancel(s);
        n = snprintf(out,capacity,"P4 %" PRIu32 " %s\n",s->next,result);
    }
    return n>0 && (size_t)n<capacity ? n : 0;
}
