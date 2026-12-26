/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */

/* Three columns by five pixels for secondary labels on the 160 × 80 panel. */
static bool ht1_map_micro(uint8_t *fb,int x,int y,const uint8_t glyphs[][3],unsigned count,uint16_t ink)
{
 for(unsigned i=0;i<count;i++,x+=4){
  for(int col=0;col<3;col++)for(unsigned row=0;row<5;row++)
   if(glyphs[i][col]&(1u<<row))R2_UI_BOOL_CALL(pixel(fb,x+col,y+(int)row,ink));
 }
 return true;
}

#ifdef R2_HT1_MINIMAP
#ifdef R2_USB_MINIMAP
/* One immutable boot-selected page. Setup never runs with the UI active. */
extern const uint8_t *r2_chart;
static int32_t chart_word(unsigned offset)
{
 int32_t value;
 memcpy(&value,r2_chart+offset,sizeof value);
 return value; /* little-endian nRF52840 */
}
#define HT1_MAP_WIDTH 160
#define HT1_MAP_HEIGHT 64
#define HT1_MAP_ROW_COPY 1
#define HT1_MAP_RUN_BITS 4
#define HT1_MAP_LAT_E7 chart_word(36)
#define HT1_MAP_LON_E7 chart_word(40)
#define HT1_MAP_LAT_SPAN_E7 chart_word(44)
#define HT1_MAP_LON_SPAN_E7 chart_word(48)
#define HT1_MAP_HEIGHT_MILLIMILES chart_word(52)
#define ht1_map_runs (r2_chart+56)
#define HT1_RUN_COUNT ((unsigned)chart_word(8))
#else
#include "ht1_map_data.h"
#define HT1_RUN_COUNT (sizeof ht1_map_runs)
#endif

/* Maps created before the zoom was configurable span two miles vertically. */
#ifndef HT1_MAP_HEIGHT_MILLIMILES
#define HT1_MAP_HEIGHT_MILLIMILES 2000
#ifndef HT1_MAP_RUN_BITS
#define HT1_MAP_RUN_BITS 3
#endif
#endif

_Static_assert(HT1_MAP_WIDTH==R2_UI_WIDTH&&HT1_MAP_HEIGHT==HT1_MAP_H,"HT1 map dimensions");

static bool ht1_map_credit(uint8_t *fb)
{
#ifdef HT1_MAP_SAMPLE
 static const uint8_t credit[][3]={{31,17,14},{31,21,21},{31,2,31},{31,17,31}}; /* DEMO */
#else
 static const uint8_t credit[][3]={
  {31,17,31},{31,5,7},{31,21,21},{31,6,31},      /* OPEN */
  {23,21,29},{1,31,1},{31,13,23},{31,21,21},    /* STRE */
  {31,21,21},{1,31,1},{31,1,31},{30,5,30},{31,5,7} /* ETMAP */
 };
#endif
 const unsigned count=sizeof credit/sizeof credit[0];
 R2_UI_BOOL_CALL(ht1_map_micro(fb,4,HT1_MAP_H-6,credit,count,C_BG));
 return ht1_map_micro(fb,3,HT1_MAP_H-7,credit,count,C_DIM);
}

/* Only the full-frame renderer decodes a chart. The asset generator or
 * boot validator has checked every run and previous-row reference. Both
 * orientations use the same linear palette buffer until compaction. */
_Static_assert(HT1_MAP_H*R2_UI_WIDTH<=R2_UI_FRAME_BYTES,"chart must fit the frame");
static bool ht1_map_span(uint8_t *out,unsigned width,unsigned ink)
{
#ifdef R2_UI_FILL_ROW
 return R2_UI_FILL_ROW(out,0,0,width,ink);
#else
 memset(out,(uint8_t)ink,width);
 return true;
#endif
}

