/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT. */
#include "uc6580_setup.h"
#include <stdio.h>
#include <string.h>

enum { QUERY, WAIT_QUERY, SET, VERIFY, WAIT_VERIFY };
/* UFirebird II CFGSYS. The stock antenna is tuned for L1. */
#define STOCK_L1_SERVICES UINT32_C(0x111191)
#define STOCK_L1_DEFAULT UINT32_C(0x11111)

static char const *const query[] = {
  "$CFGSYS\r\n", "$CFGNAV\r\n", "$CFGMSG,0,0\r\n", "$CFGMSG,0,4\r\n", "$CFGTP\r\n", "$CFGMSG,0,2\r\n",
};

enum uc6580_sample uc6580_sample_kind(const char *tag) {
  if (!memcmp(tag,"GGA",3)) return UC6580_SAMPLE_GGA;
  if (!memcmp(tag,"GSA",3)) return UC6580_SAMPLE_GSA;
  if (!memcmp(tag,"RMC",3)) return UC6580_SAMPLE_RMC;
  if (!memcmp(tag,"GSV",3)) return UC6580_SAMPLE_GSV;
  return UC6580_SAMPLE_NONE;
}

static void finish(struct uc6580_setup *s, bool verified) {
  if (verified)
    s->verified |= 1u << s->step;
  else
    s->failed |= 1u << s->step;
  ++s->step;
  s->phase = QUERY;
  s->next_at = 0;
}

size_t uc6580_setup_next(struct uc6580_setup *s, int64_t now, char *out, size_t size) {
  if (s->step == UC6580_DONE || now < s->next_at)
    return 0;
  if (s->phase == WAIT_QUERY || s->phase == WAIT_VERIFY) {
    finish(s, false);
    return 0;
  }
  int n;
  if (s->phase == SET) {
    switch (s->step) {
    case UC6580_SYSTEMS: n = snprintf(out, size, "$CFGSYS,h%lx\r\n", (unsigned long)s->systems); break;
    case UC6580_NAV: n = snprintf(out, size, "$CFGNAV,1000,1000,100\r\n"); break;
    case UC6580_GGA: n = snprintf(out, size, "$CFGMSG,0,0,1\r\n"); break;
    case UC6580_RMC: n = snprintf(out, size, "$CFGMSG,0,4,1\r\n"); break;
    case UC6580_GSA: n = snprintf(out, size, "$CFGMSG,0,2,1\r\n"); break;
    default:
      n = snprintf(out, size, "$CFGTP,1000000,500000,%u,%d,%d,%d\r\n",
                   (unsigned)s->pps_flag, s->pps_delay[0], s->pps_delay[1], s->pps_delay[2]);
      break;
    }
    s->phase = VERIFY;
    /* CFGSYS resets the receiver. Give it time to resume before the query. */
    s->next_at = now + (s->step == UC6580_SYSTEMS ? 1500000 : 150000);
  } else {
    n = snprintf(out, size, "%s", query[s->step]);
    s->phase = s->phase == QUERY ? WAIT_QUERY : WAIT_VERIFY;
    s->next_at = now + 1000000;
  }
  if (n < 0 || (size_t)n >= size) {
    finish(s, false);
    return 0;
  }
  return (size_t)n;
}

static int digit(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'A' && c <= 'F') return 10 + c - 'A';
  if (c >= 'a' && c <= 'f') return 10 + c - 'a';
  return -1;
}

static bool numbers(const char *p, long *values, size_t count) {
  const char *last = strrchr(p, '*');
  if (*p != '$' || !last || strlen(last) != 3)
    return false;
  unsigned checksum = 0;
  for (const char *c = p + 1; c < last; ++c)
    checksum ^= (unsigned char)*c;
  if (digit(last[1]) != (int)(checksum >> 4) || digit(last[2]) != (int)(checksum & 15))
    return false;
  p = strchr(p, ',');
  for (size_t i = 0; i < count; ++i) {
    if (!p || *p++ != ',') return false;
    bool negative = *p == '-';
    if (negative) ++p;
    unsigned base = 10;
    if (*p == 'h' || *p == 'H') {base = 16; ++p;}
    const char *start = p;
    unsigned value = 0;
    int d;
    while ((d = digit(*p)) >= 0 && (unsigned)d < base) {
      if (value > (UINT32_MAX - (unsigned)d) / base) return false;
      value = value * base + (unsigned)d;
      ++p;
    }
    if (p == start || value > INT32_MAX) return false;
    values[i] = negative ? -(long)value : (long)value;
  }
  return p == last;
}

