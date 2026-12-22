/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
 * Pre-service, wired setup only. No path from the running mesh or diagnostic parser. */
#include "app.h"
#include "mesh_boot.h"
#include "ui.h"
#include "watchdog.h"
#include "build_identity.h"
#include <zephyr/drivers/flash.h>
#include <zephyr/sys/byteorder.h>
#include <zephyr/sys/util.h>
#include <zephyr/sys/reboot.h>
#include <tinycrypt/sha256.h>
#include <stdio.h>
#include <string.h>

#ifdef R2_HT1
#define BOARD_NAME "ht1"
#define BOARD_ID PS_HT1
#else
#define BOARD_NAME "t096"
#define BOARD_ID PS_T096
#endif
#ifdef R2_USB_MINIMAP
#define SETUP_MAP "MINIMAP"
#define SETUP_MAP_ALLOWED true
#define SETUP_CHART_FIELD "\"chart_format\":1,"
#else
#define SETUP_MAP "NAME MAP"
#define SETUP_MAP_ALLOWED (BOARD_ID==PS_T096)
#define SETUP_CHART_FIELD ""
#endif
static const struct device *const nv=DEVICE_DT_GET(DT_CHOSEN(zephyr_flash_controller));
extern bool nrf_flash_sync_is_required(void);

struct session {
 const struct ps_store *store;
 uint8_t *page;
 uint64_t end;
 uint32_t link;
 unsigned next,used;
 enum ps_kind kind;
 char action;
 uint8_t digest[32];
};

static void clear(void *p,size_t n)
{
 volatile uint8_t *v=p;
 while(n--)*v++=0;
}
static void cancel(struct session *s)
{
 clear(s->page,PS_PAGE);
 clear(s->digest,sizeof s->digest);
 s->action=0;
 s->used=0;
}
static bool live(const struct session *s)
{
 return s->link && s->link==r2_setup_link() && (uint64_t)k_uptime_get()<s->end;
}
static bool address(struct session *s,enum ps_kind k,unsigned bank,uint32_t *offset)
{
 struct flash_pages_info info;
 return live(s) && k==s->kind && (k==PS_ENROLL || (SETUP_MAP_ALLOWED && k==PS_MAP)) &&
        ps_offset(BOARD_ID,k,bank,offset) &&
        *offset==(k==PS_ENROLL?0xdf000u:0xd5000u)+bank*PS_PAGE &&
        !nrf_flash_sync_is_required() && device_is_ready(nv) &&
        flash_get_write_block_size(nv)==4 &&
        !flash_get_page_info_by_offs(nv,*offset,&info) &&
        info.start_offset==(off_t)*offset && info.size==PS_PAGE;
}
static bool geometry(struct session *s)
{
 uint32_t base;
 return address(s,s->kind,0,&base) && address(s,s->kind,1,&base);
}
static bool program(void *ctx,enum ps_kind k,unsigned bank,unsigned off,const uint8_t *buf,unsigned n)
{
 struct session *s=ctx;
 uint32_t base;
 return n && n<=128 && !((off|n)&3) && off<=PS_PAGE-n &&
        address(s,k,bank,&base) && !flash_write(nv,base+off,buf,n) && live(s);
}
static bool erase(void *ctx,enum ps_kind k,unsigned bank)
{
 struct session *s=ctx;
 uint32_t base;
 return address(s,k,bank,&base) && !flash_erase(nv,base,PS_PAGE) && live(s);
}
static bool source(void *ctx,unsigned off,uint8_t *buf,unsigned n)
{
 struct session *s=ctx;
 if(off>s->used || n>s->used-off)return false;
 memcpy(buf,s->page+off,n);
 return true;
}

static const char *commit(struct session *s,const char *id)
{
 const bool cleanup=s->action=='C'||s->action=='D';
 struct ps_view v=ps_scan(s->store,s->kind);
 if(!cleanup){
  unsigned length=s->kind==PS_ENROLL && BOARD_ID==PS_T096 ? 128 : PS_COMMIT;
  struct tc_sha256_state_struct sha;
  uint8_t sum[32];
  bool valid=s->used==length && tc_sha256_init(&sha) &&
    tc_sha256_update(&sha,s->page,length) && tc_sha256_final(sum,&sha) &&
    !memcmp(sum,s->digest,sizeof sum) && ps_candidate(s->store,s->kind,s->page) &&
    (s->kind!=PS_ENROLL || s->page[40]==(s->action=='R'?2:1));
  clear(&sha,sizeof sha);
  clear(sum,sizeof sum);
  if(!valid)return "INVALID";
 }
 const char *action=cleanup?(s->kind==PS_MAP?"CLEAN MAP":"CLEAN KEY"):
                    s->action=='R'?"RESET KEY":s->kind==PS_MAP?SETUP_MAP:"SET GROUP";
 if(!geometry(s))return "LAYOUT";
 if(r2_setup_screen(action,id,"USB WRITE") || !live(s))return "CANCEL";
 struct ps_io io={s,source,program,erase};
 bool ok=cleanup?ps_reconcile(s->store,s->kind,v,&io):
                 ps_replace(s->store,s->kind,v.generation,&io);
 if(!ok)s->store=NULL; /* Ambiguous result: require a fresh boot. */
 return ok?"SAVED":"UNCERTAIN";
}

