/* Copyright 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <zephyr/sys/crc.h>
#include <zephyr/sys/byteorder.h>
#include <string.h>
/* Private HAT bus only. CRC is a corruption check. Require the current boot,
 * the fresh challenge, and the exact factory binding. No enable-GM command. */
static inline bool mhat_mode_frame(const uint8_t *b,const char kind[4],
                                   uint64_t boot,uint64_t nonce){
    const uint64_t id=((uint64_t)MHAT_FICR1<<32)|MHAT_FICR0;
    return boot && nonce && !memcmp(b,kind,4) && sys_get_le64(b+4)==boot &&
        sys_get_le64(b+12)==nonce && sys_get_le32(b+20)==1 &&
        !sys_get_le64(b+24) && !sys_get_le64(b+32) && sys_get_le64(b+40)==id &&
        crc32_ieee(b,48)==sys_get_le32(b+48);
}
int mhat_bridge_start(void);
