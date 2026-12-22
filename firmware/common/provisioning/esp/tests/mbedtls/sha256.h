/* Host test binding. Copyright (c) 2026 Jonathan Yantis. MIT */
#pragma once
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif
static int mbedtls_sha256(const unsigned char *p,size_t n,unsigned char *out,int short_hash)
{
    if (short_hash) return -1;
#ifdef __APPLE__
    return CC_SHA256(p,(CC_LONG)n,out) ? 0 : -1;
#else
    return SHA256(p,n,out) ? 0 : -1;
#endif
}