/* P4 + hex(LE device, boot, sequence, opcode, size, body, CRC32) + LF.
 * Sequence is global to this boot. A stale or duplicated frame cannot commit. */
static const char *request(struct session *s,const struct r2_identity *id,
                           struct r2_command *cmd,uint32_t link)
{
 char *line=cmd->text;
 size_t n=strlen(line);
 uint8_t *p=(uint8_t *)line;
 if(n<50 || n>178 || n%2 || line[0]!='P'||line[1]!='4' ||
    hex2bin(line+2,n-2,p,88)!=(n-2)/2)return "FRAME";
 unsigned len=p[19];
 if(n!=50+2*len || ps_checksum(p,20+len)!=sys_get_le32(p+20+len))return "CRC";
 if(!s->store || !link || !id->boot || !s->store->device ||
    sys_get_le64(p)!=s->store->device || sys_get_le64(p+8)!=id->boot ||
    s->next>UINT16_MAX || sys_get_le16(p+16)!=s->next)return "BIND";
 ++s->next;
 char op=p[18];
 p+=20;
 if(op=='A' && !len)return "ABORT";
 if(!s->action){
  if((op=='B'||op=='U') && !len)return op=='B'?"REBOOT":"DFU";
  bool cleanup=op=='C'||op=='D';
  if((!cleanup && op!='E' && op!='R' && op!='M') || len!=(cleanup?8:40))return "BEGIN";
  s->kind=op=='M'||op=='D'?PS_MAP:PS_ENROLL;
  struct ps_view v=ps_scan(s->store,s->kind);
  if(v.state==PS_QUARANTINE || cleanup!=(v.state==PS_CLEANUP) ||
     sys_get_le64(p)!=v.generation)return "STATE";
  s->link=link;
  s->end=cmd->arrival+60000;
  s->action=op;
  memset(s->page,255,PS_PAGE);
  if(!cleanup)memcpy(s->digest,p+8,32);
  return "OK";
 }
 if(!live(s))return "EXPIRED";
 if(op=='W' && len && s->used+len<=PS_COMMIT && s->action!='C' && s->action!='D'){
  memcpy(s->page+s->used,p,len);
  s->used+=len;
  return "OK";
 }
 /* Explicit wired confirmation echoes the staged action. Legacy empty
  * commits cannot silently change from button-confirmed to unattended. */
 if(op=='K' && len==1 && *p==s->action)return commit(s,id->silicon);
 return "ORDER";
}

void r2_setup(const struct r2_identity *id,const struct ps_store *store,enum ps_state state)
{
 uint8_t *fb=r2_setup_buffer();
 struct session s={.store=store,.page=fb+R2_UI_FRAME_BYTES-PS_PAGE,.next=1};
 bool screen=store && store->device && !r2_display_init();
 /* Blank the entire display before staging starts. Later updates are top-only. */
 uint64_t end=k_uptime_get()+300;
 for(unsigned y=48;screen&&y<R2_UI_HEIGHT;y+=16)
  screen=!r2_display_region(fb,0,y,R2_UI_WIDTH,16,end,NULL,NULL);
 if(screen)screen=!r2_setup_screen("USB SETUP",id->silicon,"READY");
 if(!screen)s.store=NULL;
 r2_setup_console_start();
 for(;;){
  r2_watchdog_main_beat();
  if(s.action&&!live(&s))cancel(&s);
  struct r2_command cmd;
  uint32_t link=r2_setup_link();
  if(r2_setup_get(&cmd)){
   char reply[384];
   int n;
   bool boot=false,dfu=false;
   if(!strcmp(cmd.text,"identify")){
    struct ps_view e={.state=state},m={0};
    if(store && store->device){e=ps_scan(store,PS_ENROLL);m=ps_scan(store,PS_MAP);}
    n=snprintf(reply,sizeof reply,
     "{\"target\":\"" BOARD_NAME "\",\"version\":\"%s\",\"source\":\"%s\",\"silicon\":\"%s\",\"boot\":\"%016llx\",\"setup\":true," SETUP_CHART_FIELD "\"p4\":%u,\"next\":%u,\"storage\":%u,\"generation\":%llu,\"map_state\":%u,\"map_generation\":%llu}\n",
     R2_VERSION,R2_SOURCE_SHA,id->silicon,(unsigned long long)id->boot,s.store!=NULL,s.next,
     (unsigned)e.state,(unsigned long long)e.generation,(unsigned)m.state,(unsigned long long)m.generation);
   }else if(!strncmp(cmd.text,"P4",2)){
    const char *result=request(&s,id,&cmd,link);
    boot=!strcmp(result,"REBOOT");
    dfu=!strcmp(result,"DFU");
    if(strcmp(result,"OK")){
     cancel(&s);
     if(screen && r2_setup_screen("USB SETUP",id->silicon,result))s.store=NULL;
    }
    n=snprintf(reply,sizeof reply,"P4 %u %s\n",s.next,result);
   }else n=0;
   clear(&cmd,sizeof cmd);
   if(link && link==r2_setup_link() && n>0 && (size_t)n<sizeof reply)
    if(!r2_console_reply(reply,n,k_uptime_get()+R2_REPLY_MS) && (boot||dfu)){
     /* No services or watchdog have started on this path. */
     k_msleep(150);
     if(boot)sys_reboot(SYS_REBOOT_WARM);
     else (void)r2_bootloader_request();
    }
  }
  k_msleep(5);
 }
}
