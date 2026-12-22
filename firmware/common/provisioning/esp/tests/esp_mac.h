/* Copyright (c) 2026 Jonathan Yantis. MIT */
static int esp_efuse_mac_get_default(uint8_t *out)
{
    memcpy(out,(uint8_t[]){2,3,4,5,6,7},6);
    return 0;
}
