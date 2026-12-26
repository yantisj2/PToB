/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */

static bool __attribute__((noinline)) ht1_peer_label(uint8_t *fb,int y,const char *text,uint16_t ink)
{
 return ht1_label(fb,98,y,text,ink);
}
static void ht1_alias(char out[7],uint64_t id)
{
 char name[25];
 r2_ui_identity_name(name,id,NULL);
 for(unsigned i=0;i<6;++i){
  char c=name[i];
  out[i]=c>='a'&&c<='z'?(char)(c-'a'+'A'):c;
  if(!c)return;
 }
 out[6]=0;
}

static bool ht1_link_recent(const struct r2_ui_model *m,uint64_t now)
{
 return now>=m->sampled_ms&&m->ble_rx_age_ms<1500&&
        now-m->sampled_ms<1500-m->ble_rx_age_ms;
}

static bool ht1_proximity_peer(uint8_t *fb,const struct r2_ht1_peer *peer,unsigned slot,bool selected,bool faded)
{
 const bool east=!(slot&1),south=(slot&2)!=0,relay=(peer->flags&R2_HT1_PEER_RELAY)!=0;
 const bool publishing=(peer->flags&R2_HT1_PEER_PUBLISHING)!=0;
 int weakness=-peer->rssi_dbm-52;
 if(weakness<0)weakness=0;
 if(weakness>44)weakness=44;
 int radius=10+(weakness*14+22)/44;
 int dx=(radius*4+2)/5,dy=(radius*3+2)/5;
 int cx=ht1_portrait?39:46,cy=ht1_portrait?63:40;
 int x=cx+(east?dx:-dx),y=cy+(south?dy:-dy);
 unsigned ink=selected?C_CYAN:faded||(relay&&!publishing)?C_DIM:C_WHITE;
 if(selected)R2_UI_BOOL_CALL(line(fb,cx,cy,x,y,C_CYAN));
 if(relay){
  R2_UI_BOOL_CALL(fill(fb,x-2,y-2,5,5,ink));
  if(!publishing&&!selected)R2_UI_BOOL_CALL(fill(fb,x-1,y-1,3,3,C_BG));
 }else{
  for(int i=0;i<4;++i){
   R2_UI_BOOL_CALL(pixel(fb,x-2+i,y-(i<2?i:4-i),ink));
   R2_UI_BOOL_CALL(pixel(fb,x+2-i,y+(i<2?i:4-i),ink));
  }
 }
 char name[7],role[4]="GM";
 R2_UI_OPTIONAL_CALL(ht1_alias(name,peer->id));
 if(relay){
  role[0]='R';role[1]='C';
  role[2]=peer->depth&&peer->depth<10?(char)('0'+peer->depth):0;
 }
 int name_x=east?89-(int)strlen(name)*6:5,role_x=east?89-(int)strlen(role)*6:5;
 if(ht1_portrait){
  name_x=east?78-(int)strlen(name)*6:2;
  role_x=east?78-(int)strlen(role)*6:2;
  R2_UI_BOOL_CALL(ht1_label(fb,name_x,south?90:29,name,ink));
  return ht1_label(fb,role_x,south?81:38,role,C_DIM);
 }
 R2_UI_BOOL_CALL(ht1_label(fb,name_x,south?58:17,name,ink));
 return ht1_label(fb,role_x,south?49:26,role,C_DIM);
}

