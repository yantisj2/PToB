/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "time_zone_selector.h"
#include "../data/time_zone_data.h"
#include <string.h>

static uint16_t u16(size_t at){return (uint16_t)r2_tz_data[at]|((uint16_t)r2_tz_data[at+1]<<8);}
static uint32_t u32(size_t at){return (uint32_t)u16(at)|((uint32_t)u16(at+2)<<16);}
static int16_t i16(size_t at){uint16_t v=u16(at);return v<=INT16_MAX?(int16_t)v:(int16_t)(-1-(int32_t)(UINT16_MAX-v));}
static bool range(size_t at,size_t n){return at<=sizeof r2_tz_data && n<=sizeof r2_tz_data-at;}
static bool header(void){return sizeof r2_tz_data>=32 && !memcmp(r2_tz_data,"TZ03",4) && u16(28)==sizeof r2_tz_data && u16(30)==3;}
size_t r2_tz_db_size(void){return sizeof r2_tz_data;}
const char *r2_tz_db_version(void){return R2_TZ_DB_VERSION;}
bool r2_tz_db_window(uint64_t t){return header() && t/1000000>=u32(4) && t/1000000<u32(8);}
static size_t record(uint16_t id){
 if(!header()||!id||id>u16(12))return 0;
 size_t at=u16(16)+(size_t)(id-1)*3;
 return range(at,3)?at:0;
}
bool r2_tz_db_known(uint16_t id){return record(id)!=0;}
bool r2_tz_db_offset_span(uint16_t id,uint64_t utc,int16_t *out,
 uint64_t *first_us,uint64_t *until_us){
 if(!out||!r2_tz_db_window(utc))return false;
 size_t r=record(id);if(!r)return false;
 unsigned cal=r2_tz_data[r];if(cal>=u16(14))return false;
 size_t h=u16(18)+cal*6;if(!range(h,6))return false;
 int16_t offset=i16(h);unsigned first=u16(h+2),count=u16(h+4);
 size_t at=u16(20)+(size_t)first*4;
 if(!range(at,(size_t)count*4))return false;
 uint64_t second=utc/1000000;
 uint32_t start=u32(4),end=u32(8),previous=start,span_first=start,until=end;
 for(unsigned i=0;i<count;i++,at+=4){
  uint32_t minute=u16(at)|((uint32_t)r2_tz_data[at+2]<<16);
  if(minute>=(end-start)/60)return false;
  uint32_t transition=start+minute*60;if(transition<=previous)return false;
  previous=transition;
  if(transition<=second){
   int quarters=r2_tz_data[at+3];offset=(int16_t)((quarters<128?quarters:quarters-256)*15);
   span_first=transition;
  }else if(until==end)until=transition;
 }
 if(offset < -840 || offset > 840 || (id==1 && offset))return false;
 *out=offset;
 if(first_us)*first_us=(uint64_t)span_first*1000000;
 if(until_us)*until_us=(uint64_t)until*1000000;
 return true;
}
bool r2_tz_db_offset(uint16_t id,uint64_t utc,int16_t *out){
 return r2_tz_db_offset_span(id,utc,out,NULL,NULL);
}
const char *r2_tz_db_label(struct r2_tz zone){
 size_t r=record(zone.id);if(!r)return NULL;
 size_t at=u16(22)+u16(r+1),end=u16(24);
 if(at>=end||!range(at,end-at))return NULL;
 unsigned count=r2_tz_data[at++];
 if(count*7>end-at)return NULL;
 for(unsigned i=0;i<count;i++,at+=7){
  if(i16(at)==zone.offset_min&&r2_tz_data[at+6]==0)
   return (const char *)r2_tz_data+at+2;
 }
 return NULL;
}
static int floor_cell(int32_t v,int32_t width){return v/width-(v%width<0);}
uint16_t r2_tz_db_geo(int32_t lat,int32_t lon){
 if(!header()||lat < -900000000||lat>900000000||lon < -1800000000||lon>1800000000)return 0;
 if(lon==1800000000)lon=-1800000000;
 size_t directory=u16(24);unsigned grids=u16(26);
 if(!range(directory,2*grids))return 0;
 for(unsigned g=0;g<grids;g++){
  size_t grid=u16(directory+2*g);if(!range(grid,8))return 0;
  unsigned rows=r2_tz_data[grid+4],cols=r2_tz_data[grid+5];
  int scale=r2_tz_data[grid+6];if(scale!=1&&scale!=2)return 0;
  int32_t width=10000000/scale;
  int row=floor_cell(lat,width)-i16(grid)*scale,col=floor_cell(lon,width)-i16(grid+2)*scale;
  if(row<0||col<0||(unsigned)row>=rows||(unsigned)col>=cols)continue;
  if(!range(grid+8,2*(rows+1)))return 0;
  size_t at=grid+u16(grid+8+(unsigned)row*2),end=grid+u16(grid+10+(unsigned)row*2);
  if(at>=end||!range(at,end-at))return 0;
  unsigned prior=0;
  for(unsigned run=0;run<cols && at<end;run++){
   unsigned bound=end-at==1?cols:r2_tz_data[at++];
   unsigned index=r2_tz_data[at++];
   if(bound<=prior||bound>cols)return 0;
   if((unsigned)col<bound){
    if(index==255)return UINT16_MAX;
    return index<=u16(12)?(uint16_t)index:0;
   }
   prior=bound;
  }
  return 0;
 }
 return 0;
}
