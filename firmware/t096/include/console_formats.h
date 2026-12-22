/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdio.h>

#ifdef R2_COMPACT_CONSOLE_FORMATS
#include <stdarg.h>
#include <stdint.h>
#include "ht1_console_formats_data.h"

int r2_console_format_print(char *dst, size_t size, const uint8_t *packed, ...);
#ifdef R2_CONSOLE_FORMAT_OWNER
#include "bounded_json.h"
#include <limits.h>
#include <errno.h>
/* Each token expands only to earlier tokens, or to ASCII. The generator
 * verifies the decoded formats and gives the fixed stack bounds. */
int r2_console_format_print(char *dst, size_t size, const uint8_t *packed, ...)
{
 uint8_t pending[R2_CONSOLE_FORMAT_DEPTH];
 struct r2_json j;
 r2_json_init(&j,dst,size);
 va_list args;
 va_start(args,packed);
 while(*packed){
  unsigned depth=0;
  uint8_t token=*packed++;
  for(;;){
   while(token>=128||(token<32&&(R2_CONSOLE_CONTROL_TOKENS&(UINT32_C(1)<<token)))){
    const uint8_t *pair=r2_console_pairs[token^128];
    pending[depth++]=pair[1];
    token=pair[0];
   }
   /* Write directly to the bounded response. Even after truncation, count
    * the full result exactly as snprintf would. No template-sized stack. */
   switch(token){
#define FIELD(spec,type) case R2_FMT_##spec: r2_json_format(&j,"%" #spec,va_arg(args,type)); break
    FIELD(s,const char *);
    FIELD(u,unsigned);
    FIELD(d,int);
    FIELD(llu,unsigned long long);
    FIELD(lld,long long);
    FIELD(016llx,unsigned long long);
    FIELD(ld,long);
    FIELD(02x,unsigned);
    FIELD(08x,unsigned);
#undef FIELD
    default:
     if(j.used==INT_MAX)j.error=-EOVERFLOW;
     else {
      if(j.used+1<j.capacity)j.out[j.used]=(char)token;
      ++j.used;
     }
   }
   if(j.error)goto done;
   if(!depth)break;
   token=pending[--depth];
  }
 }
done:
 va_end(args);
 if(size)dst[j.used<size?j.used:size-1]=0;
 return r2_json_result(&j);
}
#endif

/* The unevaluated snprintf arm retains the compiler's format checking. */
#define r2_console_snprintf(dst,size,name,fmt,...) \
 (0 ? snprintf(dst,size,fmt,__VA_ARGS__) : \
      r2_console_format_print(dst,size,r2_console_##name,__VA_ARGS__))
#else
#define r2_console_snprintf(dst,size,name,fmt,...) snprintf(dst,size,fmt,__VA_ARGS__)
#endif