static bool ht1_proximity_plot(uint8_t *fb,const struct r2_ui_model *m,uint64_t now,bool live)
{
 int cx=ht1_portrait?39:46,cy=ht1_portrait?63:40;
 for(int radius=10;radius<=24;radius+=7)
  R2_UI_BOOL_CALL(circle(fb,cx,cy,radius,UI_COLOR(BUTTON_SHADOW)));
 bool any=false;
 const struct r2_ht1_peers *observed=m->proximity.peers;
 for(unsigned i=0;observed&&i<R2_HT1_PEERS;++i){
  struct r2_ht1_peer peer=observed->peers[i];
  uint32_t age=(uint32_t)now-peer.seen_ms;
  if(!peer.id||age>=R2_HT1_PEER_CACHE_MS)continue;
  bool selected=live&&peer.id==m->proximity.parent;
  any=true;
  R2_UI_BOOL_CALL(ht1_proximity_peer(fb,&peer,i,selected,age>=R2_HT1_PEER_FRESH_MS));
 }
 R2_UI_BOOL_CALL(fill(fb,cx-2,cy-2,5,5,C_WHITE));
 R2_UI_BOOL_CALL(fill(fb,cx-1,cy-1,3,3,C_BG));
 R2_UI_BOOL_CALL(pixel(fb,cx,cy,C_WHITE));
 if(!any&&m->profile_rc){
  if(ht1_portrait)return ht1_center(fb,0,80,90,"NO PEERS",C_DIM);
  R2_UI_BOOL_CALL(fill(fb,20,56,51,10,C_BG));
  return ht1_label(fb,22,57,"NO PEERS",C_DIM);
 }
 return true;
}

static bool ht1_proximity_path(uint8_t *fb,const struct r2_ui_model *m,bool live,bool lora_selected,
                               bool relaying)
{
 const struct r2_ht1_proximity *v=&m->proximity;
 char alias[7],relay_role[4]={'R','C',(char)('0'+v->relay_depth),0};
 const char *role=!m->profile_rc?"GM":relaying?relay_role:"RX";
 if(ht1_portrait){
  R2_UI_BOOL_CALL(ht1_panel(fb,3,100,74,33));
  if(!m->profile_rc)return ht1_center(fb,0,80,113,"LOCAL GNSS",C_WHITE);
  if(live){
   R2_UI_OPTIONAL_CALL(ht1_alias(alias,v->root));
   R2_UI_BOOL_CALL(row_label8(fb,107,"GM",C_DIM));
   R2_UI_BOOL_CALL(ht1_label(fb,32,107,alias,C_WHITE));
   if(v->parent&&v->parent==v->root)return row_label8(fb,119,"DIRECT",C_CYAN);
   R2_UI_OPTIONAL_CALL(ht1_alias(alias,v->parent));
   R2_UI_BOOL_CALL(row_label8(fb,119,"VIA",C_DIM));
   return ht1_label(fb,32,119,alias,C_CYAN);
  }
  R2_UI_BOOL_CALL(row_label8(fb,107,lora_selected?"LoRa TIME":m->ble_local_holdover?"HOLDOVER":"WAIT TIME",C_AMBER));
  if(v->root){
   R2_UI_OPTIONAL_CALL(ht1_alias(alias,v->root));
   R2_UI_BOOL_CALL(row_label8(fb,119,"LAST",C_DIM));
   return ht1_label(fb,38,119,alias,C_DIM);
  }
  char hop[]="MIN HOP 0";
  hop[8]+=(char)m->ble_min_hop;
  return row_label8(fb,119,m->ble_min_hop?hop:"NO PARENT",C_DIM);
 }
 R2_UI_BOOL_CALL(label(fb,98,18,role,2,C_WHITE));
 if(!m->profile_rc)return ht1_peer_label(fb,41,"LOCAL GNSS",C_WHITE);
 if(live){
  R2_UI_OPTIONAL_CALL(ht1_alias(alias,v->root));
  R2_UI_BOOL_CALL(ht1_peer_label(fb,41,"GM",C_WHITE));
  R2_UI_BOOL_CALL(ht1_label(fb,116,41,alias,C_WHITE));
  if(v->parent&&v->parent==v->root)return ht1_peer_label(fb,53,"DIRECT",C_CYAN);
  R2_UI_OPTIONAL_CALL(ht1_alias(alias,v->parent));
  R2_UI_BOOL_CALL(ht1_peer_label(fb,53,"VIA",C_CYAN));
  return ht1_label(fb,122,53,alias,C_CYAN);
 }
 const char *source=lora_selected?"LoRa TIME":m->ble_local_holdover?"HOLDOVER":"WAIT TIME";
 R2_UI_BOOL_CALL(ht1_peer_label(fb,37,source,C_AMBER));
 if(!v->root){
  char waiting[]="MIN HOP 0";
  waiting[8]=(char)('0'+m->ble_min_hop);
  return ht1_peer_label(fb,50,m->ble_min_hop?waiting:"NO PARENT",C_DIM);
 }
 R2_UI_BOOL_CALL(ht1_peer_label(fb,48,"LAST GM",C_DIM));
 R2_UI_OPTIONAL_CALL(ht1_alias(alias,v->root));
 return ht1_peer_label(fb,58,alias,C_DIM);
}

