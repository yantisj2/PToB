/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
static bool ht1_position_live(const struct r2_ui_model *m,uint64_t now)
{
 const struct r2_position *p=&m->map_position;
 if(!p->valid||!m->clock.fix_active||m->clock.input_error||now<m->sampled_ms||
    p->received_us<0||m->clock.mono_us<p->received_us)return false;
 int64_t age=m->clock.mono_us-p->received_us;
 if(age>=R2_GPS_FRESH_US||now-m->sampled_ms>=(uint64_t)(R2_GPS_FRESH_US-age+999)/1000)return false;
 return true;
}

/* Fixed aircraft, moving horizon. The signed distance field is proportional
 * to gravity in the display plane. Upright is level, glass up looks down
 * at earth and glass down looks up at sky. The short rungs mark roughly ten-degree steps near level. */
static bool ht1_horizon(uint8_t *fb,const struct r2_ui_status *s)
{
 const int cx=39,cy=39;
 bool valid=s->right||s->top||s->face;
 for(int y=-38;y<=38;y++){
  for(int x=-38;x<=38;x++){
   int r=x*x+y*y;
   if(r>38*38)continue;
   unsigned ink=C_PANEL;
   if(r>37*37|| (r>24*24&&r<=25*25))ink=C_BEZEL;
   else if(r<=24*24&&valid){
    int d=y*s->top-x*s->right+42*s->face;
    int along=x*s->top+y*s->right;
    if(along<0)along=-along;
    ink=d>0?R2_UI_COLOR_EARTH:R2_UI_COLOR_SKY;
    if(d<0)d=-d;
    if(d<=50)ink=C_WHITE;
    else if((d>=680&&d<780&&along<450)||(d>=1400&&d<1500&&along<750))ink=C_DIM;
   }
   R2_UI_BOOL_CALL(pixel(fb,cx+x,cy+y,ink));
  }
 }
 /* Rotate the cardinal inscriptions with the 16-sector magnetic solution. */
 static const int8_t sin32[]={0,20,38,56,71,83,92,98,100,98,92,83,71,56,38,20,
                             0,-20,-38,-56,-71,-83,-92,-98,-100,-98,-92,-83,-71,-56,-38,-20};
 for(unsigned i=0;i<32;i++){
  int dx=sin32[i],dy=-sin32[(i+8)%32];
  int length=i%2?35:33;
  R2_UI_BOOL_CALL(line(fb,cx+dx*36/100,cy+dy*36/100,cx+dx*length/100,cy+dy*length/100,i%2?R2_UI_COLOR_GREY:C_DIM));
  if(s->heading){
   unsigned bearing=(i+2*(s->heading-1))%32;
   if(!(bearing%8)){
    char cardinal[]={"NESW"[bearing/8],0};
    R2_UI_BOOL_CALL(ht1_label(fb,cx+dx*29/100-2,cy+dy*29/100-3,cardinal,bearing?C_WHITE:C_CYAN));
   }
  }
 }
 for(int i=0;i<4;i++)R2_UI_BOOL_CALL(fill(fb,cx-3+i,1+i,7-2*i,1,C_AMBER));
 if(!valid)return ht1_center(fb,15,49,36,s->activity?"TILT --":"NO IMU",C_AMBER);
 for(int side=-1;side<=1;side+=2){
  int x=cx+(side<0?-17:5);
  R2_UI_BOOL_CALL(fill(fb,x-1,cy-2,15,5,R2_UI_COLOR_BLACK));
  R2_UI_BOOL_CALL(fill(fb,cx+side*5-2,cy,5,6,R2_UI_COLOR_BLACK));
  R2_UI_BOOL_CALL(fill(fb,x,cy-1,13,3,C_AMBER));
  R2_UI_BOOL_CALL(fill(fb,cx+side*5-1,cy,3,5,C_AMBER));
 }
 R2_UI_BOOL_CALL(fill(fb,cx-2,cy-2,5,5,R2_UI_COLOR_BLACK));
 return fill(fb,cx-1,cy-1,3,3,C_AMBER);
}

static bool ht1_coord(uint8_t *fb,int y,int32_t e7,const char *hemisphere,bool live)
{
 int dx=ht1_portrait?-79:0;
 char value[16]="---.-----";
 if(live){
  unsigned e5=(unsigned)(((e7<0?-(int64_t)e7:e7)+50)/100);
  R2_UI_BOOL_CALL(snprintf(value,sizeof value,"%u.%05u",e5/100000,e5%100000));
 }
 char h[]={live?hemisphere[e7<0]:'-',0};
 R2_UI_BOOL_CALL(ht1_label(fb,dx+87,y,h,C_CYAN));
 return ht1_label(fb,dx+151-6*(int)strlen(value),y,value,live?C_WHITE:C_DIM);
}

