/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "esp_store.h"
#include "esp_mac.h"
#include <string.h>

static const struct {
    const char *label;
    uint8_t type, subtype;
    uint32_t address, size;
} layout[] = {
#if defined(PTOB_N30) && !defined(PTOB_TWATCH) && !defined(PTOB_CORESE) && !defined(PTOB_SS3)
    {"nvs", 1, 2, 0x9000, 0x5000},
    {"otadata", 1, 0, 0xe000, 0x2000},
    {"app0", 0, 16, 0x10000, 0x32a000},
    {"ptob_cfg", 1, 0x40, 0x33a000, 6 * PS_PAGE},
    {"app1", 0, 17, 0x340000, 0x330000},
    {"spiffs", 1, 130, 0x670000, 0x180000},
    {"coredump", 1, 3, 0x7f0000, 0x10000}
#elif defined(PTOB_HV4)
    {"nvs", 1, 2, 0x9000, 0x5000},
    {"otadata", 1, 0, 0xe000, 0x2000},
    {"app0", 0, 16, 0x10000, 0x140000},
    {"app1", 0, 17, 0x150000, 0x140000},
    {"spiffs", 1, 130, 0x290000, 0x160000},
    {"coredump", 1, 3, 0x3f0000, 0x10000},
    {"ptob_cfg", 1, 0x40, 0x400000, 6 * PS_PAGE}
#elif defined(PTOB_CORESE)
    {"nvs", 1, 2, 0x9000, 0x5000},
    {"otadata", 1, 0, 0xe000, 0x2000},
    {"factory", 0, 0, 0x10000, 0x6fa000},
    {"ptob_cfg", 1, 64, 0x70a000, 0x6000}
#elif defined(PTOB_SS3)
    {"nvs", 1, 2, 0x9000, 0x6000},
    {"phy_init", 1, 1, 0xf000, 0x1000},
    {"factory", 0, 0, 0x10000, 0x52b000},
    {"ptob_cfg", 1, 64, 0x53b000, 0x6000},
    {"sys", 1, 129, 0x541000, 0x100000},
    {"vfs", 1, 129, 0x641000, 0x1be000}
#elif defined(PTOB_TWATCH)
    {"nvs", 1, 2, 0x9000, 0x5000},
    {"otadata", 1, 0, 0xe000, 0x2000},
    {"app0", 0, 16, 0x10000, 0x3fa000},
    {"ptob_cfg", 1, 64, 0x40a000, 0x6000},
    {"app1", 0, 17, 0x410000, 0x400000},
    {"ffat", 1, 129, 0x810000, 0x7e0000},
    {"coredump", 1, 3, 0xff0000, 0x10000}
#else
    {"nvs", 1, 2, 0x9000, 0x6000},
    {"phy_init", 1, 1, 0xf000, 0x1000},
    {"factory", 0, 0, 0x10000, 0x100000},
    {"ptob_cfg", 1, 0x40, 0x400000, 6 * PS_PAGE}
#endif
};
enum { COUNT = sizeof layout / sizeof layout[0] };

static const esp_partition_t *config_partition(void)
{
    const esp_partition_t *config = NULL;
    unsigned seen = 0;
    for (esp_partition_iterator_t it = esp_partition_find(
             ESP_PARTITION_TYPE_ANY, ESP_PARTITION_SUBTYPE_ANY, NULL);
         it; it = esp_partition_next(it)) {
        const esp_partition_t *p = esp_partition_get(it);
        unsigned i = 0;
        while (i < COUNT && strcmp(p->label, layout[i].label)) ++i;
        if (i == COUNT || (seen & (1u << i)) || p->type != layout[i].type ||
            p->subtype != layout[i].subtype || p->size != layout[i].size ||
            p->address != layout[i].address || p->erase_size != PS_PAGE ||
            p->encrypted || p->readonly) {
            esp_partition_iterator_release(it);
            return NULL;
        }
        seen |= 1u << i;
        if (!strcmp(p->label, "ptob_cfg")) config = p;
    }
    return seen == (1u << COUNT)-1 ? config : NULL;
}

bool ps_esp_open(struct ps_esp *e, enum ps_target board)
{
    if (!e || e->partition || (board != PS_N30 && board != PS_W12 && board != PS_HV4 &&
            board != PS_SS3 && board != PS_CORESE && board != PS_TWATCH)) return false;
    const esp_partition_t *p = config_partition();
    uint8_t mac[6];
    if (!p || esp_efuse_mac_get_default(mac) != ESP_OK || (mac[0] & 1)) return false;
    uint64_t id = 0;
    for (unsigned i = 0; i < 6; ++i) id = (id << 8) | mac[i];
    const void *data = NULL;
    if (!id || esp_partition_mmap(p, 0, p->size, ESP_PARTITION_MMAP_DATA,
                                  &data, &e->mapping) != ESP_OK) return false;
    const uint8_t *b = data;
    e->partition = p;
    e->store = (struct ps_store){
        .target = board, .device = id,
        .enrollment = {{b, b + PS_PAGE}},
        .prefs = {{b + 2*PS_PAGE, b + 3*PS_PAGE}},
        .map = {{b + 4*PS_PAGE, b + 5*PS_PAGE}}
    };
    return true;
}

void ps_esp_close(struct ps_esp *e)
{
    if (e && e->partition) {
        esp_partition_munmap(e->mapping);
        *e = (struct ps_esp){0};
    }
}

struct transfer {
    struct ps_esp *owner;
    const uint8_t *page;
    bool (*live)(void *);
    void *session;
};

static bool source(void *ctx, unsigned at, uint8_t *out, unsigned len)
{
    struct transfer *t = ctx;
    if (!t->live(t->session) || at > PS_PAGE || len > PS_PAGE-at) return false;
    memcpy(out, t->page+at, len);
    return true;
}

static bool program(void *ctx, enum ps_kind k, unsigned bank, unsigned at,
                    const uint8_t *data, unsigned len)
{
    struct transfer *t = ctx;
    uint32_t off;
    return t->live(t->session) && at <= PS_PAGE && len <= PS_PAGE-at &&
           ps_offset(t->owner->store.target, k, bank, &off) &&
           esp_partition_write(t->owner->partition, off+at, data, len) == ESP_OK &&
           t->live(t->session);
}

static bool erase(void *ctx, enum ps_kind k, unsigned bank)
{
    struct transfer *t = ctx;
    uint32_t off;
    return t->live(t->session) && ps_offset(t->owner->store.target, k, bank, &off) &&
           esp_partition_erase_range(t->owner->partition, off, PS_PAGE) == ESP_OK &&
           t->live(t->session);
}

bool ps_esp_replace(struct ps_esp *e, enum ps_kind k, uint64_t expected,
                    const uint8_t page[PS_PAGE], bool (*live)(void *), void *session)
{
    if (!e || !e->partition || !live || !live(session) ||
        e->partition != config_partition() || !ps_candidate(&e->store, k, page))
        return false;
    struct transfer t = {e, page, live, session};
    const struct ps_io io = {&t, source, program, erase};
    return ps_replace(&e->store, k, expected, &io);
}
