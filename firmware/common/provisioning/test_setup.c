/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
 * Host-only boundary for the production setup owner. No serial or hardware access. */
#include "runtime.h"
#include <tinycrypt/sha256.h>
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <setjmp.h>

#define R2_REPLY_MS 2000
#define R2_VERSION "test"
#define R2_SOURCE_SHA "test-source"
#define R2_UI_FRAME_BYTES 12800
#ifdef R2_HT1
#define R2_UI_WIDTH 160
#define R2_UI_HEIGHT 80
#else
#define R2_UI_WIDTH 80
#define R2_UI_HEIGHT 160
#endif
struct r2_identity {char silicon[17];uint64_t boot;};
struct r2_command {uint64_t arrival;char text[192];};
struct device {int unused;};
struct flash_pages_info {long start_offset;size_t size;};
#define DEVICE_DT_GET(...) NULL
static uint8_t fb[R2_UI_FRAME_BYTES],memory[0x100000];
static unsigned link=1,writes,erases,mode;
static int64_t now;
static bool prompting;
static jmp_buf reset;
static struct r2_identity id={"0123456789abcdef",42};
static uint16_t sys_get_le16(const uint8_t *p){return p[0]|p[1]<<8;}
static uint32_t sys_get_le32(const uint8_t *p){return sys_get_le16(p)|(uint32_t)sys_get_le16(p+2)<<16;}
static uint64_t sys_get_le64(const uint8_t *p){return sys_get_le32(p)|(uint64_t)sys_get_le32(p+4)<<32;}
static size_t hex2bin(const char *src,size_t n,uint8_t *dst,size_t capacity)
{
 assert(n%2==0 && n/2<=capacity);
 const char *digits="0123456789abcdef";
 for(size_t i=0;i<n;i+=2){
  const char *a=strchr(digits,src[i]),*b=strchr(digits,src[i+1]);
  if(!a||!b)return 0;
  dst[i/2]=(uint8_t)((a-digits)*16+b-digits);
 }
 return n/2;
}
static int64_t k_uptime_get(void){return now;}
static void k_msleep(unsigned ms){now+=ms;}
static uint8_t *r2_setup_buffer(void){return fb;}
static void r2_setup_console_start(void){}
static void r2_watchdog_main_beat(void){}
static uint32_t r2_setup_link(void){return link;}
static int r2_display_init(void){return 0;}
static int r2_display_region(const uint8_t *pixels,unsigned x,unsigned y,unsigned w,unsigned h,
                             uint64_t end,void *checkpoint,void *ctx)
{
 assert(y+h<=R2_UI_HEIGHT && w==R2_UI_WIDTH);
 return 0;
}
static int r2_setup_screen(const char *action,const char *silicon,const char *hint)
{
 assert(!strcmp(silicon,id.silicon));
 prompting=!strcmp(hint,"USB WRITE");
 if(mode==2 && prompting)++link;
 if(mode==1 && prompting)now+=60001;
 return mode==6 && prompting;
}
#define SYS_REBOOT_WARM 0
static void sys_reboot(int how){puts("warm");}
static int r2_bootloader_request(void){puts("dfu");return 0;}
bool nrf_flash_sync_is_required(void){return mode==3;}
static bool device_is_ready(const struct device *dev){return true;}
static int flash_get_write_block_size(const struct device *dev){return 4;}
static int flash_get_page_info_by_offs(const struct device *dev,unsigned addr,struct flash_pages_info *i)
{
 bool allowed=addr==0xdf000||addr==0xe0000;
#if !defined(R2_HT1) || defined(R2_USB_MINIMAP)
 allowed|=addr==0xd5000||addr==0xd6000;
#endif
 assert(allowed);
 i->start_offset=addr;
 i->size=mode==4?2048:4096;
 return 0;
}
static int flash_write(const struct device *dev,unsigned addr,const uint8_t *buf,unsigned n)
{
 assert(prompting && n<=128 && !((addr|n)&3));
 assert((addr%4096)+n<=4096);
 ++writes;
 for(unsigned i=0;i<n;i++){
  assert(memory[addr+i]==255);
  memory[addr+i]=buf[i];
 }
 if(mode==5)++link;
 if(mode==8)memory[addr]^=1;
 return 0;
}
static int flash_erase(const struct device *dev,unsigned addr,unsigned n)
{
 assert(prompting && !(addr%4096) && n==4096);
 ++erases;
 if(mode==7)return -1;
 memset(memory+addr,255,n);
 return 0;
}
static bool r2_setup_get(struct r2_command *cmd)
{
 if(prompting)return false;
 if(!fgets(cmd->text,sizeof cmd->text,stdin))exit(0);
 cmd->text[strcspn(cmd->text,"\n")]=0;
 if(cmd->text[0]=='!'){
  if(!strcmp(cmd->text,"!boot")){
   ++id.boot;
   ++link;
   mode=0;
   memset(fb,0,sizeof fb);
   longjmp(reset,1);
  }
  if(!strcmp(cmd->text,"!expire"))now+=60001;
  if(!strcmp(cmd->text,"!disconnect"))++link;
  if(!strncmp(cmd->text,"!mode ",6))mode=atoi(cmd->text+6);
  if(!strcmp(cmd->text,"!stats")){
   unsigned dirty=0;
   for(unsigned i=sizeof fb-PS_PAGE;i<sizeof fb;i++)dirty|=fb[i];
   printf("%u %u %u\n",writes,erases,dirty);
  }
  return false;
 }
 cmd->arrival=now;
 return true;
}
static int r2_console_reply(const char *data,size_t n,uint64_t deadline)
{
 assert(n==strlen(data) && data[n-1]=='\n' && deadline>(uint64_t)now);
 fwrite(data,1,n,stdout);
 return 0;
}
#include "setup_under_test.h"

int main(void)
{
 setvbuf(stdout,NULL,_IONBF,0);
 memset(memory,255,sizeof memory);
 struct ps_store store={.target=BOARD_ID,.device=UINT64_C(0x0123456789abcdef),
  .enrollment={.page={memory+0xdf000,memory+0xe0000}},
  .map={.page={memory+0xd5000,memory+0xd6000}}};
 if(setjmp(reset)){
  struct ps_runtime rt;
  uint8_t key[32];
  uint64_t group;
  uint32_t epoch;
  int state=ps_boot(&store,&rt,(struct ps_keys){key,&group,&epoch});
  printf("%d %u %u %d\n",state,rt.role,rt.count,rt.battery);
 }
 r2_setup(&id,&store,PS_EMPTY);
}
