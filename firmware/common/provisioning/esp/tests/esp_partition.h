/* Host-only ESP-IDF partition double. Copyright (c) 2026 Jonathan Yantis. MIT */
#pragma once
#include <assert.h>
#include <stdint.h>
#include <string.h>
enum { ESP_OK, ESP_PARTITION_TYPE_ANY=255, ESP_PARTITION_SUBTYPE_ANY=255,
       ESP_PARTITION_MMAP_DATA=0 };
typedef unsigned esp_partition_mmap_handle_t;
typedef unsigned esp_partition_iterator_t;
typedef struct {
    const char *label;
    unsigned type, subtype, address, size, erase_size, encrypted, readonly;
} esp_partition_t;
static esp_partition_t table[] = {
#if defined(PTOB_N30) && !defined(PTOB_TWATCH) && !defined(PTOB_CORESE) && !defined(PTOB_SS3)
    {"nvs", 1, 2, 0x9000, 0x5000, 4096, 0, 0},
    {"otadata", 1, 0, 0xe000, 0x2000, 4096, 0, 0},
    {"app0", 0, 16, 0x10000, 0x32a000, 4096, 0, 0},
    {"ptob_cfg", 1, 64, 0x33a000, 0x6000, 4096, 0, 0},
    {"app1", 0, 17, 0x340000, 0x330000, 4096, 0, 0},
    {"spiffs", 1, 130, 0x670000, 0x180000, 4096, 0, 0},
    {"coredump", 1, 3, 0x7f0000, 0x10000, 4096, 0, 0}
#elif defined(PTOB_HV4)
    {"nvs", 1, 2, 0x9000, 0x5000, 4096, 0, 0},
    {"otadata", 1, 0, 0xe000, 0x2000, 4096, 0, 0},
    {"app0", 0, 16, 0x10000, 0x140000, 4096, 0, 0},
    {"app1", 0, 17, 0x150000, 0x140000, 4096, 0, 0},
    {"spiffs", 1, 130, 0x290000, 0x160000, 4096, 0, 0},
    {"coredump", 1, 3, 0x3f0000, 0x10000, 4096, 0, 0},
    {"ptob_cfg", 1, 64, 0x400000, 0x6000, 4096, 0, 0}
#elif defined(PTOB_CORESE)
    {"nvs", 1, 2, 0x9000, 0x5000, 4096, 0, 0},
    {"otadata", 1, 0, 0xe000, 0x2000, 4096, 0, 0},
    {"factory", 0, 0, 0x10000, 0x6fa000, 4096, 0, 0},
    {"ptob_cfg", 1, 64, 0x70a000, 0x6000, 4096, 0, 0}
#elif defined(PTOB_SS3)
    {"nvs", 1, 2, 0x9000, 0x6000, 4096, 0, 0},
    {"phy_init", 1, 1, 0xf000, 0x1000, 4096, 0, 0},
    {"factory", 0, 0, 0x10000, 0x52b000, 4096, 0, 0},
    {"ptob_cfg", 1, 64, 0x53b000, 0x6000, 4096, 0, 0},
    {"sys", 1, 129, 0x541000, 0x100000, 4096, 0, 0},
    {"vfs", 1, 129, 0x641000, 0x1be000, 4096, 0, 0}
#elif defined(PTOB_TWATCH)
    {"nvs", 1, 2, 0x9000, 0x5000, 4096, 0, 0},
    {"otadata", 1, 0, 0xe000, 0x2000, 4096, 0, 0},
    {"app0", 0, 16, 0x10000, 0x3fa000, 4096, 0, 0},
    {"ptob_cfg", 1, 64, 0x40a000, 0x6000, 4096, 0, 0},
    {"app1", 0, 17, 0x410000, 0x400000, 4096, 0, 0},
    {"ffat", 1, 129, 0x810000, 0x7e0000, 4096, 0, 0},
    {"coredump", 1, 3, 0xff0000, 0x10000, 4096, 0, 0}
#else
    {"nvs", 1, 2, 0x9000, 0x6000, 4096, 0, 0},
    {"phy_init", 1, 1, 0xf000, 0x1000, 4096, 0, 0},
    {"factory", 0, 0, 0x10000, 0x100000, 4096, 0, 0},
    {"ptob_cfg", 1, 64, 0x400000, 0x6000, 4096, 0, 0}
#endif
};
static unsigned entries=sizeof table/sizeof table[0], writes;
static uint8_t flash[0x6000];
static unsigned esp_partition_find(unsigned t,unsigned s,const char *l)
{ assert(t==255 && s==255 && !l); return 1; }
static const esp_partition_t *esp_partition_get(unsigned i){return &table[i-1];}
static unsigned esp_partition_next(unsigned i){return i==entries?0:i+1;}
static void esp_partition_iterator_release(unsigned i){assert(i);}
static int esp_partition_mmap(const esp_partition_t *p, unsigned off, unsigned n,
                              unsigned type, const void **out, unsigned *handle)
{
    assert(!strcmp(p->label,"ptob_cfg") && !off && n==sizeof flash && !type);
    *out=flash; *handle=7; return 0;
}
static void esp_partition_munmap(unsigned h){assert(h==7);}
static int esp_partition_write(const esp_partition_t *p, unsigned off,const void *data,unsigned n)
{
    assert(!strcmp(p->label,"ptob_cfg") && off+n<=sizeof flash);
    for(unsigned i=0;i<n;i++)assert(flash[off+i]==255);
    memcpy(flash+off,data,n);++writes;return 0;
}
static int esp_partition_erase_range(const esp_partition_t *p,unsigned off,unsigned n)
{
    assert(!strcmp(p->label,"ptob_cfg") && n==4096 && !(off%4096) && off+n<=sizeof flash);
    memset(flash+off,255,n);++writes;return 0;
}
