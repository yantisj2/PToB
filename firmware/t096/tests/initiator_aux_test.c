/* Copyright (c)2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include <assert.h>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include "initiator_diag.h"
#define CONFIG_BT_CENTRAL 1
#define CONFIG_BT_CTLR_ADV_EXT 1
#define BT_HCI_LE_ADV_PROP_CONN 1
#define PDU_ADV_TYPE_AUX_CONNECT_RSP 8
#define PDU_AC_EXT_HEADER_SIZE_MIN 1
#define ADVA_SIZE 6
#define TARGETA_SIZE 6
#define ADVA_OFFSET 0
#define TGTA_OFFSET 6
#define BDADDR_SIZE 6
#define EVENT_IFS_US 150
#define EVENT_OVERHEAD_START_US 40
#define EVENT_TICKER_RES_MARGIN_US 16
#define SCAN_INT_UNIT_US 625
#define HAL_TICKER_TICKS_TO_US(x) (x)
#define PDU_AC_MAX_US(n,phy) ((n)*8+40)
#define HDR_LLL2ULL(p) (&(p)->ull)
#define ARG_UNUSED(x) ((void)(x))
#define unlikely(x) (x)
#define LL_ASSERT_DBG LL_ASSERT
#define LL_ASSERT_ERR LL_ASSERT
#define LL_ASSERT(x) assert(x)
#define LL_ASSERT_MSG(x, ...) assert(x)
#define IS_ENABLED(x) 0
#define ADV_CHAN_MAX 3
#define PHY_FLAGS_S8 0
#define SCAN_FP_FILTER 1
#define radio_rx_chain_delay_get(phy, flags) 0U
#define radio_rx_ready_delay_get(phy, flags) 0U
#define radio_tmr_start_latency_get() 0U
#define util_memeq(a,b,n) (!memcmp(a,b,n))
#define TICKER_INSTANCE_ID_CTLR 0
#define TICKER_USER_ID_LLL 0
#define TICKER_ID_SCAN_STOP 0
#define FILTER_IDX_NONE 255
#define lll_prof_latency_capture() ((void)0)
#define lll_prof_cputime_capture() ((void)0)
#define lll_prof_send() ((void)0)
#define radio_is_ready() false
#define radio_has_disabled() true
#define cpu_sleep() ((void)0)
#define radio_tmr_end_capture() ((void)0)
#define radio_tmr_start_get() 10
#define radio_tmr_tifs_set(x) ((void)(x))
#define radio_switch_complete_and_rx(x) ((void)(x))
#define radio_filter_disable() ((void)0)
#define ticker_stop(...) 0
#define radio_ar_has_match() 0
#define radio_ar_match_get() 0
#define radio_phy_flags_rx_get() 0
#define lll_isr_rx_status_reset() ((void)0)
#define lll_isr_status_reset() ((void)0)
struct pdu_adv_connect_ind {uint8_t init_addr[6],adv_addr[6],data[22];};
struct pdu_adv_ext_hdr {uint8_t adv_addr,tgt_addr,data[12];};
struct pdu_adv_com_ext_adv {uint8_t mode,ext_hdr_adv_data;};
struct pdu_adv {uint8_t type,len,tx_addr,rx_addr,chan_sel;struct {uint8_t adv_mode;struct pdu_adv_ext_hdr ext_hdr;} adv_ext_ind;struct pdu_adv_connect_ind connect_ind;};
struct node_rx_pdu;
struct node_rx_ftr {
 void *param,*lll_aux;
 struct node_rx_pdu *extra;
 uint32_t ticks_anchor,radio_end_us;
 bool aux_failed;
};
enum {NODE_RX_TYPE_CONNECTION=1,NODE_RX_TYPE_RELEASE,NODE_RX_TYPE_EXT_AUX_RELEASE};
struct node_rx_pdu {
 struct {unsigned type,handle; void *link;} hdr;
 struct node_rx_ftr rx_ftr;
 uint8_t pdu[sizeof(struct pdu_adv)];
};
struct lll_scan_aux {struct node_rx_pdu *node_conn_rx;};
struct lll_conn {struct {bool cancelled,initiated;} central;};
struct lll_prepare_param {unsigned unused;};
struct event_done_extra {unsigned unused;};
#define EVENT_DONE_EXTRA_TYPE_SCAN_AUX 1
#define EVENT_DONE_EXTRA_TYPE_SCAN 2
struct ull_hdr {uint32_t ticks_slot;};
struct lll_scan {
 struct lll_conn *conn;
 struct lll_scan_aux *lll_aux;
 struct ull_hdr ull;
 uint32_t ticks_window,interval,conn_win_offset_us;
 unsigned filter_policy;
 uint8_t init_addr_type,init_addr[6],adv_addr_type,adv_addr[6],chan;
 bool is_stop,is_aux_sched,duration_reload,duration_expire;
};
typedef void (*lll_prepare_cb_t)(void *);
static unsigned available,prepared,tx_set,tx_isr,trx_cnt;
static uint32_t end_us;
static bool target=true;
static bool done,crc;
static struct lll_scan *response_parent;
static struct node_rx_pdu nodes[4],*free_nodes[4],*pending[4];
static unsigned links[4],pending_count;
static unsigned transferred,released,flushed;
static bool owned[4];
static struct pdu_adv scratch;
static bool lll_scan_ext_tgta_check(struct lll_scan *l,bool a,bool b,struct pdu_adv *p,unsigned r,void *v,void *aout){return target;}
static void pool_reset(unsigned capacity)
{
 for(unsigned i=0;i<4;i++){
  nodes[i]=(struct node_rx_pdu){.hdr.link=&links[i]};
  free_nodes[i]=&nodes[i];
  owned[i]=false;
 }
 available=capacity;
 pending_count=0;
}
static struct node_rx_pdu *ull_pdu_rx_alloc_peek(unsigned count)
{
 return available>=count?free_nodes[0]:NULL;
}
static struct node_rx_pdu *ull_pdu_rx_alloc(void)
{
 assert(available);
 struct node_rx_pdu *node=free_nodes[0];
 --available;
 memmove(free_nodes,free_nodes+1,available*sizeof(*free_nodes));
 assert(!owned[node-nodes]);
 owned[node-nodes]=true;
 return node;
}
static void ull_rx_put(void *link,struct node_rx_pdu *node)
{
 assert(node>=nodes&&node<nodes+4&&link==&links[node-nodes]&&owned[node-nodes]);
 assert(pending_count<4);
 for(unsigned i=0;i<pending_count;i++)assert(pending[i]!=node);
 pending[pending_count++]=node;
}
static void ull_rx_put_sched(void *link,struct node_rx_pdu *node){ull_rx_put(link,node);}
static void recycle(struct node_rx_pdu *node)
{
 assert(available<4&&owned[node-nodes]&&node->hdr.link==&links[node-nodes]);
 owned[node-nodes]=false;
 free_nodes[available++]=node;
}
static void drain(void)
{
 for(unsigned i=0;i<pending_count;i++){
  struct node_rx_pdu *node=pending[i];
  if(node->hdr.type==NODE_RX_TYPE_CONNECTION){
   recycle(node->rx_ftr.extra);
   transferred+=2;
  }else if(node->hdr.type==NODE_RX_TYPE_RELEASE){
   ++released;
  }else{
   assert(node->hdr.type==NODE_RX_TYPE_EXT_AUX_RELEASE);
   ++flushed;
  }
  recycle(node);
 }
 pending_count=0;
 assert(available==4);
}
static uint32_t radio_tmr_end_get(void){return end_us;}
static struct pdu_adv *radio_pkt_scratch_get(void){return &scratch;}
static void radio_pkt_tx_set(void *p){assert(p==&scratch);++tx_set;}
static void lll_scan_prepare_connect_req(struct lll_scan *l,struct pdu_adv *p,uint8_t phy,uint32_t rx_end,uint32_t offset,uint8_t type,uint8_t *address,uint8_t own_type,uint8_t *own,uint32_t *space){
 assert(phy==1&&address&&own);++prepared;*space=1000;
}
static bool parent_is_scan=true;
static void *ull_scan_aux_lll_parent_get(void *a,void *b){if(b)*(uint8_t *)b=parent_is_scan;return response_parent;}
static struct lll_scan *ull_scan_lll_is_valid_get(void *candidate){return candidate==response_parent?candidate:NULL;}
static bool radio_is_done(void){return done;}
static bool radio_crc_is_valid(void){return crc;}
static void isr_rx_connect_rsp(void *p);
static void isr_tx_connect_req(void *p);
static void (*radio_handler)(void *);
static void *radio_owner;
static void radio_isr_set(void(*handler)(void*),void *p){assert(handler&&p);radio_handler=handler;radio_owner=p;}
static void complete_radio(void)
{
 void (*handler)(void *)=radio_handler;
 void *owner=radio_owner;
 assert(handler&&owner);
 radio_handler=NULL;
 radio_owner=NULL;
 handler(owner);
}
static void isr_tx(void *aux,void(*handler)(void*),void *param){assert(aux&&handler==isr_rx_connect_rsp&&param==aux);radio_isr_set(handler,param);++tx_isr;}
static bool lll_scan_adva_check(struct lll_scan *l,uint8_t type,const uint8_t *a,uint8_t rl){return type==l->adv_addr_type&&!memcmp(a,l->adv_addr,6);}
static unsigned disabled,completed;
static void isr_done(void *p);
static void lll_scan_isr_resume(void *p){assert(p);}
struct lll_sync {struct lll_scan_aux *lll_aux;};
static void radio_disable(void){++disabled;}
static int lll_hfclock_off(void){return 0;}
static struct event_done_extra *ull_done_extra_type_set(unsigned type){static struct event_done_extra e;assert(type==1||type==2);return &e;}
static void lll_done(void *p){++completed;}
static void lll_isr_cleanup(void *p){lll_done(p);}
static bool lll_is_done(void *p,bool *is_resume){assert(p);*is_resume=false;return false;}
typedef int memq_link_t;
struct mayfly {unsigned req,ack;memq_link_t *link;void *param;void(*fp)(void*);};
static void lll_disable(void *param){assert(param);}
static int mayfly_enqueue(unsigned a,unsigned b,unsigned c,struct mayfly *m){assert(m->param&&m->fp);return 0;}
#include "aux_under_test.h"
static unsigned count(unsigned c){struct r2_init_diag s;r2_init_diag_snapshot(&s);return s.count[c];}
static int admission(struct lll_scan *l,struct lll_scan_aux *a,struct pdu_adv *p){return isr_rx_pdu(l,a,free_nodes[0],p,1,0,0,0,0,0,255,0);}
int main(void){
 struct lll_conn conn={0};struct lll_scan_aux aux={0};
 struct lll_scan l={.conn=&conn,.ull={.ticks_slot=10000},.ticks_window=10000,.interval=80,.adv_addr_type=1,.adv_addr={1,2,3,4,5,0xc6}};
 struct pdu_adv p={.adv_ext_ind={.adv_mode=1}};
 pool_reset(4);
 response_parent=&l;
 target=false;assert(admission(&l,&aux,&p)==-EINVAL&&!count(R2_INIT_MATCH));target=true;
 conn.central.cancelled=true;assert(admission(&l,&aux,&p)==-EINVAL);conn.central.cancelled=false;
 p.adv_ext_ind.adv_mode=0;assert(admission(&l,&aux,&p)==-EINVAL);p.adv_ext_ind.adv_mode=1;
 assert(admission(&l,NULL,&p)==-ECHILD&&count(R2_INIT_MATCH)==1&&count(R2_INIT_AUX_NO_CONTEXT)==1);
 pool_reset(3);assert(admission(&l,&aux,&p)==-ENOBUFS&&count(R2_INIT_BUFFER)==1);
 struct r2_init_diag s;r2_init_diag_snapshot(&s);assert(s.rx_needed==4&&s.rx_free==3);
 pool_reset(4);end_us=10000;assert(admission(&l,&aux,&p)==-ETIME&&count(R2_INIT_WINDOW)==1&&!prepared);
 end_us=1000;
 // Execute actual production AUX response validation, including both address
 // directions and canonical mode/length. Wrong RF responses never succeed.
 struct pdu_adv sent={.tx_addr=1,.connect_ind={.init_addr={6,5,4,3,2,0xc1}}};
 struct pdu_adv response={.type=PDU_ADV_TYPE_AUX_CONNECT_RSP,.rx_addr=1,.tx_addr=1,
  .len=offsetof(struct pdu_adv_com_ext_adv,ext_hdr_adv_data)+offsetof(struct pdu_adv_ext_hdr,data)+ADVA_SIZE+TARGETA_SIZE,
  .adv_ext_ind={.ext_hdr={.adv_addr=1,.tgt_addr=1}}};
 memcpy(response.adv_ext_ind.ext_hdr.data,l.adv_addr,6);memcpy(response.adv_ext_ind.ext_hdr.data+6,sent.connect_ind.init_addr,6);
 assert(isr_rx_connect_rsp_check(&l,&sent,&response,255));
 struct pdu_adv good=response;
 for(unsigned i=0;i<8;i++){
  response=good;
  if(i==0)response.type=0;if(i==1)--response.len;if(i==2)response.adv_ext_ind.adv_mode=1;
  if(i==3)response.adv_ext_ind.ext_hdr.adv_addr=0;if(i==4)response.adv_ext_ind.ext_hdr.tgt_addr=0;
  if(i==5)response.tx_addr=0;if(i==6)response.adv_ext_ind.ext_hdr.data[0]^=1;
  if(i==7)response.adv_ext_ind.ext_hdr.data[6]^=1;
  assert(!isr_rx_connect_rsp_check(&l,&sent,&response,255));
 }
 // Both scheduler paths reach the full response handling with an owned pair.
 for(unsigned i=0;i<4;i++){
  l.lll_aux=i%2?&aux:NULL;
  assert(!admission(&l,l.lll_aux?NULL:&aux,&p));
  assert(available==2&&aux.node_conn_rx&&aux.node_conn_rx->rx_ftr.extra!=aux.node_conn_rx);
  assert(conn.central.initiated&&l.is_stop&&radio_handler==isr_tx_connect_req);
  complete_radio();
  done=i!=0;crc=i!=1;response=good;if(i==2)response.rx_addr=0;
  /* The production request is held in scratch until the response ISR. */
  scratch=sent;
  memcpy(free_nodes[0]->pdu,&response,sizeof response);
  complete_radio();
  assert(!aux.node_conn_rx);
  assert(conn.central.initiated==(i==3)&&l.is_stop==(i==3));
  complete_radio();
  drain();
 }

 assert(prepared==4&&tx_set==4&&tx_isr==4&&transferred==2&&released==6&&flushed==0);
 for(unsigned i=R2_INIT_AUX_RSP_OK;i<R2_INIT_COUNTERS;i++)assert(count(i)==1);
 // The actual abort callback observes active initiating scans only, while
 // preserving both native cancellation cleanup branches and null safety.
 unsigned aborted=count(R2_INIT_ABORT);
 struct lll_prepare_param prep={0};
 lll_prepare_cb_t resume=NULL;
 conn.central.initiated=false;
 l.is_stop=false;

 l.lll_aux=NULL;
 assert(is_abort_cb(&l,&aux,&resume)==0);
 assert(is_abort_cb(NULL,&aux,&resume)==-ECANCELED);
 for(unsigned i=0;i<64;i++){
  bool primary_schedule=i%2!=0;
  bool cancelled=i%4!=0||primary_schedule;
  l.lll_aux=primary_schedule?&aux:NULL;
  l.is_aux_sched=primary_schedule;
  conn.central.cancelled=false;
  assert(!admission(&l,primary_schedule?NULL:&aux,&p));
  struct node_rx_pdu *reserved=aux.node_conn_rx;
  if(i%3==0)complete_radio();
  if(primary_schedule)primary_abort_cb(&prep,&l);
  else abort_cb(&prep,&aux);
  assert(aux.node_conn_rx==reserved&&pending_count==0);
  conn.central.cancelled=cancelled;
  if(primary_schedule)primary_abort_cb(NULL,&l);
  else abort_cb(NULL,&aux);
  assert(!aux.node_conn_rx && pending_count==2);
  complete_radio();
  assert(!aux.node_conn_rx);
  assert(conn.central.initiated==cancelled&&l.is_stop==cancelled);
  drain();
 }
 assert(released==134&&transferred==2&&flushed==32&&count(R2_INIT_ABORT)>aborted);
 assert(r2_init_diag_aux_edges()==(UINT64_C(64)<<32 | UINT64_C(4)<<16 | 68));
 for(unsigned i=0;i<=UINT16_MAX;i++)r2_init_diag_aux_edge(R2_INIT_AUX_BELOW_MATCH);
 assert((r2_init_diag_aux_edges()>>48)==UINT16_MAX);
 puts("PASS pinned production AUX reservation, response, active abort, queued abort and 64 exact-once pool reuse cycles; no RF");
}