static bool ht1_map_background(uint8_t *fb)
{
 static const uint8_t colors[]={R2_UI_COLOR_MAP_LAND,R2_UI_COLOR_MAP_WOOD,R2_UI_COLOR_MAP_WOOD_EDGE,
  R2_UI_COLOR_MAP_WATER,R2_UI_COLOR_MAP_SHORE,R2_UI_COLOR_MAP_BEACH,R2_UI_COLOR_MAP_ROAD_EDGE,
  R2_UI_COLOR_MAP_ROAD,R2_UI_COLOR_MAP_LOCAL_ROAD};
 const unsigned mask=(1u<<HT1_MAP_RUN_BITS)-1;
 uint8_t *out=fb;
 for(unsigned i=0;i<HT1_RUN_COUNT;i++){
#ifdef HT1_MAP_ROW_COPY
  unsigned token=ht1_map_runs[i],material=token&mask,width=(token>>4)+1;
  if(material<sizeof colors){
   R2_UI_BOOL_CALL(ht1_map_span(out,width,colors[material]));
   out+=width;
  }else{
   static const int8_t shifts[]={-1,1,-2,2};
   int shift=material<12?0:shifts[material-12];
   if(material<12)width+=(material-9)*16;
   const uint8_t *src=out-R2_UI_WIDTH+shift;
   while(width--){
    R2_UI_PIXEL_CHECKPOINT();
    *out++=*src++;
   }
  }
#else
  unsigned runs=ht1_map_runs[i],count=1;
#ifdef HT1_MAP_PAIR_TAG
  if((runs&mask)==HT1_MAP_PAIR_TAG){
   runs=ht1_map_pairs[runs>>HT1_MAP_RUN_BITS];
   count=2;
  }
#endif
  do {
   unsigned run=runs&UINT8_MAX,width=(run>>HT1_MAP_RUN_BITS)+1;
   R2_UI_BOOL_CALL(ht1_map_span(out,width,colors[run&mask]));
   out+=width;
   runs>>=8;
  } while(--count);
#endif
 }
 return out==fb+HT1_MAP_H*R2_UI_WIDTH;
}

/* Receiver and basemap share the same north-up local projection. */
static bool ht1_map_offset(const struct r2_ui_model *m,uint64_t now,int64_t *east,int64_t *north)
{
 const struct r2_position *p=&m->map_position;
 if(!ht1_position_live(m,now))return false;
 *north=(int64_t)p->latitude_e7-HT1_MAP_LAT_E7;
 *east=(int64_t)p->longitude_e7-HT1_MAP_LON_E7;
 if(*east>INT64_C(1800000000))*east-=INT64_C(3600000000);
 if(*east< -INT64_C(1800000000))*east+=INT64_C(3600000000);
 return true;
}

static bool ht1_map_inside(int64_t east,int64_t north,int *x,int *y)
{
 if(east< -HT1_MAP_LON_SPAN_E7||east>HT1_MAP_LON_SPAN_E7||
    north< -HT1_MAP_LAT_SPAN_E7||north>HT1_MAP_LAT_SPAN_E7)return false;
 *x=(int)((east+HT1_MAP_LON_SPAN_E7)*R2_UI_WIDTH/(2*HT1_MAP_LON_SPAN_E7));
 *y=(int)((HT1_MAP_LAT_SPAN_E7-north)*HT1_MAP_H/(2*HT1_MAP_LAT_SPAN_E7));
 if(*x==R2_UI_WIDTH)--*x;
 if(*y==HT1_MAP_H)--*y;
 return true;
}

/* Estimated surface distance in the local projection, through 99 miles. */
static unsigned ht1_map_range(int64_t east,int64_t north)
{
 int64_t x=east*HT1_MAP_HEIGHT_MILLIMILES*R2_UI_WIDTH/(2*HT1_MAP_H*HT1_MAP_LON_SPAN_E7);
 int64_t y=north*HT1_MAP_HEIGHT_MILLIMILES/(2*HT1_MAP_LAT_SPAN_E7);
 uint64_t square=(uint64_t)(x*x)+(uint64_t)(y*y);
 unsigned low=0,high=9902;
 while(low+1<high){
  unsigned middle=(low+high)/2;
  uint64_t radius=(uint64_t)middle*10-5; /* Round to the nearest hundredth. */
  if(radius*radius<=square)low=middle;
  else high=middle;
 }
 return low;
}

static bool ht1_map_marker(uint8_t *fb,int x,int y,unsigned heading)
{
 /* Rotate the arrow in chart coordinates. Keep its pivot at the fix. */
 if(heading&&heading<=16){
  static const int8_t sine[16]={0,12,23,30,32,30,23,12,0,-12,-23,-30,-32,-30,-23,-12};
  int east=sine[heading-1],north=sine[(heading+3)%16];
  for(int dy=-7;dy<=7;dy++){
   if(y+dy<0||y+dy>=HT1_MAP_H)continue;
   for(int dx=-7;dx<=7;dx++){
    if(x+dx<0||x+dx>=(int)HT1_WIDTH)continue;
    int ahead=dx*east-dy*north,side=dx*north+dy*east;
    if(side<0)side=-side;
    int tip=ahead+2*side,tail=ahead+side/2;
    if(tip<=256&&tail>=-96)
     R2_UI_BOOL_CALL(pixel(fb,x+dx,y+dy,tip<=192&&tail>=-48?C_CYAN:C_BG));
   }
  }
  return true;
 }
 /* Dark outlines preserve both shapes over roads, sand and forest. Clip at
  * the chart boundary so a fix on the bottom edge cannot touch the readout. */
 for(int dy=-2;dy<=2;dy++){
  int row=y+dy,half=dy==-2||dy==2?1:2;
  if(row>=0&&row<HT1_MAP_H)R2_UI_BOOL_CALL(fill(fb,x-half,row,2*half+1,1,C_BG));
 }
 for(int dy=-1;dy<=1;dy++){
  int row=y+dy,half=dy==0?1:0;
  if(row>=0&&row<HT1_MAP_H)R2_UI_BOOL_CALL(fill(fb,x-half,row,2*half+1,1,C_CYAN));
 }
 return true;
}

