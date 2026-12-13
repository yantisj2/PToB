/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
#include <stdio.h>

#ifdef R2_COMPACT_CONSOLE_FORMATS
#include <stdarg.h>
#include <stdint.h>
#include "ht1_console_formats_data.h"

/* Each token expands only to earlier tokens, or to ASCII. The generator
 * verifies the decoded formats and gives the fixed stack bounds. */
static int r2_console_format_print(char *dst, size_t size, const uint8_t *packed, ...)
{
 char format[R2_CONSOLE_FORMAT_BYTES];
 uint8_t pending[R2_CONSOLE_FORMAT_DEPTH];
 char *out=format;
 while(*packed){
  unsigned depth=0;
  uint8_t token=*packed++;
  for(;;){
   while(token>=128){
    const uint8_t *pair=r2_console_pairs[token-128];
    pending[depth++]=pair[1];
    token=pair[0];
   }
   *out++=(char)token;
   if(!depth)break;
   token=pending[--depth];
  }
 }
 *out='\0';
 va_list args;
 va_start(args,packed);
 int result=vsnprintf(dst,size,format,args);
 va_end(args);
 return result;
}

/* The unevaluated snprintf arm retains the compiler's format checking. */
#define r2_console_snprintf(dst,size,name,fmt,...) \
 (0 ? snprintf(dst,size,fmt,__VA_ARGS__) : \
      r2_console_format_print(dst,size,r2_console_##name,__VA_ARGS__))
#else
#define r2_console_snprintf(dst,size,name,fmt,...) snprintf(dst,size,fmt,__VA_ARGS__)
#endif