static bool ht1_instrument(uint8_t *fb,const struct r2_ui_model *m,const struct r2_ui_status *s,uint64_t now)
{
 const struct r2_clock_view *c=&m->clock;
 bool live=ht1_position_live(m,now);
 uint64_t elapsed=now-m->sampled_ms;
 bool rx=!c->input_error&&elapsed<2500&&c->mono_us>=0;
 bool gga=rx&&c->gga_age_us>=0&&c->gga_age_us<R2_GPS_FRESH_US-(int64_t)elapsed*1000;
 unsigned peak=c->gsv_peak_dbhz;
 bool signal=rx&&peak!=UINT8_MAX&&
  (uint8_t)((c->mono_us/1000000)-c->gsv_at_s)+(c->mono_us%1000000+elapsed*1000)/1000000<3;
 const char *fix=c->input_error?"ERR":!live?"--":m->gnss_dimension==3&&gga&&c->sats_used>=4?"3D":
                 m->gnss_dimension==2?"2D":"FIX";
 const int dx=ht1_portrait?-79:0,dy=ht1_portrait?80:0;
 R2_UI_BOOL_CALL(ht1_horizon(fb,s));
 R2_UI_BOOL_CALL(ht1_panel(fb,dx+80,dy+1,77,13));
 R2_UI_BOOL_CALL(ht1_label(fb,dx+85,dy+4,"GNSS",C_WHITE));
 R2_UI_BOOL_CALL(ht1_center(fb,dx+110,22,dy+4,fix,live?C_GREEN:C_AMBER));
 R2_UI_BOOL_CALL(ht1_battery_at(fb,s->battery_level,dx+136,dy+4));
 R2_UI_BOOL_CALL(ht1_panel(fb,dx+80,dy+16,77,45));
 R2_UI_BOOL_CALL(ht1_coord(fb,dy+20,m->map_position.latitude_e7,"NS",live));
 R2_UI_BOOL_CALL(ht1_coord(fb,dy+31,m->map_position.longitude_e7,"EW",live));
 R2_UI_BOOL_CALL(fill(fb,dx+85,dy+41,67,1,C_BEZEL));
 char sv[8]="--",cn[8]="--";
 if(gga&&c->sats_used<=99)R2_UI_BOOL_CALL(snprintf(sv,sizeof sv,"%02u",c->sats_used));
 if(signal&&peak&&peak<=99)R2_UI_BOOL_CALL(snprintf(cn,sizeof cn,"%02u",peak));
 R2_UI_BOOL_CALL(ht1_label(fb,dx+86,dy+47,sv,C_WHITE));
 R2_UI_BOOL_CALL(ht1_label(fb,dx+100,dy+47,"SV",C_DIM));
 for(unsigned i=0;i<4;i++){
  int height=3+2*i;
  R2_UI_BOOL_CALL(fill(fb,dx+118+4*i,dy+55-height,3,height,signal&&peak>=20+7*i?C_CYAN:C_BEZEL));
 }
 R2_UI_BOOL_CALL(ht1_label(fb,dx+139,dy+47,cn,C_CYAN));
 R2_UI_BOOL_CALL(ht1_panel(fb,dx+80,dy+63,77,15));
 if(s->activity==HT1_STILL){
  unsigned t=m->imu_quiet_s;
  char duration[8];
  if(t<3600)R2_UI_BOOL_CALL(snprintf(duration,sizeof duration,"%02uM%02uS",t/60,t%60));
  else if(t<86400)R2_UI_BOOL_CALL(snprintf(duration,sizeof duration,"%02uH%02uM",t/3600,t/60%60));
  else if(t<100*86400)R2_UI_BOOL_CALL(snprintf(duration,sizeof duration,"%02uD%02uH",t/86400,t/3600%24));
  else R2_UI_BOOL_CALL(snprintf(duration,sizeof duration,"%uD",t/86400));
  R2_UI_BOOL_CALL(ht1_label(fb,dx+83,dy+67,"STILL",C_DIM));
  return ht1_label(fb,dx+119,dy+67,duration,C_GREEN);
 }
 R2_UI_BOOL_CALL(ht1_label(fb,dx+86,dy+67,"IMU",C_DIM));
 const char *state=s->activity==HT1_MOVED?"MOVED":s->activity?"WAIT":"--";
 return ht1_center(fb,dx+110,44,dy+67,state,s->activity==HT1_MOVED?C_AMBER:C_DIM);
}