static bool ht1_map_tx(uint8_t *fb,uint16_t ink)
{
 const int x=HT1_WIDTH/2,y=HT1_MAP_H/2;
 for(int dy=-5;dy<=5;dy++){
  int half=5-(dy<0?-dy:dy);
  R2_UI_BOOL_CALL(fill(fb,x-half,y+dy,2*half+1,1,C_BG));
 }
 R2_UI_BOOL_CALL(line(fb,x,y-4,x+4,y,ink));
 R2_UI_BOOL_CALL(line(fb,x+4,y,x,y+4,ink));
 R2_UI_BOOL_CALL(line(fb,x,y+4,x-4,y,ink));
 return line(fb,x-4,y,x,y-4,ink);
}
#endif

static bool ht1_map_radio(uint8_t *fb,const struct r2_lora_view *v,uint64_t elapsed,unsigned bars)
{
 const int dx=ht1_portrait?14:0,dy=ht1_portrait?38:0;
 if(bars){
  R2_UI_BOOL_CALL(ht1_label(fb,4+dx,69+dy,"LoRa",C_WHITE));
  for(unsigned i=0;i<4;i++)
   R2_UI_BOOL_CALL(fill(fb,29+dx+(int)i*3,73+dy-(int)i,2,3+(int)i,i<bars?C_CYAN:C_BEZEL));
  return true;
 }
 /* Activity ages actual received frames, independently of the timing fit. */
 static const uint8_t rx_label[][3]={{31,13,23},{27,4,27}};
 bool seen=!v->transmitter&&v->activity_kind&&elapsed!=UINT64_MAX;
 char timer[6]="--";
 if(seen){
  uint32_t age=elapsed>UINT32_MAX-v->activity_age_ms?UINT32_MAX:v->activity_age_ms+(uint32_t)elapsed;
  unsigned seconds=age/1000;
  if(seconds<3600)R2_UI_BOOL_CALL(snprintf(timer,sizeof timer,"%02u:%02u",seconds/60,seconds%60));
  else if(seconds<360000)R2_UI_BOOL_CALL(snprintf(timer,sizeof timer,"%uh%02u",seconds/3600,seconds/60%60));
  else R2_UI_BOOL_CALL(snprintf(timer,sizeof timer,"99h+"));
 }
 R2_UI_BOOL_CALL(ht1_map_micro(fb,4+dx,70+dy,rx_label,2,seen?C_AMBER:C_DIM));
 return ht1_center(fb,13+dx,30,69+dy,timer,seen?C_WHITE:C_DIM);
}