void uc6580_setup_observe(struct uc6580_setup *s, int64_t at, const char *line) {
  if ((s->phase != WAIT_QUERY && s->phase != WAIT_VERIFY) || at >= s->next_at ||
      at < s->next_at - 1000000)
    return;
  long v[6];
  bool good;
  switch (s->step) {
  case UC6580_SYSTEMS:
    if (strncmp(line, "$CFGSYS,", 8) || !numbers(line, v, 1) || v[0] < 0) return;
    {
      uint32_t l1 = (uint32_t)v[0] & STOCK_L1_SERVICES;
      good = l1 == (uint32_t)v[0] && (l1 & 1u);
      if (s->phase == WAIT_QUERY)
        s->systems = l1 ? (l1 | 1u) : STOCK_L1_DEFAULT;
      else
        good = good && (uint32_t)v[0] == s->systems;
    }
    break;
  case UC6580_NAV:
    if (strncmp(line, "$CFGNAV,", 8) || !numbers(line, v, 3)) return;
    good = v[0] == 1000 && v[1] == 1000;
    break;
  case UC6580_GGA:
  case UC6580_RMC:
  case UC6580_GSA:
    if (strncmp(line, "$CFGMSG,", 8) || !numbers(line, v, 3) || (v[0] != 0 && v[0] != 200) ||
        v[1] != (s->step == UC6580_GGA ? 0 : s->step == UC6580_GSA ? 2 : 4)) return;
    good = v[2] == 1;
    break;
  default:
    if (strncmp(line, "$CFGTP,", 7) || !numbers(line, v, 6) || v[2] < 0 || v[2] > 7) return;
    good = true;
    for (unsigned i = 0; i < 3; ++i) {
      if (v[3+i] < INT16_MIN || v[3+i] > INT16_MAX) return;
      if (s->phase == WAIT_QUERY) s->pps_delay[i] = (int16_t)v[3+i];
      else good = good && v[3+i] == s->pps_delay[i];
    }
    /* Require receiver-positioned PPS. Preserve all three compensation delays. */
    if (s->phase == WAIT_QUERY) s->pps_flag = 1u;
    good = good && v[0] == 1000000 && v[1] >= 250000 && v[1] <= 750000 && v[2] == s->pps_flag;
    break;
  }
  if (good || s->phase == WAIT_VERIFY)
    finish(s, good);
  else {
    s->phase = SET;
    s->next_at = at;
  }
}

/* UFirebird II §3.3.19. Mask 1 changes only the navigation model. Never
 * save, restart, change static hold speed, or re-run the PPS setup sequence.
 * A SET acknowledgement is not a model readback. */
enum { D_IDLE, D_QUERY, D_SETTLE, D_READBACK };
static void dynamic_retry(struct uc6580_dynamic *d,int64_t now)
{
  if(d->failures<UINT8_MAX)d->failures++;
  d->phase=D_IDLE;
  d->due=now+10000000;
}

size_t uc6580_dynamic_next(struct uc6580_dynamic *d,int64_t now,bool stationary,char *out,size_t size)
{
  unsigned want=stationary?UC_STATIC:UC_PORTABLE;
  bool changed=d->wanted!=want;
  d->wanted=want;
  /* A move during a pending Static verification takes priority. A lost
   * reply does not establish that a previous write had no effect. */
  bool withdraw=changed&&!stationary&&d->static_possible;
  if(!withdraw&&now<d->due&&!(changed&&d->phase==D_IDLE))return 0;
  if(!withdraw&&(d->phase==D_QUERY||d->phase==D_READBACK)){
    d->observed=UC_MODEL_UNKNOWN;
    dynamic_retry(d,now);
    return 0;
  }
  bool write=withdraw||(d->phase==D_IDLE&&
      ((d->observed&&d->observed!=want)||(!stationary&&d->static_possible)));
  const char *command=write?(stationary?"$CFGDYN,1,1,0\r\n":"$CFGDYN,1,0,0\r\n"):"$CFGDYN\r\n";
  size_t n=strlen(command);
  if(n>=size){dynamic_retry(d,now);return 0;}
  memcpy(out,command,n+1);
  if(write){
    if(stationary)d->static_possible=true;
    d->observed=UC_MODEL_UNKNOWN;
    d->phase=D_SETTLE;
    d->due=now+150000;
  }else{
    d->phase=d->phase==D_SETTLE?D_READBACK:D_QUERY;
    d->due=now+1000000;
  }
  return n;
}

void uc6580_dynamic_observe(struct uc6580_dynamic *d,int64_t at,const char *line)
{
  long v[3];
  if((d->phase!=D_QUERY&&d->phase!=D_READBACK)||at<d->due-1000000||at>=d->due||
     strncmp(line,"$CFGDYN,",8)||!numbers(line,v,3)||v[0]<0||v[0]>3||
     v[1]<0||v[1]>1||v[2]<0||v[2]>51500)return;
  d->threshold=(uint16_t)v[2];
  d->observed=v[1]?UC_STATIC:UC_PORTABLE;
  d->static_possible=d->observed==UC_STATIC;
  if(d->phase==D_READBACK&&d->observed!=d->wanted){
    dynamic_retry(d,at);
    return;
  }
  d->phase=D_IDLE;
  d->due=at+(d->observed==d->wanted?60000000:0);
}