static bool ht1_proximity_footer(uint8_t *fb,const struct r2_ui_model *m,uint64_t now,bool live,bool lora_selected)
{
 const struct r2_ht1_proximity *v=&m->proximity;
 char text[12]="--";
 const bool p=ht1_portrait;
 if(!p)R2_UI_BOOL_CALL(fill(fb,3,67,154,1,C_BEZEL));
 if(!live&&lora_selected&&now<v->map_after_ms){
  unsigned seconds=(unsigned)((v->map_after_ms-now+999)/1000);
  R2_UI_BOOL_CALL(snprintf(text,sizeof text,"MAP IN %us",seconds));
  return ht1_label(fb,p?8:157-(int)strlen(text)*6,p?143:71,text,C_AMBER);
 }
 bool recent=live&&ht1_link_recent(m,now);
 if(!p){
 R2_UI_BOOL_CALL(fill(fb,3,68,154,12,C_PANEL));
 R2_UI_BOOL_CALL(fill(fb,93,70,1,8,C_BEZEL));
 }
 R2_UI_BOOL_CALL(ht1_label(fb,p?4:8,p?137:71,"RSSI",C_DIM));
 if(recent&&v->rssi_valid)R2_UI_BOOL_CALL(snprintf(text,sizeof text,"%d dBm",(int)v->rssi_dbm));
 R2_UI_BOOL_CALL(ht1_label(fb,p?76-(int)strlen(text)*6:37,p?137:71,text,C_WHITE));
 R2_UI_BOOL_CALL(ht1_label(fb,p?4:98,p?149:71,"LOSS",C_DIM));
 if(recent&&m->ble_reception_valid){
  unsigned loss=m->ble_delivery_per_mille<=1000?1000-m->ble_delivery_per_mille:0;
  if(loss%10)R2_UI_BOOL_CALL(snprintf(text,sizeof text,"%u.%u%%",loss/10,loss%10));
  else R2_UI_BOOL_CALL(snprintf(text,sizeof text,"%u%%",loss/10));
 }else memcpy(text,"--",3);
 return ht1_label(fb,(p?76:157)-(int)strlen(text)*6,p?149:71,text,C_WHITE);
}

static bool ht1_proximity(uint8_t *fb,const struct r2_ui_model *m,uint64_t now,bool live,bool lora_selected,unsigned battery)
{
 bool relaying=live&&m->proximity.relay_depth>0&&m->proximity.relay_depth<=4;
 const char *status=!m->profile_rc?"SERVING":m->profile_switching?"SWITCHING":live?(relaying?"RELAYING":"RX ONLY"):
                    m->ble_local_holdover?"HOLDOVER":m->proximity.root?"REACQUIRE":"SEARCHING";
 R2_UI_BOOL_CALL(fill(fb,0,0,HT1_WIDTH,HT1_HEIGHT,C_BG));
 if(ht1_portrait){
  char title[]="BLE / RC0";
  title[8]+=(char)m->proximity.relay_depth;
  R2_UI_BOOL_CALL(ht1_mast(fb,!m->profile_rc?"BLE / GM":relaying?title:"BLE / RX",status,
                            !m->profile_rc||relaying?C_GREEN:live?C_WHITE:C_AMBER,battery));
 }else{
 R2_UI_BOOL_CALL(ht1_mast(fb,"BLE PROXIMITY",status,!m->profile_rc||relaying?C_GREEN:live?C_WHITE:C_AMBER,battery));
 R2_UI_BOOL_CALL(fill(fb,93,17,1,49,C_BEZEL));
 }
 R2_UI_BOOL_CALL(ht1_proximity_plot(fb,m,now,live));
 R2_UI_BOOL_CALL(ht1_proximity_path(fb,m,live,lora_selected,relaying));
 return !m->profile_rc||ht1_proximity_footer(fb,m,now,live,lora_selected);
}
