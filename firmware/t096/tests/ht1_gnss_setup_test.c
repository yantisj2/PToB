/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT. */
#include "clock.h"
#include "uc6580_setup.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void sentence(char *out, size_t size, const char *payload, const char *end) {
  unsigned checksum=0;
  for(const char *p=payload;*p;++p)checksum^=(unsigned char)*p;
  int n=snprintf(out,size,"$%s*%02X%s",payload,checksum,end);
  assert(n>0&&(size_t)n<size);
}
static void reply(struct uc6580_setup *s, int64_t at, const char *payload) {
  char frame[64];
  sentence(frame,sizeof frame,payload,"");
  uc6580_setup_observe(s,at,frame);
}
static void expect(struct uc6580_setup *s, int64_t at, const char *command) {
  char out[64];
  assert(uc6580_setup_next(s,at,out,sizeof out)==strlen(command));
  assert(!strcmp(command,out));
}

static void setup_sequence(void) {
  struct uc6580_setup s={0};
  char out[64];
  expect(&s,0,"$CFGSYS\r\n");
  uc6580_setup_observe(&s,2,"$CFGSYS,h35155*00");
  assert(!uc6580_setup_next(&s,3,out,sizeof out));
  reply(&s,4,"CFGSYS,h35154");
  expect(&s,5,"$CFGSYS,h11111\r\n");
  assert(!uc6580_setup_next(&s,1500004,out,sizeof out));
  expect(&s,1500005,"$CFGSYS\r\n");
  reply(&s,1500006,"CFGSYS,H11111");
  expect(&s,1500007,"$CFGNAV\r\n");
  reply(&s,1500008,"CFGNAV,200,200,0");
  expect(&s,1500009,"$CFGNAV,1000,1000,100\r\n");
  expect(&s,1650009,"$CFGNAV\r\n");
  reply(&s,1650010,"CFGNAV,1000,1000,0");
  expect(&s,1650011,"$CFGMSG,0,0\r\n");
  reply(&s,1650012,"CFGMSG,200,4,1"); /* An unrelated response cannot advance. */
  assert(s.step==UC6580_GGA);
  reply(&s,1650013,"CFGMSG,200,0,1");
  expect(&s,1650014,"$CFGMSG,0,4\r\n");
  reply(&s,1650015,"CFGMSG,0,4,0");
  expect(&s,1650016,"$CFGMSG,0,4,1\r\n");
  expect(&s,1800016,"$CFGMSG,0,4\r\n");
  reply(&s,1800017,"CFGMSG,0,4,1");
  expect(&s,1800018,"$CFGTP\r\n");
  reply(&s,1800019,"CFGTP,500000,250000,7,-5,800,20");
  expect(&s,1800020,"$CFGTP,1000000,500000,1,-5,800,20\r\n");
  expect(&s,1950020,"$CFGTP\r\n");
  reply(&s,1950021,"CFGTP,1000000,500000,1,-5,800,20");
  expect(&s,1950022,"$CFGMSG,0,2\r\n");
  reply(&s,1950023,"CFGMSG,0,2,0");
  expect(&s,1950024,"$CFGMSG,0,2,1\r\n");
  expect(&s,2100024,"$CFGMSG,0,2\r\n");
  reply(&s,2100025,"CFGMSG,0,2,1");
  assert(s.step==UC6580_DONE&&s.verified==63&&!s.failed);
  assert(!uc6580_setup_next(&s,60000000,out,sizeof out));

  s=(struct uc6580_setup){0};
  expect(&s,0,"$CFGSYS\r\n");
  reply(&s,10,"CFGSYS,h111191"); /* An existing GPS L1 profile is untouched. */
  assert(s.systems==UINT32_C(0x111191));
  expect(&s,11,"$CFGNAV\r\n");
  assert(!uc6580_setup_next(&s,1000011,out,sizeof out));
  assert(s.step==UC6580_GGA&&s.verified==1&&s.failed==(1u<<UC6580_NAV));
  expect(&s,1000012,"$CFGMSG,0,0\r\n");

  s=(struct uc6580_setup){0};
  expect(&s,0,"$CFGSYS\r\n");
  reply(&s,1,"CFGSYS,h1551d5"); /* Stock dual-band profile on HT1-1. */
  expect(&s,2,"$CFGSYS,h111191\r\n");
  expect(&s,1500002,"$CFGSYS\r\n");
  reply(&s,1500003,"CFGSYS,h111191");
  assert(s.step==UC6580_NAV&&s.verified==1&&!s.failed);
}