static bool ht1_minimap(uint8_t *fb,const struct r2_ui_model *m,uint64_t now,unsigned heading)
{
 char range[16]="--",rms[16]="RMS --";
 const struct r2_lora_view *v=&m->lora;
 uint64_t sampled=v->sampled_us/1000,elapsed=now>=sampled?now-sampled:UINT64_MAX;
 bool rx=ht1_lora_receiving(m,now);
 unsigned bars=rx?ht1_lora_rssi_bars(v,now):0;
 uint16_t tx_ink=bars?C_GREEN:C_AMBER;
#ifdef R2_HT1_MINIMAP
#ifdef R2_USB_MINIMAP
 if(r2_chart){
#endif
 R2_UI_BOOL_CALL(ht1_map_background(fb));
 if(ht1_portrait){
  /* Keep the full extent below the 1:1 detail. The last 32 rows are
   * temporary storage until the original has been compacted in place. */
  for(int row=0;row<32;row++)for(int col=0;col<80;col++)
   R2_UI_BOOL_CALL(pixel(fb,col,128+row,fb[row*320+2*col]));
  for(int row=0;row<64;row++)for(int col=0;col<80;col++)
   R2_UI_BOOL_CALL(pixel(fb,col,row,fb[row*160+40+col]));
  for(int row=0;row<32;row++)for(int col=0;col<80;col++)
   R2_UI_BOOL_CALL(pixel(fb,col,66+row,fb[(128+row)*80+col]));
  R2_UI_BOOL_CALL(fill(fb,0,64,80,2,C_BG));
  R2_UI_BOOL_CALL(fill(fb,38,80,5,5,C_BG));
  R2_UI_BOOL_CALL(fill(fb,39,81,3,3,tx_ink));
 }
 R2_UI_BOOL_CALL(ht1_map_credit(fb));
 int64_t east,north;
 int x,y;
 R2_UI_BOOL_CALL(ht1_map_tx(fb,tx_ink));
 if(ht1_map_offset(m,now,&east,&north)){
  unsigned distance;
  R2_UI_OPTIONAL_CALL(distance=ht1_map_range(east,north));
  if(distance>9900)R2_UI_BOOL_CALL(snprintf(range,sizeof range,">99MI"));
  else if(distance>=1000)R2_UI_BOOL_CALL(snprintf(range,sizeof range,"%u.%uMI",distance/100,distance%100/10));
  else R2_UI_BOOL_CALL(snprintf(range,sizeof range,"%u.%02uMI",distance/100,distance%100));
  if(ht1_map_inside(east,north,&x,&y)){
   if(ht1_portrait){
    R2_UI_BOOL_CALL(fill(fb,x/2-1,66+y/2,3,1,C_CYAN));
    x-=40;
   }
   if(x>=0&&x<(int)HT1_WIDTH)R2_UI_BOOL_CALL(ht1_map_marker(fb,x,y,heading));
  }
 }
#endif
#ifdef R2_USB_MINIMAP
 }else
#endif
#if !defined(R2_HT1_MINIMAP) || defined(R2_USB_MINIMAP)
 {
 (void)heading;
 R2_UI_BOOL_CALL(fill(fb,0,0,HT1_WIDTH,ht1_portrait?98:HT1_MAP_H,C_BG));
 if(ht1_portrait){
  R2_UI_BOOL_CALL(ht1_center(fb,0,80,39,"MAP",C_DIM));
  R2_UI_BOOL_CALL(ht1_center(fb,0,80,51,"NOT LOADED",C_DIM));
 }else R2_UI_BOOL_CALL(ht1_center(fb,0,R2_UI_WIDTH,28,"MAP NOT LOADED",C_DIM));
 }
#endif
 bool measured=rx&&lora_rms_current(m,now)&&lora_metric_ns(v)!=UINT32_MAX;
 if(measured){
  unsigned ns=lora_metric_ns(v);
  if(ns<1000)R2_UI_BOOL_CALL(snprintf(rms,sizeof rms,"RMS %uns",ns));
  else if(ns<10000)R2_UI_BOOL_CALL(snprintf(rms,sizeof rms,"RMS %u.%uus",ns/1000,ns%1000/100));
  else if(ns<1000000)R2_UI_BOOL_CALL(snprintf(rms,sizeof rms,"RMS %uus",ns/1000));
  else if(ns<10000000)R2_UI_BOOL_CALL(snprintf(rms,sizeof rms,"RMS %u.%ums",ns/1000000,ns%1000000/100000));
  else R2_UI_BOOL_CALL(snprintf(rms,sizeof rms,"RMS %ums",ns/1000000));
 }
 if(ht1_portrait){
  R2_UI_BOOL_CALL(fill(fb,0,98,80,62,C_BG));
  R2_UI_BOOL_CALL(ht1_panel(fb,3,101,74,56));
  R2_UI_BOOL_CALL(ht1_map_radio(fb,v,elapsed,bars));
  R2_UI_BOOL_CALL(fill(fb,8,119,64,1,C_BEZEL));
  R2_UI_BOOL_CALL(ht1_label(fb,8,126,"TX",tx_ink));
  R2_UI_BOOL_CALL(ht1_label(fb,72-6*(int)strlen(range),126,range,range[0]=='-'?C_DIM:C_WHITE));
  return ht1_center(fb,0,80,143,rms,measured?C_WHITE:C_DIM);
 }
 R2_UI_BOOL_CALL(fill(fb,0,HT1_MAP_H,R2_UI_WIDTH,R2_UI_HEIGHT-HT1_MAP_H,C_BG));
 R2_UI_BOOL_CALL(fill(fb,0,HT1_MAP_H,R2_UI_WIDTH,1,R2_UI_COLOR_MAP_DIVIDER));
 R2_UI_BOOL_CALL(fill(fb,44,68,1,9,R2_UI_COLOR_MAP_DIVIDER));
 R2_UI_BOOL_CALL(fill(fb,100,68,1,9,R2_UI_COLOR_MAP_DIVIDER));
 R2_UI_BOOL_CALL(ht1_map_radio(fb,v,elapsed,bars));
 R2_UI_BOOL_CALL(ht1_label(fb,48,69,"TX",tx_ink));
 R2_UI_BOOL_CALL(ht1_label(fb,97-6*(int)strlen(range),69,range,range[0]=='-'?C_DIM:C_WHITE));
 return ht1_center(fb,101,59,69,rms,measured?C_WHITE:C_DIM);
}