static void feed(struct r2_clock *c, int64_t at, const char *payload) {
  char frame[128];
  sentence(frame,sizeof frame,payload,"\r\n");
  r2_clock_bytes(c,(const uint8_t *)frame,strlen(frame),at,at);
}

static void independent_diagnostics(void) {
  struct r2_clock c;
  r2_clock_init(&c,0,R2_ASSOC_UNKNOWN);
  r2_clock_pps(&c,1000000,1000000);
  feed(&c,1050000,"GNGGA,000000.00,,,,,0,29,99.99,,,,,,");
  feed(&c,1090000,"GNRMC,000000.00,V,,,,,,,010126,,,N");
  assert(c.view.sats_used==29&&c.view.gga_age_us==40000&&c.view.pps_present);
  assert(c.view.reason==R2_INPUT_VOID&&!c.view.fix_active&&!c.view.source_available);
  const uint32_t faults=c.view.faults;
  static const char unrelated[]="$GPGSV,1,1,04*00\r\n";
  r2_clock_bytes(&c,(const uint8_t *)unrelated,sizeof unrelated-1,1200000,1200000);
  assert(c.view.faults==faults&&c.view.sats_used==29&&c.view.gsv_peak_dbhz==UINT8_MAX);
  feed(&c,1250000,"GPGSV,1,1,02,01,37,145,,02,34,225,,1");
  assert(c.view.gsv_at_s==1&&c.view.gsv_group_sats==2&&!c.view.gsv_peak_dbhz);
  feed(&c,1350000,"GBGSV,3,2,12,01,37,145,42,02,34,225,39,1");
  assert(c.view.gsv_peak_dbhz==42&&c.view.gsv_group_sats==12&&!c.view.fix_active);
  feed(&c,1400000,"GPGSA,A,3,02,03,06,09,12,17,19,23,28,25,,,1.34,0.85,1.04,1");
  feed(&c,1410000,"GBGSA,A,1,,,,,,,,,,,,,99.99,99.99,99.99,4");
  assert(c.gsa_dimension==3&&!c.view.fix_active);
  feed(&c,2050000,"GNRMC,000001.00,A,4004.74005,N,11614.19613,E,0,0,010126,,,A");
  feed(&c,2100000,"GPGSV,1,1,02,01,37,145,20,02,34,225,19");
  assert(c.view.gsv_at_s==1&&c.view.gsv_peak_dbhz==42&&c.view.gsv_group_sats==12);
  feed(&c,2170000,"GNGSA,A,2,02,03,06,09,12,17,19,23,28,25,,,1.34,0.85,1.04,1");
  assert(c.gsa_dimension==2);
  feed(&c,3050000,"GNRMC,000002.00,A,4004.74005,N,11614.19613,E,0,0,010126,,,A");
  feed(&c,4050000,"GNRMC,000003.00,A,4004.74005,N,11614.19613,E,0,0,010126,,,A");
  assert(c.view.fix_active&&!c.view.source_available);
  assert(c.view.gsv_peak_dbhz==UINT8_MAX);
  feed(&c,5050000,"GNRMC,000004.00,V,,,,,,,010126,,,N");
  assert(!c.view.sats_used&&!c.view.pps_present&&!c.view.fix_active&&!c.view.source_available);
  assert(c.gsa_dimension==0);
}

static void established_pps_hold(void)
{
  struct r2_clock c;
  r2_clock_init(&c,0,R2_ASSOC_UNKNOWN);
  for(unsigned i=1;i<=3;++i){
    r2_clock_pps(&c,i*1000000,i*1000000);
    char payload[100];
    snprintf(payload,sizeof payload,"GNRMC,00000%u.00,A,4004.74005,N,11614.19613,E,0,0,010126,,,A",i);
    feed(&c,i*1000000+50000,payload);
  }
  assert(c.view.valid&&c.view.fix_active);
  c.pps_established=true; /* The native owner admits only receiver-qualified, fitted PPS. */
  uint32_t epoch=c.view.source_epoch;
  const uint32_t generation=c.view.generation, faults=c.view.faults;
  feed(&c,3060000,"CFGDYN,3,0,15");
  feed(&c,3070000,"OK");
  feed(&c,3080000,"CFGDYN,3,1,15");
  feed(&c,3090000,"CFGDYN,3,0,15");
  assert(c.pps_established&&c.view.valid&&c.view.fix_active&&c.view.source_epoch==epoch);
  assert(c.view.generation==generation&&c.view.faults==faults);
  feed(&c,3100000,"GNRMC,000003.00,V,,,,,,,010126,,,N");
  assert(c.view.state==R2_TIME_PPS_HOLD&&c.view.valid&&!c.view.fix_active&&c.view.source_epoch==epoch);
  for(int64_t at=4000000;at<=70000000;at+=1000000)r2_clock_pps(&c,at,at);
  assert(c.view.state==R2_TIME_PPS_HOLD&&c.view.valid&&c.view.source_epoch==epoch);
  struct r2_clock expired=c;
  r2_clock_advance(&expired,71500000);
  assert(!expired.pps_established&&!expired.view.valid&&expired.view.source_epoch!=epoch);
  r2_clock_pps(&c,71100000,71100000); /* Phase step or missed edge. */
  assert(!c.pps_established&&!c.view.valid&&c.view.source_epoch!=epoch);
}

static void model_switch(void)
{
  struct uc6580_dynamic d={0};
  char out[64],reply_line[64];
  assert(uc6580_dynamic_next(&d,0,false,out,sizeof out)&&!strcmp(out,"$CFGDYN\r\n"));
  uc6580_dynamic_observe(&d,1,"$CFGDYN,1,1,0*00");
  assert(!d.observed);
  sentence(reply_line,sizeof reply_line,"CFGDYN,3,0,15","");
  uc6580_dynamic_observe(&d,10,reply_line);
  assert(d.observed==UC_PORTABLE&&d.threshold==15);
  assert(!uc6580_dynamic_next(&d,100,false,out,sizeof out));
  assert(uc6580_dynamic_next(&d,200,true,out,sizeof out)&&!strcmp(out,"$CFGDYN,1,1,0\r\n"));
  assert(!d.observed&&!uc6580_dynamic_next(&d,150199,true,out,sizeof out));
  assert(uc6580_dynamic_next(&d,150200,true,out,sizeof out)&&!strcmp(out,"$CFGDYN\r\n"));
  sentence(reply_line,sizeof reply_line,"CFGDYN,3,1,15","");
  uc6580_dynamic_observe(&d,150100,reply_line);
  assert(!d.observed);
  uc6580_dynamic_observe(&d,150300,reply_line);
  assert(d.observed==UC_STATIC&&d.threshold==15&&!d.failures);
  assert(uc6580_dynamic_next(&d,150400,false,out,sizeof out)&&!strcmp(out,"$CFGDYN,1,0,0\r\n"));
  assert(uc6580_dynamic_next(&d,300400,false,out,sizeof out));
  sentence(reply_line,sizeof reply_line,"CFGDYN,3,0,15","");
  uc6580_dynamic_observe(&d,300450,reply_line);
  assert(d.observed==UC_PORTABLE&&d.threshold==15);
  /* Movement while the Static write is still unconfirmed. */
  assert(uc6580_dynamic_next(&d,310000,true,out,sizeof out));
  assert(uc6580_dynamic_next(&d,320000,false,out,sizeof out)&&!strcmp(out,"$CFGDYN,1,0,0\r\n"));
  assert(uc6580_dynamic_next(&d,470000,false,out,sizeof out));
  assert(!uc6580_dynamic_next(&d,1470000,false,out,sizeof out));
  assert(!d.observed&&d.failures==1);
  assert(!uc6580_dynamic_next(&d,1470001,false,out,sizeof out));
  assert(uc6580_dynamic_next(&d,11470000,false,out,sizeof out)&&!strcmp(out,"$CFGDYN,1,0,0\r\n"));
}

int main(void) {
  setup_sequence();
  model_switch();
  independent_diagnostics();
  established_pps_hold();
  puts("PASS UC6580 configuration, independent fix diagnostics and qualified PPS hold/withdrawal");
}
