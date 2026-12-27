/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
 * Full production owner body, fake peripheral boundary. Physical RF/timing
 * and the pinned driver itself remain separate native/hardware checks. */
#include "lora_hw.h"
#include "lora_watchdog.h"
union r2_diag_scratch r2_diag_scratch;
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define BUILD_ASSERT(x) _Static_assert(x,#x)
#define IS_ENABLED(x) (x)
#define CONFIG_SOC_NRF52840 1
#define CONFIG_PM_DEVICE_RUNTIME 0
#define DT_NODE_HAS_STATUS(n,s) 0
#define DT_NODELABEL(x) x
#define DEVICE_DT_GET(x) (&device)
#define GPIO_DT_SPEC_GET(n,p) {&device,n,0}
#define NRF_GPIO_PIN_MAP(p,n) ((p)*32+(n))
#define NRFX_TIMER_INSTANCE(x) {x}
#define NRFX_GPIOTE_INSTANCE(x) {x}
#define NRFX_TIMER_DEFAULT_CONFIG(hz) {hz,0,0}
#define NRFX_SUCCESS 0
#define NRF_TIMER_BIT_WIDTH_32 32
#define NRF_GPIO_PIN_S0S1 0
#define NRF_GPIO_PIN_INPUT_DISCONNECT 0
#ifdef R2_HT1
#define NRF_GPIO_PIN_INPUT_CONNECT 1
#define NRF_TIMER_TASK_STOP 1
#endif
#define NRF_GPIO_PIN_NOPULL 0
#define NRF_GPIOTE_POLARITY_TOGGLE 0
#define NRF_GPIOTE_INITIAL_VALUE_LOW 0
#define NRF_TIMER_CC_CHANNEL0 0
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
#define NRF_TIMER_CC_CHANNEL1 1
#define NRF_TIMER_TASK_CAPTURE1 17
#endif
#define NRF_TIMER_SHORT_COMPARE0_STOP_MASK 1
#define NRF_TIMER_EVENT_COMPARE0 0
#define EVENT_TIMER_ID 0
#define GPIO_INPUT 0
#define GPIO_OUTPUT_INACTIVE 2
#define GPIO_INT_EDGE_TO_ACTIVE 1
#define GPIO_INT_EDGE_FALLING 2
#define GPIO_INT_DISABLE 0
#define BIT(x) (1u<<(x))
#define SPI_WORD_SET(x) (x)
#define SPI_TRANSFER_MSB 0
#define IRQ_CONNECT(a,b,c,d,e)
#define K_MSEC(x) (x)
#define K_SEM_DEFINE(n,a,b) struct sem n={a}
#ifdef R2_HT1
enum {lora_reset=2,lora_busy=29,lora_dio1=31,lora_cs=43};
static bool reset_pad_high,reset_task_enabled,ht1_timer_running;
static unsigned ht1_capture;
#else
enum {lora_reset=16,lora_ctx=41,lora_fem_power=30,lora_busy=19,lora_dio1=21,lora_cs=5};
#endif
struct device{int unused;};static struct device device;
struct gpio_dt_spec{const struct device *port;unsigned pin,dt_flags;};
struct gpio_callback{void (*handler)(const struct device *,struct gpio_callback *,uint32_t);};
struct spi_buf{void *buf;size_t len;};
struct spi_buf_set{struct spi_buf *buffers;size_t count;};
struct spi_config{unsigned frequency,operation,slave;struct{struct gpio_dt_spec gpio;unsigned delay;}cs;};
struct sem{int count;};typedef int atomic_t;typedef int atomic_val_t;
typedef int nrf_ppi_channel_t;typedef int nrf_timer_event_t;
typedef struct{int instance;}nrfx_timer_t,nrfx_gpiote_t;
typedef struct{unsigned frequency,bit_width,interrupt_priority;}nrfx_timer_config_t;
typedef struct{unsigned drive,input_connect,pull;}nrfx_gpiote_output_config_t;
typedef struct{unsigned task_ch,polarity,init_val;}nrfx_gpiote_task_config_t;
#include "precision.h"
static uint64_t mock_us=1000000,physical_tick=15999999;
static uint64_t mock_capture_epoch=7;static bool change_epoch_at_callback;
static unsigned stop_on_capture,epoch_on_capture;static bool fault_on_capture,epoch_with_stop,restart_on_capture;
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
static bool stop_after_token,phase_after_token,stop_at_finish_reject;
#endif
static unsigned stale_boundary;static bool stale_failure_ready,stop_before_terminal,stop_after_arm,fault_after_arm;
static int pins[64],irq_flags,packet_length=80,busy_high,suppress_dma,alloc_fail,stop_at_attach,stop_at_spi;
#ifdef R2_LORA_FIXED500_RX_REFINEMENT
static bool done_before_header_clear;
#endif
static uint8_t packet_rssi=162,packet_snr=246,irq_status_byte=0x22;static int irq_transport_error;
static unsigned submissions,attach_count,detach_count;static bool route,watchdog_at_attach,missing_start,capture_seen;
static int attach_error,arm_error;static bool busy_before_start_arm;
static int init_failure;static bool busy_trigger,done_enabled,cutoff_enabled;
static uint32_t delay_after_settx_us,delay_before_settx_callback_us,delay_nss_us;
#ifdef R2_LORA_FIXED500_EXPERIMENT
static uint32_t delay_before_settx_dma_us;
static uint32_t settx_thread_preemption_us;
static bool submission_locked;
static void k_sched_lock(void){assert(!submission_locked);submission_locked=true;}
static void k_sched_unlock(void){assert(submission_locked);submission_locked=false;}
#endif
static bool done_after_delay;
static unsigned set_tx_commits,callback_op,programmed_length;static uint64_t actual_commit_us;
static unsigned cutoff_arms;
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
static uint8_t configured_frequency[4],configured_modulation[4];static unsigned configured_irq;
#ifdef R2_LORA_FIXED500_EXPERIMENT
static unsigned frequency_commands,modulation_commands;
#endif
#endif
static bool reject_settx,stop_before_settx_callback,stop_in_commit;
static bool fail_cs_assert,fail_cs_release,fail_cs_config;
static bool gain_bad_readback,gain_write_error;
static bool stuck_cs_release;
static bool expire_at_fem,delay_before_fem,spi_eagain_payload,invalid_capture,stuck_dio,abort_in_settx,done_in_settx,withhold_settx,abort_at_commit,expire_after_commit,busy_on_settx,busy_at_fem,ready_at_busy_deadline,cutoff_at_busy_deadline,error_at_busy_deadline;static uint64_t busy_since;static int settx_error;static unsigned irq_depth;static unsigned set_tx_commands,last_budget;
static void preempt_cutoff(void);
static void preempt_submission(void);
static void preempt_before_lock(void);
static void cutoff_irq(nrf_timer_event_t,void *);
static uint8_t regs[0x1000],payload[R2_LORA_HW_BYTES];
static int atomic_get(atomic_t *a){return *a;}
static void atomic_set(atomic_t *a,int v){*a=v;}
static void atomic_clear(atomic_t *a){*a=0;}
static void atomic_inc(atomic_t *a){++*a;}
static bool atomic_cas(atomic_t *a,int old,int n){if(*a!=old)return false;*a=n;return true;}
static unsigned irq_lock(void){if(!irq_depth)preempt_before_lock();unsigned prior=irq_depth++;return prior;}static void irq_unlock(unsigned k){irq_depth=k;if(!irq_depth)preempt_cutoff();}
static int64_t k_uptime_get(void){return (int64_t)(mock_us/1000);}
static uint32_t k_uptime_get_32(void){return (uint32_t)(mock_us/1000);}
static int64_t k_uptime_ticks(void){return (int64_t)mock_us;}
static uint64_t k_ticks_to_us_floor64(int64_t ticks){return (uint64_t)ticks;}
static void k_sleep(int ms){mock_us+=(uint64_t)ms*1000;}
static void k_sem_reset(struct sem *s){s->count=0;}
static void k_sem_give(struct sem *s){s->count=1;}
static int k_sem_take(struct sem *s,int ms){if(s->count){s->count=0;return 0;}mock_us+=(uint64_t)ms*1000;return -EAGAIN;}
static int gpio_pin_set_dt(const struct gpio_dt_spec *p,int active){
 if(p->pin==lora_cs&&!active&&stuck_cs_release&&callback_op==0x83)return -EIO;
 if(p->pin==lora_cs&&((active&&fail_cs_assert)||(!active&&fail_cs_release&&callback_op==0x83))){
  fail_cs_assert=fail_cs_release=false;return -EIO;
 }
 if(p->pin==lora_cs&&!active&&!pins[lora_cs]&&callback_op==0x83&&
#ifdef R2_HT1
    reset_pad_high
#else
    pins[lora_reset]
#endif
    ){
  mock_us+=delay_nss_us;delay_nss_us=0;actual_commit_us=mock_us;++set_tx_commits;
 }
#ifdef R2_HT1
 if(p->pin==lora_reset){
  assert(!reset_task_enabled);
  reset_pad_high=!active;
 }
#endif
 pins[p->pin]=p->pin==lora_reset||p->pin==lora_cs?!active:active;return 0;
}
static int gpio_pin_get_dt(const struct gpio_dt_spec *p){return p->pin==lora_busy?busy_high:p->pin==lora_cs?!pins[lora_cs]:pins[p->pin];}
static int gpio_pin_configure_dt(const struct gpio_dt_spec *p,int flags){if(p->pin==lora_cs){assert(flags==GPIO_OUTPUT_INACTIVE);if(fail_cs_config)return -EIO;pins[lora_cs]=1;}return 0;}
static int gpio_pin_interrupt_configure_dt(const struct gpio_dt_spec *p,int flags){if(p->pin==lora_dio1&&flags==GPIO_INT_EDGE_TO_ACTIVE&&(stop_after_arm||fault_after_arm)){bool fault=fault_after_arm;stop_after_arm=fault_after_arm=false;if(fault)r2_lora_hw_watchdog_trip(-EIO);else r2_lora_hw_stop_begin(mock_us+200000);}if(p->pin==lora_busy&&flags==GPIO_INT_EDGE_FALLING&&init_failure==1)return -EIO;return 0;}
static void gpio_init_callback(struct gpio_callback *p,void(*fn)(const struct device *,struct gpio_callback *,uint32_t),unsigned mask){(void)mask;p->handler=fn;}
static int gpio_add_callback(const struct device *d,struct gpio_callback *p){(void)d;(void)p;return 0;}
static int nrf_gpio_pin_out_read(unsigned pin){return pins[pin];}
#ifdef R2_HT1
static int nrf_gpio_pin_read(unsigned pin){assert(pin==lora_reset&&reset_task_enabled);return reset_pad_high;}
#endif
static bool device_is_ready(const struct device *d){(void)d;return true;}
static bool nrfx_gpiote_init_check(const nrfx_gpiote_t *g){(void)g;return true;}
static int nrfx_gpiote_channel_alloc(const nrfx_gpiote_t *g,uint8_t *ch){(void)g;*ch=2;return alloc_fail;}
static int nrfx_gpiote_output_configure(const nrfx_gpiote_t *g,unsigned p,const nrfx_gpiote_output_config_t *o,const nrfx_gpiote_task_config_t *t){
 (void)g;(void)p;(void)o;(void)t;
#ifdef R2_HT1
 assert(p==lora_reset&&o->input_connect==NRF_GPIO_PIN_INPUT_CONNECT&&t->init_val==NRF_GPIOTE_INITIAL_VALUE_LOW);
#endif
 return 0;
}
static void nrfx_gpiote_out_task_enable(const nrfx_gpiote_t *g,unsigned p){
 (void)g;(void)p;
#ifdef R2_HT1
 assert(p==lora_reset);reset_task_enabled=true;
 pins[p]=1; /* Deliberately misleading GPIO OUT once GPIOTE owns the pad. */
#endif
}
static void nrfx_gpiote_clr_task_trigger(const nrfx_gpiote_t *g,unsigned p){
 (void)g;
#ifdef R2_HT1
 assert(reset_task_enabled&&p==lora_reset);reset_pad_high=false;
#else
 pins[p]=0;
#endif
}
static void nrfx_gpiote_set_task_trigger(const nrfx_gpiote_t *g,unsigned p){
 (void)g;
#ifdef R2_HT1
 assert(reset_task_enabled&&p==lora_reset);reset_pad_high=true;
#else
 pins[p]=1;
#endif
 if(expire_at_fem){expire_at_fem=false;mock_us+=last_budget+1;pins[p]=0;cutoff_irq(NRF_TIMER_EVENT_COMPARE0,NULL);}
}
static uint32_t nrfx_gpiote_clr_task_address_get(const nrfx_gpiote_t *g,unsigned p){(void)g;(void)p;return 0x1234;}
static int nrfx_ppi_channel_alloc(nrf_ppi_channel_t *ch){static int n=8;*ch=n++;return *ch==9&&init_failure==2?1:0;}
static int nrfx_ppi_channel_enable(nrf_ppi_channel_t ch){if(ch==8)cutoff_enabled=true;else done_enabled=true;return 0;}
static int nrfx_ppi_channel_disable(nrf_ppi_channel_t ch){if(ch==8)cutoff_enabled=false;else done_enabled=false;return 0;}
static uint32_t nrfx_gpiote_in_event_address_get(const nrfx_gpiote_t *g,unsigned pin){(void)g;assert(pin==lora_dio1);return 0x5680;}
static void nrfx_gpiote_trigger_enable(const nrfx_gpiote_t *g,unsigned pin,bool irq){(void)g;assert(pin==lora_busy&&!irq);busy_trigger=true;}
static void nrfx_gpiote_trigger_disable(const nrfx_gpiote_t *g,unsigned pin){(void)g;assert(pin==lora_busy);busy_trigger=false;}
static int nrfx_ppi_channel_assign(nrf_ppi_channel_t ch,uint32_t e,uint32_t t){assert((ch==8&&e==0x5678)||(ch==9&&e==0x5680));
#ifdef R2_HT1
 assert(t==(ch==9?0x5684:0x1234));
#else
 assert(t==0x1234);
#endif
 return ch==9&&init_failure==3?1:0;}
static int nrfx_ppi_channel_fork_assign(nrf_ppi_channel_t ch,uint32_t t){
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
 assert(t==(ch==9?0x567c:0));
#else
 assert(!t);
#endif
 return ch==9&&init_failure==4?1:0;
}
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
static uint32_t nrfx_timer_task_address_get(const nrfx_timer_t *t,int task){
 (void)t;
#ifdef R2_HT1
 if(task==NRF_TIMER_TASK_STOP)return 0x5684;
#endif
 assert(task==NRF_TIMER_TASK_CAPTURE1);return 0x567c;
}
static uint32_t nrfx_timer_capture_get(const nrfx_timer_t *t,int ch){
 (void)t;assert(ch==1);
#ifdef R2_HT1
 return ht1_capture;
#else
 return last_budget-10000;
#endif
}
#endif
static void nrfx_timer_disable(const nrfx_timer_t *t){
 (void)t;
#ifdef R2_HT1
 ht1_timer_running=false;
#endif
}
static void nrfx_timer_clear(const nrfx_timer_t *t){(void)t;}
static void nrfx_timer_enable(const nrfx_timer_t *t){
 (void)t;
#ifdef R2_HT1
 ht1_timer_running=true;
#endif
}
static void nrfx_timer_extended_compare(const nrfx_timer_t *t,int ch,unsigned us,int shorts,bool irq){
 (void)t;(void)ch;(void)shorts;(void)irq;
#if defined(R2_LORA_FIXED500_EXPERIMENT)
#ifdef R2_LORA_DUAL_PROFILE
 if(LP_HF)assert(us==16608||us==17952||us==32288);
 else if(LP_SR)assert(us==51088||us==59280||us==141200);
 else
#endif
 assert(us==273168||us==305936||us==797456);
#elif defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
 assert(us==454416||us==1142544||us==231951||us==268814);
#else
 assert(us==360000||us==450000);
#endif
 last_budget=us;++cutoff_arms;
}
static int nrfx_timer_init(const nrfx_timer_t *t,const nrfx_timer_config_t *c,void(*fn)(int,void*)){(void)t;(void)fn;assert(c->frequency==1000000&&c->interrupt_priority==6);return 0;}
static uint32_t nrfx_timer_compare_event_address_get(const nrfx_timer_t *t,int ch){(void)t;(void)ch;return 0x5678;}
static bool r2_capture_now(struct r2_capture *c){
 *c=(struct r2_capture){mock_us*16,mock_capture_epoch,3};if(stale_boundary&&c->epoch==8)stale_failure_ready=true;
 if(epoch_on_capture&&!--epoch_on_capture)++mock_capture_epoch;
 if(stop_on_capture&&!--stop_on_capture){
  if(fault_on_capture)r2_lora_hw_watchdog_trip(-EIO);else r2_lora_hw_stop_begin(mock_us+200000);
  if(epoch_with_stop)c->epoch=++mock_capture_epoch;
  if(restart_on_capture){struct r2_lora_hw_ack ack;r2_lora_hw_stop_poll(&ack);assert(ack.capture_released);assert(!r2_lora_hw_start(6,false));}
 }
 return true;
}
static bool r2_capture_lora(struct r2_capture *c){assert(route);if(invalid_capture||(!capture_seen&&!pins[lora_dio1]))return false;*c=(struct r2_capture){physical_tick,7,4};return true;}
static int r2_capture_lora_arm(bool transmit){(void)transmit;capture_seen=false;return arm_error;}
static int r2_capture_lora_attach(const struct gpio_dt_spec *p){assert(p->pin==lora_dio1);route=true;++attach_count;if(stop_at_attach)r2_lora_hw_stop_begin(mock_us+200000);if(watchdog_at_attach)r2_lora_hw_watchdog_trip(-ETIMEDOUT);return attach_error;}
static int r2_capture_lora_detach(void){route=false;++detach_count;return 0;}
static int spi_transceive_cb(const struct device *d,const struct spi_config *c,const struct spi_buf_set *tx,const struct spi_buf_set *rx,void(*fn)(const struct device*,int,void*),void *arg){
 assert(c->frequency==8000000&&tx->count==1&&rx->count==1);
 ++submissions;uint8_t *a=tx->buffers->buf,*b=rx->buffers->buf;size_t n=tx->buffers->len;
#ifdef R2_LORA_FIXED500_EXPERIMENT
 if(a[0]==0x83&&settx_thread_preemption_us){
  if(!submission_locked)mock_us+=settx_thread_preemption_us;
  settx_thread_preemption_us=0;
 }
#endif
 /* Match the pinned backend: legacy context owns NSS through callback, then
  * releases it. New GPIO-owned NSS has no later backend CS action. */
 if(c->cs.gpio.port)gpio_pin_set_dt(&c->cs.gpio,1);
 callback_op=a[0];
 if(a[0]==0x83&&reject_settx)return -EIO;
 if(a[0]==0x0d&&a[1]==0x08&&a[2]==0xac&&gain_write_error)return -EIO;
 assert(n==rx->buffers->len&&n<=R2_LORA_HW_BYTES+3);memset(b,0,n);
 switch(a[0]){
 case 0x0d:regs[(a[1]<<8)|a[2]]=a[3];break;
 case 0x1d:b[3]=0x22;b[4]=gain_bad_readback&&a[1]==0x08&&a[2]==0xac?0x94:regs[(a[1]<<8)|a[2]];break;
 case 0x12:b[1]=irq_status_byte;b[2]=irq_flags>>8;b[3]=irq_flags;break;
 case 0x13:b[1]=0x22;b[2]=packet_length;b[3]=0;break;
 case 0x14:assert(n==5);b[1]=0x22;b[2]=packet_rssi;b[3]=packet_snr;b[4]=164;break;
 case 0x1e:b[2]=0x22;memcpy(b+3,payload,n-3);break;
 case 0x02:
#ifdef R2_LORA_FIXED500_RX_REFINEMENT
  if(a[1]==0&&a[2]==0x10&&done_before_header_clear)irq_flags|=2;
#endif
  irq_flags&=~((a[1]<<8)|a[2]);if(!stuck_dio&&!irq_flags)pins[lora_dio1]=0;break;
 case 0x82:
  assert(a[1]==0&&a[2]==0&&a[3]==0);
#ifdef R2_T096_TIMING_TRIAL
  assert(regs[0x08ac]==(r2_lora_sr_power_save_gain()?0x94:0x96));
  assert(pins[12]&&pins[30]&&!!pins[41]==r2_lora_sr_rx_bypass());
#else
  assert(regs[0x08ac]==0x96);
#ifdef R2_HT1
  assert(reset_pad_high&&!ht1_timer_running);
#else
  assert(pins[12]&&pins[30]&&!pins[41]);
#endif
#endif
  break;
 case 0x8e:
#ifdef R2_HT1
  assert(n==3&&a[1]==21&&a[2]==2);
#else
  assert(n==3&&a[1]==18&&a[2]==2);
#endif
  break;
#ifdef R2_HT1
 case 0x97:assert(a[1]==2);break; /* DIO3 TCXO at 1.8 V. */
 case 0x9d:assert(a[1]==1);break; /* DIO2 owns the RF switch. */
#endif
 case 0x8c:programmed_length=a[4];break;
 case 0x83:++set_tx_commands;
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
  assert(!a[1]&&!a[2]&&!a[3]);
  break;
 case 0x86:
#ifdef R2_LORA_FIXED500_EXPERIMENT
  ++frequency_commands;
#endif
  memcpy(configured_frequency,a+1,4);break;
 case 0x8b:
#ifdef R2_LORA_FIXED500_EXPERIMENT
  ++modulation_commands;
#endif
  memcpy(configured_modulation,a+1,4);break;
 case 0x08:configured_irq=((unsigned)a[1]<<8)|a[2];break;
#else
  assert(a[1]==0&&a[2]==(programmed_length<=80?0x55:0x69)&&a[3]==0);break;
#endif
 case 0x0e:if(delay_before_fem)mock_us+=500000;break;
 case 0x93:assert(a[1]==0x20);break;
 default:break;
 }
 if(stop_at_spi)r2_lora_hw_stop_begin(mock_us+200000);
 if(a[0]==0x83){mock_us+=delay_before_settx_callback_us;delay_before_settx_callback_us=0;if(change_epoch_at_callback)mock_capture_epoch=8;}
 if(a[0]==0x83&&stop_before_settx_callback)r2_lora_hw_stop_begin(mock_us+200000);
 if(a[0]==0x83&&busy_before_start_arm)busy_high=1;
 if(!suppress_dma&&!(withhold_settx&&a[0]==0x83))fn(d,a[0]==0x12?irq_transport_error:spi_eagain_payload&&a[0]==0x0e?-EAGAIN:a[0]==0x83?settx_error:0,arg);
 if(c->cs.gpio.port)gpio_pin_set_dt(&c->cs.gpio,0);
 if(a[0]==0x83){if(!missing_start)capture_seen=true;if(busy_on_settx){busy_on_settx=false;busy_high=1;busy_since=mock_us;}preempt_submission();}return 0;
}
#include R2_LORA_OWNER_BODY
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
static int unqualified_tx(void){return r2_lora_hw_tx(payload,28,5);}
#define r2_lora_hw_tx(p,n,g) r2_lora_hw_tx_before_source(p,n,g,0,UINT64_MAX,7)
#define r2_lora_hw_tx_before(p,n,g,f) r2_lora_hw_tx_before_source(p,n,g,f,UINT64_MAX,7)
#endif
static void preempt_before_lock(void){
 if(stale_failure_ready&&(stale_boundary==1||stale_boundary==2)){
  unsigned action=stale_boundary;stale_boundary=0;stale_failure_ready=false;
  if(action==1)r2_lora_hw_stop_begin(mock_us+200000);else r2_lora_hw_watchdog_trip(-EIO);
 }
 if(stop_in_commit&&atomic_get(&phase)==4&&dma_tx[0]==0x83&&
    (wd.stage>>8)==R2_LORA_STAGE_DMA){stop_in_commit=false;r2_lora_hw_stop_begin(mock_us+200000);}
 if(atomic_get(&phase)==4&&busy_high&&mock_us-busy_since>=30000){
  if(ready_at_busy_deadline){ready_at_busy_deadline=false;busy_high=0;}
  if(error_at_busy_deadline){error_at_busy_deadline=false;busy_high=-EIO;}
  if(cutoff_at_busy_deadline){cutoff_at_busy_deadline=false;mock_us+=last_budget;pins[12]=0;cutoff_irq(NRF_TIMER_EVENT_COMPARE0,NULL);}
 }
 if(abort_at_commit&&atomic_get(&phase)==4&&pins[12]&&set_tx_commands&&((wd.stage>>8)==R2_LORA_STAGE_BUSY_AFTER)){
  abort_at_commit=false;mock_us+=last_budget+1;pins[12]=0;cutoff_irq(NRF_TIMER_EVENT_COMPARE0,NULL);
 }
}
static void preempt_cutoff(void){
#ifdef R2_LORA_FIXED500_EXPERIMENT
 if(delay_before_settx_dma_us&&atomic_get(&phase)==4&&dma_tx[0]==0x83&&
    (wd.stage>>8)==R2_LORA_STAGE_DMA){
  mock_us+=delay_before_settx_dma_us;delay_before_settx_dma_us=0;
 }
#endif
 if(stale_failure_ready&&stale_boundary==3){
  stale_boundary=0;stale_failure_ready=false;stop_before_terminal=!wd.terminal;r2_lora_hw_stop_begin(mock_us+200000);
 }
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
 if(stop_at_finish_reject&&no_rf_proof&&rejected.point==3){stop_at_finish_reject=false;r2_lora_hw_stop_begin(mock_us+200000);}
 if((stop_after_token||phase_after_token)&&!atomic_get(&prepared_budget)&&atomic_get(&running)&&atomic_get(&phase)==1){
  bool stop=stop_after_token;stop_after_token=phase_after_token=false;
  if(stop)r2_lora_hw_stop_begin(mock_us+200000);else atomic_set(&phase,2);
 }
#endif
 if(busy_at_fem&&atomic_get(&phase)==4&&dma_tx[0]==0x83&&
    (wd.stage>>8)==R2_LORA_STAGE_BUSY_BEFORE){busy_at_fem=false;busy_high=1;busy_since=mock_us;}
 if(expire_after_commit&&atomic_get(&phase)==3&&pins[12]){
  expire_after_commit=false;mock_us+=last_budget+1;pins[12]=0;cutoff_irq(NRF_TIMER_EVENT_COMPARE0,NULL);
 }
}
static void preempt_submission(void){
 if(delay_after_settx_us){
  mock_us+=delay_after_settx_us;delay_after_settx_us=0;
  if(done_after_delay){irq_flags=1;pins[lora_dio1]=1;pins[12]=0;dio_irq(&device,&dio_callback,BIT(lora_dio1));}
 }
 if(abort_in_settx||done_in_settx){
  bool completed_tx=done_in_settx;abort_in_settx=done_in_settx=false;
  if(!pins[12])return; /* No compare/RF event before FEM is actually armed. */
  mock_us+=last_budget+1;pins[12]=0;
  if(completed_tx){irq_flags=1;pins[lora_dio1]=1;}
  cutoff_irq(NRF_TIMER_EVENT_COMPARE0,NULL);
 }
}
static void inject(int flags){
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
 if((flags&2)&&passive_phy!=R2_LORA_DTS)flags|=0x10;
#else
 if(flags&2)flags|=0x10;
#endif
 irq_flags=flags;capture_seen=true;if(atomic_get(&phase)!=2)pins[12]=0;dio_irq(&device,&dio_callback,BIT(lora_dio1));
}
static void closed(void){struct r2_lora_hw_ack ack;r2_lora_hw_stop_poll(&ack);assert(ack.dma_retired&&ack.radio_quiescent&&ack.fem_off&&ack.capture_released);}
#ifdef R2_LORA_FIXED500_RX_REFINEMENT
static void fixed500_rx_done_case(int mode)
{
 assert(!r2_lora_hw_start(4,false));
 assert(!r2_lora_hw_passive_configure(R2_LORA_FHSS,50));
 assert(!r2_lora_hw_rx_rearm());
 packet_length=24;
 physical_tick=mock_us*16;
 const uint64_t header=physical_tick;
 struct r2_lora_hw_event event;
 inject(mode==510?0x12:0x10);
 if(mode!=510){
  done_before_header_clear=mode==507;
  arm_error=mode==509?-EIO:0;
  assert(!r2_lora_hw_take(&event));
  assert(edge.tick==header&&atomic_get(&rx_done_armed)==(mode!=509));
  if(mode!=507&&mode!=509){
   assert(!pins[lora_dio1]&&!r2_lora_hw_take(&event));
   mock_us+=160000;
   physical_tick=mock_us*16;
   pins[lora_dio1]=1;
   irq_flags=mode==508?0x42:2;
   capture_seen=true;
   dio_irq(&device,&dio_callback,BIT(lora_dio1));
  }
  if(mode==509){irq_flags=0x12;arm_error=0;}
 }
 if(mode==508){
  assert(!r2_lora_hw_take(&event)&&counters.crc_bad==1&&!counters.rx_done);
 }else{
  assert(r2_lora_hw_take(&event)==1&&event.kind==R2_LORA_HW_RX_DONE&&event.tick==header);
  assert(event.rx_done_after_header_ticks==(mode==506?2560000u:0u)&&!counters.overflow);
 }
 r2_lora_hw_stop_begin(mock_us+200000);
 closed();
}
#endif
#ifdef R2_HT1
static void ht1_radio_case(int mode)
{
 assert(mode>=501&&mode<=505);
 if(mode==505){
  init_failure=2; /* Reset is already GPIOTE-owned when PPI allocation fails. */
  assert(r2_lora_hw_start(4,false)==-ENOMEM);
  assert(reset_task_enabled&&pins[lora_reset]&&!reset_pad_high&&!submissions&&!route);
  closed();
  return;
 }
 assert(!r2_lora_hw_start(4,false));
 assert(reset_task_enabled&&reset_pad_high&&busy_trigger);
 assert(!r2_lora_hw_passive_configure(R2_LORA_DTS,0));
 struct r2_lora_hw_event event;
 if(mode==501){
  assert(!r2_lora_hw_rx_rearm()&&!done_enabled&&!ht1_timer_running);
  packet_length=28;
  inject(2);
  assert(r2_lora_hw_take(&event)==1&&event.kind==R2_LORA_HW_RX_DONE&&event.length==28);
 }else{
  assert(!r2_lora_hw_tx(payload,28,5));
  assert(set_tx_commits==1&&cutoff_enabled&&done_enabled&&ht1_timer_running&&reset_pad_high);
  if(mode==502){
   /* DIO1 stops TIMER4 and captures elapsed time before either IRQ runs. */
   ht1_capture=last_budget-10000;
   ht1_timer_running=false;
   mock_us+=last_budget+250000;
   pins[lora_dio1]=1;
   irq_flags=1;
   dio_irq(&device,&dio_callback,BIT(lora_dio1));
   assert(r2_lora_hw_take(&event)==1&&event.kind==R2_LORA_HW_TX_DONE);
   assert(event.end_since_enable_us==ht1_capture&&reset_pad_high);
  }else{
   /* TIMER4/PPI terminates RF even while both software callbacks wait. */
   mock_us+=last_budget;
   nrfx_gpiote_clr_task_trigger(&gpiote,lora_reset);
   ht1_timer_running=false;
   if(mode==504){
    /* A coincident DIO callback cannot make an SPI read or publish the edge. */
    pins[lora_dio1]=1;
    irq_flags=1;
    dio_irq(&device,&dio_callback,BIT(lora_dio1));
    struct r2_lora_hw_edge observed;
    assert(!atomic_get(&latched)&&!r2_lora_hw_tx_edge(&observed));
    unsigned before=submissions;
    assert(r2_lora_hw_take(&event)==-ETIMEDOUT&&submissions==before);
   }else cutoff_irq(NRF_TIMER_EVENT_COMPARE0,NULL);
   assert(atomic_get(&fault)==-ETIMEDOUT&&!counters.tx_done);
  }
 }
 r2_lora_hw_stop_begin(mock_us+200000);
 assert(!reset_pad_high&&pins[lora_reset]&&!ht1_timer_running);
 closed();
}
#endif
int main(int argc,char **argv){
 assert(argc==2);int mode=atoi(argv[1]);for(unsigned i=0;i<R2_LORA_HW_BYTES;i++)payload[i]=(uint8_t)(i+11);
#ifdef R2_LORA_FIXED500_RX_REFINEMENT
 if(mode>=506&&mode<=510){fixed500_rx_done_case(mode);return 0;}
#endif
#ifdef R2_HT1
 ht1_radio_case(mode);
 return 0;
#endif
#ifdef R2_LORA_FIXED500_EXPERIMENT
#if defined(R2_LORA_DUAL_PROFILE) && !defined(R2_HT1)
 if(mode>=389&&mode<=393){
  assert(LP_SR&&!r2_lora_hw_start(4,false));
  assert(!r2_lora_hw_passive_configure(R2_LORA_FHSS,50));
  assert(!r2_lora_hw_prepare(payload,24,5));
  physical_tick=mock_us*16+16000;
  if(mode==390)missing_start=true;
  if(mode==391)physical_tick=mock_us*16-1;
  if(mode==392)physical_tick=mock_us*16+480001;
  if(mode==393)busy_at_fem=true;else busy_on_settx=true;
  int rc=r2_lora_hw_launch_before_source(5,mock_us+1000000,(mock_us+3000000)*16,7);
  if(mode==389){
   assert(!rc&&r2_lora_hw_sr_busy()==65536&&!counters.tx_done&&!counters.busy_aborts);
   assert(atomic_get(&phase)==3&&set_tx_commands==1);
   busy_high=0;mock_us=wd.launch_us+last_budget-10000;inject(1);
   struct r2_lora_hw_event e;
   assert(r2_lora_hw_take(&e)==1&&e.kind==R2_LORA_HW_TX_DONE&&e.tick==physical_tick);
   r2_lora_hw_stop_begin(mock_us+200000);
  }else{
   assert(rc==-EINTR&&counters.busy_aborts==1&&!counters.tx_done);
   assert(r2_lora_hw_sr_busy()==(mode==393?0:1));
  }
  closed();puts("PASS SR BUSY command edge, independent DONE and conservative abort");return 0;
 }
#endif
 if(mode>=386&&mode<=388){
  mock_us=UINT32_MAX-150000;
  assert(!r2_lora_hw_start(4,false));
  assert(!r2_lora_hw_passive_configure(R2_LORA_FHSS,50));
  assert(!r2_lora_hw_prepare(payload,24,5));
  assert(!r2_lora_hw_launch_before_source(5,mock_us+1000000,(mock_us+3000000)*16,7));
  uint64_t enable=mock_us-(uint32_t)((uint32_t)mock_us-wd.launch_us);
  uint64_t end=enable+last_budget-10000;
  mock_us=end;inject(1);
  mock_us=enable+(mode==387?R2_LORA_FIXED500_TX_OBSERVE_US+1:3200000);
  if(mode==388)mock_us+=UINT64_C(1)<<32;
  struct r2_lora_hw_event e;
  int rc=r2_lora_hw_take(&e);
  if(mode==386)assert(rc==1&&e.kind==R2_LORA_HW_TX_DONE&&e.end_local_us==end&&!atomic_get(&fault));
  else assert(rc==-ESTALE&&atomic_get(&fault));
  r2_lora_hw_stop_begin(mock_us+200000);closed();
  puts("PASS fixed500 late TxDone uses original hardware airtime across wrap and refuses expired or aliased launch");
  return 0;
 }
 if(mode==385){
  assert(!r2_lora_hw_start(4,false));
  unsigned f=frequency_commands,m=modulation_commands;
  assert(!r2_lora_hw_passive_configure(R2_LORA_DTS,0));
  assert(frequency_commands==f+1&&modulation_commands==m+1);
  assert(!r2_lora_hw_prepare(payload,24,5));
  assert(!r2_lora_hw_passive_configure(R2_LORA_FHSS,50));
  assert(!atomic_get(&prepared_budget)&&passive_phy==R2_LORA_FHSS);
  assert(frequency_commands==f+1&&modulation_commands==m+1);
  r2_lora_hw_stop_begin(mock_us+200000);closed();
  assert(!r2_lora_hw_start(6,false));f=frequency_commands;m=modulation_commands;
  assert(!r2_lora_hw_passive_configure(R2_LORA_FHSS,50));
  assert(frequency_commands==f+1&&modulation_commands==m+1);
  puts("PASS fixed PHY programmed once per hardware start and retune invalidates staged FIFO");
  return 0;
 }
 if(mode>=379&&mode<=384){
  assert(!r2_lora_hw_start(4,false));
  assert(!r2_lora_hw_passive_configure(R2_LORA_FHSS,50));
  assert(!r2_lora_hw_prepare(payload,24,5));
  uint32_t budget=r2_lora_hw_budget_us(24);
  uint64_t finish=mode==382?0:mock_us+budget+(mode==380?300000:mode==384?760000:1000000);
  uint64_t until=(mock_us+budget+(mode==381?300000:3000000))*16;
  if(mode==384)settx_thread_preemption_us=769000;
  else if(mode>=382)delay_before_settx_callback_us=600000;
  else delay_before_settx_dma_us=379000;
  int rc=r2_lora_hw_launch_before_source(5,finish,until,7);
  assert(!submission_locked);
  if(mode==379||mode>=383){
   assert(!rc&&set_tx_commits==1&&cutoff_arms==1&&last_budget==budget);
   assert(!counters.launch_aborts&&wd.command_committed);
  }else{
   assert(rc==-EINTR&&counters.launch_aborts==1&&!set_tx_commits&&!cutoff_arms);
   assert(!atomic_get(&fault)&&!pins[12]&&!wd.command_committed);
   if(mode==380)assert(rejected.reason==R2_LORA_REJECT_FINISH&&rejected.point==5);
   if(mode==381)assert(rejected.reason==R2_LORA_REJECT_SOURCE&&rejected.point==4);
   if(mode==382)assert(!rejected.reason);
  }
  r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;
 }
#endif
#if defined(R2_LORA_PASSIVE_FAST) || defined(R2_LORA_PASSIVE_SLOW)
 if(mode>=361&&mode<=378){
  assert(!r2_lora_hw_start(4,false));assert(!r2_lora_hw_passive_configure(R2_LORA_DTS,0));assert(!r2_lora_hw_prepare(payload,112,5));
  uint32_t budget=r2_lora_hw_budget_us(112);uint64_t finish=mock_us+budget+500000,until=(mock_us+3000000)*16;
  if(mode==361){assert(!r2_lora_hw_source_preflight(budget,5,finish,until,7,mock_us));r2_lora_hw_stop_begin(mock_us+200000);}
  if(mode==362)stop_on_capture=1;
  if(mode==363)stop_after_token=true;
  if(mode==364)stop_on_capture=2;
  if(mode==365){stop_on_capture=2;epoch_with_stop=true;}
  if(mode==366)r2_lora_hw_watchdog_trip(-ETIMEDOUT);
  if(mode==367){stop_on_capture=1;fault_on_capture=true;}
  if(mode==368)atomic_clear(&prepared_budget);
  if(mode==369)atomic_set(&dma_inflight,1);
  if(mode==370)epoch_on_capture=1;
  if(mode==371)phase_after_token=true;
  if(mode==372){stop_on_capture=1;restart_on_capture=true;}
  if(mode>=373&&mode<=375){epoch_on_capture=1;stale_boundary=mode-372;}
  if(mode==376)stop_after_arm=true;
  if(mode==377)fault_after_arm=true;
  if(mode==378){stop_at_finish_reject=true;finish=mock_us+budget+999;}
  int rc=r2_lora_hw_launch_before_source(5,finish,until,7);
#ifdef R2_QA_OLD_STOP_CLASSIFICATION
  if(mode==361){assert(rc==-ESTALE);puts("PASS old preflight->stop->token consumption returns spurious ESTALE");return 0;}
  if(mode==362){assert(rc==-EBUSY);puts("PASS old stop after token/preflight returns spurious EBUSY");return 0;}
  if(mode==365||mode==373){assert(rc==-ESTALE&&atomic_get(&fault)==-ESTALE&&wd.terminal);puts("PASS old capture check promotes known stop to terminal ESTALE");return 0;}
  if(mode==374){assert(rc==-ESTALE&&atomic_get(&fault)==-EIO&&wd.record[1]==(uint32_t)-EIO);puts("PASS old capture failure masks actual hardware fault return");return 0;}
#ifdef R2_QA_INTERIM_CAPTURE_RACE
  if(mode==375){assert(rc==-ESTALE&&stop_before_terminal&&wd.terminal);puts("PASS interim capture validation unlock permits stop before spurious terminal stale");return 0;}
#endif
#endif
  if(mode<=365||mode==372||mode==373||mode==376||mode==378){assert(rc==-ECANCELED&&!atomic_get(&fault)&&!wd.terminal);}
  else if(mode==366)assert(rc==-ETIMEDOUT&&atomic_get(&fault)==-ETIMEDOUT&&wd.terminal);
  else if(mode==367||mode==374||mode==377)assert(rc==-EIO&&atomic_get(&fault)==-EIO&&wd.terminal);
  else if(mode==368)assert(rc==-ESTALE&&!atomic_get(&fault)&&!wd.terminal);
  else if(mode==369||mode==371)assert(rc==-EBUSY&&!atomic_get(&fault)&&!wd.terminal);
  else{assert((mode==370||mode==375)&&rc==-ESTALE&&atomic_get(&fault)==-ESTALE&&wd.terminal);if(mode==375)assert(!stop_before_terminal);}
  if(mode==374||mode==377)assert(wd.record[1]==(uint32_t)-EIO);
  assert(!set_tx_commands&&!set_tx_commits&&!cutoff_arms&&!pins[12]&&!r2_lora_hw_no_rf(5));
  if(mode==369)atomic_clear(&dma_inflight);
  r2_lora_hw_stop_begin(mock_us+200000);closed();
  printf("PASS stop/token mode=%d known cancel or original healthy/fault classification; zeroRF\n",mode);return 0;
 }
 if(mode>=350&&mode<=360){
  assert(!r2_lora_hw_start(4,false));assert(!r2_lora_hw_passive_configure(R2_LORA_DTS,0));
  if(mode==357)stop_at_spi=1;
  delay_before_fem=true; /* Realistic expensive buffer/setup happens early. */
  uint64_t began=mock_us;int rc=r2_lora_hw_prepare(payload,112,5);delay_before_fem=false;
  if(mode==357){assert(rc==-ECANCELED&&!atomic_get(&prepared_budget)&&!set_tx_commands);closed();return 0;}
  assert(!rc&&mock_us-began>=500000&&!set_tx_commands&&!cutoff_arms&&!pins[12]&&atomic_get(&phase)==1);
  uint32_t budget=r2_lora_hw_budget_us(112);assert((uint32_t)atomic_get(&prepared_budget)==budget);
  if(mode==351){assert(r2_lora_hw_launch_before_source(6,0,UINT64_MAX,7)==-ESTALE&&!set_tx_commands);return 0;}
  if(mode==352||mode==358){r2_lora_hw_stop_begin(mock_us+200000);closed();if(mode==358)assert(!r2_lora_hw_start(6,false));}
  if(mode==353)assert(!r2_lora_hw_passive_configure(R2_LORA_FHSS,1));
  if(mode==360)assert(!r2_lora_hw_rx_rearm());
  if(mode==352||mode==353||mode==358||mode==360){assert(r2_lora_hw_launch_before_source(5,0,UINT64_MAX,7)==(mode==352?-ECANCELED:-ESTALE)&&!set_tx_commands&&!cutoff_arms);return 0;}
  if(mode==359){assert(!r2_lora_hw_prepare(payload,28,5));budget=r2_lora_hw_budget_us(28);}
  uint64_t finish=mock_us+budget+200000,until=(mock_us+3000000)*16;
  if(mode==354)until=mock_us*16;
  if(mode==356)finish=mock_us+budget+999;
  rc=r2_lora_hw_launch_before_source(5,finish,until,mode==355?8:7);
  if(mode==354||mode==356){
   assert(rc==-EAGAIN&&r2_lora_hw_no_rf(5)&&!set_tx_commands&&!pins[12]&&atomic_get(&phase)==1);
   assert(r2_lora_hw_launch_before_source(6,0,UINT64_MAX,7)==-ESTALE&&!r2_lora_hw_no_rf(5));
   assert(!r2_lora_hw_prepare(payload,112,5)&&!r2_lora_hw_no_rf(5));return 0;
  }
  if(mode==355){assert(rc==-EINVAL&&!set_tx_commands&&!pins[12]);return 0;}
  assert(!rc&&set_tx_commits==1&&cutoff_arms==1&&last_budget==budget&&!atomic_get(&prepared_budget));
  assert(r2_lora_hw_launch_before_source(5,0,UINT64_MAX,7)==-ESTALE&&set_tx_commits==1);
  r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;
 }
 if(mode>=280&&mode<=282){
  assert(!r2_lora_hw_start(4,false));assert(!r2_lora_hw_passive_configure(mode==280?R2_LORA_DTS:R2_LORA_FHSS,0));
  unsigned n=mode==280?112:24;assert(!r2_lora_hw_tx(payload,n,5));assert(set_tx_commands==1&&last_budget==r2_lora_hw_budget_us(n));
  if(mode==280)irq_status_byte=0x26;
  if(mode==282){wd.irq_status=UINT32_MAX;irq_transport_error=-EIO;}
  inject(0x200);struct r2_lora_hw_event e;assert(r2_lora_hw_take(&e)==-EIO&&wd.terminal&&!counters.tx_done&&!counters.cutoffs);
  if(mode==282){assert(!(wd.record[10]&((1u<<22)|(1u<<23)))&&!(wd.record[10]&0xffff));return 0;}
  assert(!counters.spi_error);
  assert((wd.record[10]&0xffff)==0x200&&(wd.record[10]>>24)==irq_status_byte);
  assert(wd.record[10]&(1u<<22));assert(!!(wd.record[10]&(1u<<23))==(mode==280));return 0;
 }
 if(mode>=271&&mode<=279){
  assert(!r2_lora_hw_start(4,false));assert(!r2_lora_hw_passive_configure(R2_LORA_DTS,0));
  unsigned before=submissions;uint32_t budget=r2_lora_hw_budget_us(28);uint64_t until=(mock_us+budget+1000)*16;
  if(mode==271)until=mock_us*16;
  if(mode==272){assert(r2_lora_hw_tx_before_source(payload,28,5,0,until,8)==-EINVAL&&submissions==before);return 0;}
  if(mode==273||mode==278)delay_before_settx_callback_us=2000;
  if(mode==274)delay_before_settx_callback_us=budget+2000;
  if(mode==276)--until;
  if(mode==277)change_epoch_at_callback=true;
  if(mode==278)settx_error=-EIO;
  if(mode==279){assert(unqualified_tx()==-ENOTSUP&&submissions==before&&!set_tx_commits);return 0;}
  int rc=r2_lora_hw_tx_before_source(payload,28,5,0,until,7);
  if(mode==271||mode==276){assert(rc==-EAGAIN&&submissions==before&&!set_tx_commands&&!pins[12]);return 0;}
  if(mode==275){assert(!rc&&set_tx_commits==1&&pins[12]);r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
  assert(rc==(mode==278?-EIO:-EINTR)&&!set_tx_commits&&!pins[12]&&!pins[16]&&!pins[30]);
  assert(atomic_get(&fault)==(mode==278?-EIO:0));closed();return 0;
 }
 if(mode>=201&&mode<=270){
  assert(!r2_lora_hw_start(4,false));assert(!r2_lora_hw_budget_us(80));
  if(mode<=264){
   unsigned ch=(unsigned)mode-201;assert(!r2_lora_hw_passive_configure(R2_LORA_FHSS,ch));
   uint32_t word=((uint32_t)configured_frequency[0]<<24)|((uint32_t)configured_frequency[1]<<16)|((uint32_t)configured_frequency[2]<<8)|configured_frequency[3];
   uint64_t expected=((UINT64_C(902400000)+400000*ch)*(UINT64_C(1)<<25)+16000000)/32000000;
   assert(word==expected&&configured_modulation[0]==7&&configured_modulation[1]==10&&configured_modulation[2]==2&&!configured_modulation[3]);
   assert(r2_lora_hw_budget_us(24)==231951&&r2_lora_hw_budget_us(32)==268814&&!r2_lora_hw_budget_us(112));
#ifdef R2_QA_PASSIVE_BUDGET
   assert(r2_lora_hw_budget_us(lp_size(LP_SYNC))==lp_duration(LP_SYNC));
   assert(r2_lora_hw_budget_us(lp_size(LP_FOLLOW))==lp_duration(LP_FOLLOW));
#endif
   regs[0x0889]=0xa1;
   assert(!r2_lora_hw_tx(payload,24,5)&&last_budget==231951&&regs[0x0889]==0xa5);
   assert(r2_lora_hw_passive_configure(R2_LORA_DTS,0)==-EBUSY);
   mock_us+=221951;inject(1);mock_us+=12345;struct r2_lora_hw_event e;assert(r2_lora_hw_take(&e)==1&&e.end_since_enable_us==221951&&e.end_local_us==mock_us-12345);
  }else{
   assert(r2_lora_hw_passive_configure(R2_LORA_FHSS,64)==-EINVAL);
   assert(r2_lora_hw_passive_configure(R2_LORA_DTS,1)==-EINVAL);
   assert(!r2_lora_hw_passive_configure(R2_LORA_DTS,0));
   assert(configured_modulation[0]==12&&configured_modulation[1]==6&&configured_modulation[2]==2&&!configured_modulation[3]);
   assert(r2_lora_hw_budget_us(28)==454416&&r2_lora_hw_budget_us(112)==1142544&&!r2_lora_hw_budget_us(80));
#ifdef R2_QA_PASSIVE_BUDGET
   assert(r2_lora_hw_budget_us(lp_size(LP_DISC))==lp_duration(LP_DISC));
   assert(r2_lora_hw_budget_us(lp_size(LP_META))==lp_duration(LP_META));
#endif
   if(mode==265){assert(!r2_lora_hw_rx_rearm()&&configured_irq==0x262);packet_length=112;inject(2);
    struct r2_lora_hw_event e;assert(r2_lora_hw_take(&e)==1&&e.kind==R2_LORA_HW_RX_DONE&&e.length==112&&e.tick==physical_tick);
   }else if(mode==266){regs[0x0889]=0xa5;assert(!r2_lora_hw_tx(payload,112,5)&&last_budget==1142544&&regs[0x0889]==0xa1);}
   else if(mode==267){assert(!r2_lora_hw_tx(payload,28,5)&&last_budget==454416);}
   else if(mode==268){assert(r2_lora_hw_tx_before(payload,112,5,mock_us+1000000)==-EAGAIN&&!set_tx_commands&&!pins[12]);}
   else if(mode==269){assert(!r2_lora_hw_tx(payload,112,5));mock_us+=1142545;cutoff_irq(NRF_TIMER_EVENT_COMPARE0,NULL);assert(atomic_get(&fault)==-ETIMEDOUT&&!pins[12]&&!pins[16]);}
   else{delay_nss_us=3000;assert(r2_lora_hw_tx(payload,112,5)==-EINTR&&!pins[12]);}
  }
  r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;
 }
#endif
 if(mode>=105&&mode<=108){
  if(mode>=107){
   gain_bad_readback=mode==107;gain_write_error=mode==108;
   assert(r2_lora_hw_start(4,true)==-EIO&&atomic_get(&fault)==-EIO);
   assert(!pins[12]&&!pins[30]&&!pins[41]&&!pins[16]);closed();return 0;
  }
  assert(!r2_lora_hw_start(4,true));
  assert(regs[0x08ac]==0x96&&pins[12]&&pins[30]&&!pins[41]);
  if(mode==106){
   assert(!r2_lora_hw_idle()&&!pins[12]);
   assert(!r2_lora_hw_tx(payload,80,5)&&pins[12]&&pins[41]);
   inject(1);struct r2_lora_hw_event event;assert(r2_lora_hw_take(&event)==1);
   assert(!r2_lora_hw_rx_rearm());
  }else{
   inject(0x42);struct r2_lora_hw_event event;assert(!r2_lora_hw_take(&event));
  }
  assert(atomic_get(&phase)==2&&pins[12]&&!pins[41]&&regs[0x08ac]==0x96);
  r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;
 }
 if(mode==1){alloc_fail=1;assert(r2_lora_hw_start(1,true)<0);assert(!submissions&&!route);closed();return 0;}
 if(mode==2){stop_at_attach=1;assert(r2_lora_hw_start(1,true)==-ECANCELED);assert(!submissions&&!pins[30]&&!pins[16]);closed();assert(!atomic_get(&fault));return 0;}
 if(mode==44){watchdog_at_attach=true;assert(r2_lora_hw_start(1,true)==-ECANCELED);
  assert(wd.terminal&&atomic_get(&fault)==-ETIMEDOUT&&!submissions&&!pins[30]&&!pins[16]&&!atomic_get(&running));
  closed();assert(wd.closure==31);return 0;}
 if(mode==59){fail_cs_config=true;assert(r2_lora_hw_start(4,false)==-EIO);assert(!submissions&&!route&&!pins[12]);closed();return 0;}
 if(mode>=101){
  init_failure=mode-100;
  assert(r2_lora_hw_start(4,true)<0&&atomic_get(&fault)&&!resources&&!submissions);
  assert(!busy_trigger&&!done_enabled&&!cutoff_enabled&&!pins[12]&&!pins[16]);
  unsigned before=attach_count;assert(r2_lora_hw_start(5,true)==atomic_get(&fault)&&attach_count==before);
  closed();return 0;
 }
 if(mode>=97){
  if(mode==97){attach_error=-EIO;assert(r2_lora_hw_start(4,true)==-EIO&&capture_owned&&route);closed();assert(!route);return 0;}
  if(mode==98){arm_error=-EIO;assert(r2_lora_hw_start(4,true)==-EIO&&capture_owned&&route);closed();assert(!route);return 0;}
  assert(!r2_lora_hw_start(4,false));
  if(mode==99)arm_error=-EIO;else busy_before_start_arm=true;
  assert(r2_lora_hw_tx(payload,80,5)==-EIO&&atomic_get(&fault)==-EIO&&!set_tx_commits&&!pins[16]&&!pins[12]);
  closed();assert(!route);return 0;
 }
 if(mode>=87){
  bool tx=mode>=95;
  assert(!r2_lora_hw_start(4,!tx));
  struct r2_lora_hw_event e;
  if(tx){
   if(mode==95)missing_start=true;
   assert(!r2_lora_hw_tx(payload,80,5));
   if(mode==96){struct r2_lora_hw_edge p;assert(r2_lora_hw_tx_edge(&p)&&p.tick==physical_tick);assert(!atomic_get(&latched)&&!counters.tx_done);}
   if(mode==95)invalid_capture=true;
   inject(1);assert(r2_lora_hw_take(&e)==1&&e.kind==R2_LORA_HW_TX_DONE);
   assert(e.tick==(mode==95?0:physical_tick));
  }else{
   physical_tick=mock_us*16;inject(0x10);assert(pins[12]&&r2_lora_hw_take(&e)==0&&atomic_get(&phase)==2&&atomic_get(&latched));
   uint64_t original=edge.tick;
   if(mode==87){irq_flags=0x12;assert(r2_lora_hw_take(&e)==1&&e.tick==original&&e.kind==R2_LORA_HW_RX_DONE);}
   if(mode==88){mock_us+=450001;assert(r2_lora_hw_take(&e)==0&&!atomic_get(&fault)&&atomic_get(&phase)==2);}
   if(mode==89){irq_flags=0x52;assert(r2_lora_hw_take(&e)==0&&counters.crc_bad==1&&!atomic_get(&fault));}
   if(mode==90){irq_flags=2;assert(r2_lora_hw_take(&e)==0&&counters.crc_bad==1&&!atomic_get(&fault));}
   if(mode==91){irq_flags=0x212;assert(r2_lora_hw_take(&e)==0&&counters.crc_bad==1&&!atomic_get(&fault));}
   if(mode==92){irq_flags=0x32;assert(r2_lora_hw_take(&e)==0&&counters.crc_bad==1&&!atomic_get(&fault));}
   if(mode==93){mock_us+=250000;assert(r2_lora_hw_take(&e)==0&&edge.tick==original);irq_flags=0x12;assert(r2_lora_hw_take(&e)==1&&e.tick==original);}
   if(mode==94){r2_lora_hw_stop_begin(mock_us+200000);assert(r2_lora_hw_take(&e)==-ECANCELED);}
  }
  r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;
 }
 bool tx_mode=mode==3||mode==11||mode==14||mode==15||mode==16||mode==17||mode==19||mode==20||mode==21||mode==22||mode==23||mode==24||mode==25||mode==27||mode==28||mode==29||mode==30||mode==31||mode==32||mode==33||mode>=34;
 assert(!r2_lora_hw_start(4,mode>=73?true:mode>=65?false:!tx_mode));
 if(mode>=81&&mode<=86){
  struct r2_lora_hw_edge peek;unsigned before=submissions;
  if(mode==81)inject(2);
  else pins[21]=1;
  if(mode==83)active_epoch++;
  if(mode==84)invalid_capture=true;
  if(mode==85)r2_lora_hw_stop_begin(mock_us+200000);
  if(mode==86){pins[21]=0;assert(!r2_lora_hw_idle());assert(!r2_lora_hw_tx(payload,80,5));before=submissions;}
  bool expected=mode==81||mode==82;
  assert(r2_lora_hw_rx_edge(&peek)==expected&&submissions==before);
  if(expected)assert(peek.tick==physical_tick&&peek.capture_epoch==7&&peek.generation==4&&!counters.rx_done);
  else assert(!peek.tick&&!peek.capture_epoch&&!peek.generation);
  if(mode==81){struct r2_lora_hw_event e;assert(r2_lora_hw_take(&e)==1&&e.tick==peek.tick&&e.kind==R2_LORA_HW_RX_DONE);}
  r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;
 }
 if(mode>=76&&mode<=80){
  if(mode==76){
   assert(!r2_lora_hw_idle()&&atomic_get(&phase)==1&&!pins[12]);assert(!r2_lora_hw_tx(payload,80,5));
   assert(r2_lora_hw_idle()==-EAGAIN);inject(1);struct r2_lora_hw_event e;assert(r2_lora_hw_take(&e)==1&&e.kind==R2_LORA_HW_TX_DONE);
   assert(!r2_lora_hw_rx_rearm()&&atomic_get(&phase)==2);assert(!r2_lora_hw_idle());
  }else if(mode==77){inject(2);assert(r2_lora_hw_idle()==-EAGAIN);struct r2_lora_hw_event e;assert(r2_lora_hw_take(&e)==1&&e.kind==R2_LORA_HW_RX_DONE);
   assert(!r2_lora_hw_idle()&&!pins[12]&&!receive_mode&&atomic_get(&phase)==1);
   assert(!r2_lora_hw_rx_rearm()&&atomic_get(&phase)==2);}
  else if(mode==78){pins[21]=1;assert(r2_lora_hw_idle()==-EAGAIN&&atomic_get(&phase)==2);pins[21]=0;}
  else if(mode==79){atomic_set(&dma_inflight,1);unsigned n=submissions;assert(r2_lora_hw_idle()==-EAGAIN&&submissions==n);atomic_set(&dma_inflight,0);}
  else{r2_lora_hw_stop_begin(mock_us+200000);assert(r2_lora_hw_idle()==-ECANCELED);}
  r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;
 }
 if(mode>=73&&mode<=75){
  if(mode==74){packet_rssi=255;packet_snr=127;}
  if(mode==75){packet_rssi=1;packet_snr=128;}
  inject(2);struct r2_lora_hw_event event;assert(r2_lora_hw_take(&event)==1);
  assert(event.packet_status_valid&&event.rssi_half_dbm==-(int16_t)packet_rssi&&event.snr_quarter_db==(int8_t)packet_snr);
  assert(event.tick==physical_tick&&event.generation==4&&event.capture_epoch==7);
  r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;
 }
 if(mode>=65&&mode<=72){
  struct r2_lora_hw_edge peek;
  assert(!r2_lora_hw_tx_edge(&peek)&&!peek.tick);
  assert(!r2_lora_hw_tx(payload,80,5));unsigned before=submissions;
  if(mode==65)inject(1);
  if(mode==66||mode==68||mode==71||mode==72)pins[21]=1;
  if(mode==68)invalid_capture=true;
  if(mode==69)receive_mode=true;
  if(mode==70)r2_lora_hw_stop_begin(mock_us+200000);
  if(mode==71)active_epoch++;
  if(mode==72)atomic_set(&phase,4);
  bool expected=mode==65||mode==66||mode==67||mode==72;
  assert(r2_lora_hw_tx_edge(&peek)==expected&&submissions==before);
  if(expected)assert(peek.tick==physical_tick&&peek.capture_epoch==7&&peek.generation==5);
  else assert(!peek.tick&&!peek.capture_epoch&&!peek.generation);
  /* The provisional reader never clears/latches IRQ, changes phase or
   * increments TxDone. Only the existing status worker classifies cause. */
  assert(!counters.tx_done&&(atomic_get(&latched)!=0)==(mode==65));
  if(mode==65){struct r2_lora_hw_event event;assert(r2_lora_hw_take(&event)==1&&event.tick==peek.tick&&event.capture_epoch==peek.capture_epoch&&event.generation==peek.generation);assert(!r2_lora_hw_tx_edge(&peek));}
  r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;
 }
 if(mode>=51&&mode<=64){
  size_t n=mode==52||mode==54?128:80;
  if(mode==51||mode==52){
   delay_after_settx_us=mode==51?135000:300000;
   assert(!r2_lora_hw_tx(payload,n,5));assert(set_tx_commits==1&&!counters.launch_aborts&&!atomic_get(&fault));
   assert(cutoff_arms==1&&wd.command_committed&&wd.command_commit_us==actual_commit_us&&wd.command_commit_us==wd.launch_us);
   inject(1);struct r2_lora_hw_event e;assert(r2_lora_hw_take(&e)==1&&e.tick==physical_tick);r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;
  }
  if(mode==53){delay_before_settx_callback_us=135000;assert(!r2_lora_hw_tx(payload,n,5));
   assert(cutoff_arms==1&&wd.command_commit_us==actual_commit_us&&(uint32_t)(wd.launch_us-wd.precommit_us)==135000);
   inject(1);struct r2_lora_hw_event e;assert(r2_lora_hw_take(&e)==1);r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
  if(mode==54||mode==61){
   delay_before_settx_callback_us=mode==54?2000:360001;uint64_t finish=mode==54?mock_us+451000:0;
   assert(r2_lora_hw_tx_before(payload,n,5,finish)==-EINTR);
   assert(set_tx_commands==1&&!set_tx_commits&&!cutoff_arms&&!pins[12]&&!pins[16]&&pins[5]);
   assert(counters.launch_aborts==1&&!counters.spi_error&&!atomic_get(&fault)&&!wd.command_committed);
   assert(r2_lora_hw_start(6,false)==-EBUSY);closed();return 0;
  }
  if(mode==55||mode==60){
   if(mode==55)stop_before_settx_callback=true;else stop_in_commit=true;
   assert(r2_lora_hw_tx(payload,n,5)==-ECANCELED);
   assert(!set_tx_commits&&!cutoff_arms&&!pins[12]&&!pins[16]&&pins[5]&&!atomic_get(&fault));closed();return 0;
  }
  if(mode==56||mode==57||mode==58||mode==62){
   if(mode==56)reject_settx=true;
   if(mode==57)fail_cs_assert=true;
   if(mode==58)fail_cs_release=true;
   if(mode==62)settx_error=-ECANCELED;
   int expected=mode==62?-ECANCELED:-EIO;
   assert(r2_lora_hw_tx(payload,n,5)==expected&&atomic_get(&fault)==expected&&wd.terminal);
   assert(!set_tx_commits&&!pins[12]&&!pins[16]&&pins[5]&&!atomic_get(&dma_inflight));closed();return 0;
  }
  if(mode==63){
   withhold_settx=true;assert(r2_lora_hw_tx(payload,n,5)==-ETIMEDOUT);
   assert(!set_tx_commits&&!cutoff_arms&&atomic_get(&dma_inflight)&&wd.terminal);
   unsigned before=submissions;uint8_t frozen[SPI_BYTES];memcpy(frozen,dma_tx,sizeof frozen);
   struct r2_lora_hw_ack ack;r2_lora_hw_stop_poll(&ack);assert(!ack.dma_retired&&!ack.capture_released);
   assert(r2_lora_hw_start(6,false)<0&&submissions==before&&!memcmp(frozen,dma_tx,sizeof frozen));
   mock_us+=100000;spi_done(&device,0,NULL);
   assert(!set_tx_commits&&!cutoff_arms&&!pins[12]&&!pins[16]&&pins[5]);closed();return 0;
  }
  if(mode==64){
   stuck_cs_release=true;assert(r2_lora_hw_tx(payload,n,5)==-EIO);
   assert(wd.terminal&&(wd.record[10]&(1u<<20))&&!set_tx_commits&&!pins[5]&&!pins[16]&&!pins[12]);
   struct r2_lora_hw_ack ack;r2_lora_hw_stop_poll(&ack);
   assert(ack.fault&&ack.dma_retired&&ack.radio_quiescent&&ack.fem_off&&ack.capture_released);
   assert(r2_lora_hw_start(6,false)==-EIO&&!pins[5]);return 0;
  }
 }
 if(mode>=45&&mode<=50){
  size_t n=mode==47||mode==48?128:80;
  if(mode==50)mock_us=UINT32_MAX-10000u;
  delay_after_settx_us=n==80?20000:30000;
  bool late=mode==46||mode==48||mode==50;
  if(late){delay_nss_us=delay_after_settx_us+1;delay_after_settx_us=0;}
  if(mode==49){delay_after_settx_us=100000;done_after_delay=true;}
  int rc=r2_lora_hw_tx(payload,n,5);
  if(late){
   assert(rc==-EINTR&&counters.launch_aborts==1&&!counters.busy_aborts&&!counters.cutoffs&&!atomic_get(&fault));
   assert(!atomic_get(&running)&&!pins[12]&&!pins[16]&&!pins[30]);
   assert(wd.serial==1&&!wd.terminal&&(wd.record[3]>>8)==R2_LORA_STAGE_LATE_LAUNCH);
   assert((wd.record[5]&255)==4&&((wd.record[5]>>14)&3)==3);
   assert(r2_lora_hw_start(6,false)==-EBUSY);closed();assert(wd.closure==15);
   assert(!r2_lora_hw_start(6,false));assert(!r2_lora_hw_tx(payload,n,7));inject(1);
  }else{assert(!rc&&!counters.launch_aborts&&atomic_get(&phase)==3);if(mode!=49)inject(1);}
  struct r2_lora_hw_event e;assert(r2_lora_hw_take(&e)==1&&e.tick==physical_tick);
  r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;
 }
 if(mode==3){assert(!r2_lora_hw_tx(payload,80,5));inject(1);mock_us+=400000;cutoff_irq(0,NULL);struct r2_lora_hw_event e;
  assert(!atomic_get(&fault)&&!counters.cutoffs); /* Latched physical DONE wins. */
  assert(r2_lora_hw_take(&e)==1&&e.kind==R2_LORA_HW_TX_DONE&&e.generation==5&&e.tick==physical_tick&&e.capture_epoch==7);
  assert(e.local_us<mock_us);r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
 if(mode==4){assert(r2_lora_hw_tx(payload,80,9)==-EBUSY);inject(2);struct r2_lora_hw_event e;
  assert(r2_lora_hw_take(&e)==1&&e.length==80&&!memcmp(e.frame,payload,80)&&e.tick==physical_tick);
  memset(payload,0,80);assert(e.frame[0]==11);assert(r2_lora_hw_take(&e)==0);assert(!r2_lora_hw_rx_rearm());
  packet_length=68;inject(2);assert(r2_lora_hw_take(&e)==1&&e.length==68);r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
 if(mode==5){inject(0x42);struct r2_lora_hw_event e;assert(r2_lora_hw_take(&e)==0);assert(counters.crc_bad==1&&atomic_get(&phase)==2);r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
 if(mode==6){packet_length=R2_LORA_HW_BYTES+1;inject(2);struct r2_lora_hw_event e;assert(r2_lora_hw_take(&e)==0&&atomic_get(&phase)==2);r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
 if(mode==7){inject(2);inject(2);struct r2_lora_hw_event e;assert(counters.overflow==1&&r2_lora_hw_take(&e)==1);r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
 if(mode==8){busy_high=1;inject(2);struct r2_lora_hw_event e;unsigned before=submissions;assert(r2_lora_hw_take(&e)==-ETIMEDOUT&&submissions==before&&counters.last_busy_op==0x12);closed();return 0;}
 if(mode==9){suppress_dma=1;inject(2);struct r2_lora_hw_event e;assert(r2_lora_hw_take(&e)==-ETIMEDOUT);uint8_t old[R2_LORA_HW_BYTES+3];memcpy(old,dma_tx,sizeof old);size_t len=tx_buffer.len;unsigned n=submissions;
  struct r2_lora_hw_ack ack;r2_lora_hw_stop_poll(&ack);assert(!ack.dma_retired&&!ack.capture_released&&ack.fem_off&&ack.radio_quiescent);
  assert(r2_lora_hw_start(6,true)<0&&r2_lora_hw_take(&e)<0);assert(r2_lora_hw_rx_rearm()<0);assert(submissions==n&&len==tx_buffer.len&&!memcmp(old,dma_tx,sizeof old));
  spi_done(&device,0,NULL);closed();assert(r2_lora_hw_start(6,true)<0);return 0;}
 if(mode==10){stop_at_spi=1;inject(2);struct r2_lora_hw_event e;assert(r2_lora_hw_take(&e)==-ECANCELED);closed();assert(!atomic_get(&fault));return 0;}
 if(mode==11){assert(!r2_lora_hw_tx(payload,80,5));cutoff_irq(0,NULL);struct r2_lora_hw_event e;assert(r2_lora_hw_take(&e)==-ETIMEDOUT&&counters.cutoffs==1&&!counters.launch_aborts);closed();return 0;}
 if(mode==14){expire_at_fem=true;assert(r2_lora_hw_tx(payload,80,5)==-EINTR);assert(set_tx_commands==1&&!set_tx_commits&&!pins[12]&&!pins[16]&&!pins[30]&&!atomic_get(&running));assert(counters.launch_aborts==1&&!counters.cutoffs&&!atomic_get(&fault));closed();
  assert(!r2_lora_hw_start(6,false));assert(!r2_lora_hw_tx(payload,80,7));inject(1);struct r2_lora_hw_event e;assert(r2_lora_hw_take(&e)==1&&e.generation==7);r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
 if(mode==15){delay_before_fem=true;uint64_t until=mock_us+451000;
  assert(r2_lora_hw_tx_before(payload,128,5,until)==-EAGAIN);
  assert(!set_tx_commands&&!pins[12]&&atomic_get(&phase)==1&&!atomic_get(&fault)&&atomic_get(&running));
  delay_before_fem=false;assert(!r2_lora_hw_tx_before(payload,80,6,mock_us+361000));
  assert(last_budget==360000&&set_tx_commands==1);inject(1);struct r2_lora_hw_event e;assert(r2_lora_hw_take(&e)==1);
  r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
 if(mode==16){assert(!r2_lora_hw_tx_before(payload,128,5,mock_us+451000));assert(last_budget==450000&&set_tx_commands==1);
  inject(1);mock_us+=500000;cutoff_irq(0,NULL);struct r2_lora_hw_event e;
  assert(!atomic_get(&fault)&&!counters.cutoffs&&r2_lora_hw_take(&e)==1&&e.tick==physical_tick);
  r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
 if(mode==17||mode==20){size_t n=mode==17?80:128;uint32_t budget=r2_lora_hw_budget_us(n);
  assert(r2_lora_hw_tx_before(payload,n,5,mock_us+budget+999)==-EAGAIN);
  assert(!set_tx_commands&&!pins[12]&&!atomic_get(&fault)&&atomic_get(&phase)==1);
  assert(!r2_lora_hw_tx_before(payload,n,6,mock_us+budget+1000));assert(last_budget==budget);
  inject(1);struct r2_lora_hw_event e;assert(r2_lora_hw_take(&e)==1);r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
 if(mode==18){packet_length=128;inject(2);struct r2_lora_hw_event e;
  assert(r2_lora_hw_take(&e)==1&&e.length==128&&!memcmp(e.frame,payload,128)&&e.tick==physical_tick);
  memset(payload,0,sizeof payload);assert(e.frame[127]==(uint8_t)(127+11));
  assert(!r2_lora_hw_rx_rearm());packet_length=0;inject(2);assert(r2_lora_hw_take(&e)==0);
  r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
 if(mode==19){expire_at_fem=true;assert(r2_lora_hw_tx(payload,128,5)==-EINTR);
  assert(last_budget==450000&&set_tx_commands==1&&!set_tx_commits&&!pins[12]&&!pins[16]&&!pins[30]&&!atomic_get(&running));
  assert(counters.launch_aborts==1&&!counters.cutoffs&&!atomic_get(&fault));closed();return 0;}
 if(mode==21){assert(!r2_lora_hw_budget_us(0)&&!r2_lora_hw_budget_us(129));unsigned before=submissions;
  assert(r2_lora_hw_tx_before(payload,0,5,UINT64_MAX)==-EINVAL&&r2_lora_hw_tx_before(payload,129,5,UINT64_MAX)==-EINVAL);
  assert(submissions==before&&!set_tx_commands&&!pins[12]);assert(!r2_lora_hw_tx_before(payload,128,5,UINT64_MAX));
  inject(1);struct r2_lora_hw_event e;assert(r2_lora_hw_take(&e)==1);r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
 if(mode==22){stop_at_spi=1;assert(r2_lora_hw_tx_before(payload,128,5,mock_us+451000)==-ECANCELED);
  assert(!set_tx_commands&&!pins[12]&&!atomic_get(&fault));closed();return 0;}
 if(mode==23){spi_eagain_payload=true;assert(r2_lora_hw_tx_before(payload,128,5,mock_us+451000)==-EIO);
  assert(atomic_get(&fault)==-EAGAIN&&counters.spi_error==1&&!set_tx_commands&&!pins[12]&&!atomic_get(&running));closed();return 0;}
 if(mode==24||mode==25){assert(!r2_lora_hw_tx(payload,128,5));
  /* The physical edge/CC4/FEM inhibition happened before BLE delayed both
   * callbacks. The cutoff ISR runs before the ordinary DIO callback. */
  irq_flags=mode==24?1:0x200;pins[21]=1;pins[12]=0;mock_us+=6000000;cutoff_irq(0,NULL);
  assert(atomic_get(&latched)&&!atomic_get(&fault)&&!counters.cutoffs);
  dio_irq(&device,&dio_callback,BIT(21));assert(!counters.overflow);struct r2_lora_hw_event e;
  if(mode==24)assert(r2_lora_hw_take(&e)==1&&e.tick==physical_tick&&e.capture_epoch==7&&counters.tx_done==1);
  else assert(r2_lora_hw_take(&e)==-EIO&&!counters.tx_done&&atomic_get(&fault));
  r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
 if(mode==26){invalid_capture=true;inject(2);struct r2_lora_hw_event e;
  assert(!atomic_get(&fault)&&r2_lora_hw_take(&e)==1&&e.kind==R2_LORA_HW_RX_DONE&&!e.tick&&!e.capture_epoch&&counters.invalid_capture==1);
  assert(!r2_lora_hw_rx_rearm());invalid_capture=false;inject(2);
  assert(r2_lora_hw_take(&e)==1&&e.tick==physical_tick&&e.capture_epoch==7);r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
 if(mode==27){assert(!r2_lora_hw_tx(payload,80,5));invalid_capture=true;inject(1);struct r2_lora_hw_event e;
  assert(!atomic_get(&fault)&&r2_lora_hw_take(&e)==1&&e.kind==R2_LORA_HW_TX_DONE&&!e.tick&&!e.capture_epoch&&counters.invalid_capture==1);
  invalid_capture=false;assert(!r2_lora_hw_tx(payload,80,6));inject(1);
  assert(r2_lora_hw_take(&e)==1&&e.tick==physical_tick&&e.capture_epoch==7);r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
 if(mode==28){abort_in_settx=true;assert(r2_lora_hw_tx(payload,80,5)==-ETIMEDOUT);
  assert(set_tx_commands==1&&set_tx_commits==1&&!counters.launch_aborts&&counters.cutoffs==1&&atomic_get(&fault)==-ETIMEDOUT&&!atomic_get(&dma_inflight)&&!atomic_get(&running));
  assert(!pins[12]&&!pins[16]&&!pins[30]);closed();assert(r2_lora_hw_start(6,false)==-ETIMEDOUT);return 0;}
 if(mode==29){done_in_settx=true;assert(!r2_lora_hw_tx(payload,80,5));struct r2_lora_hw_event e;
  assert(set_tx_commands==1&&!counters.launch_aborts&&!counters.cutoffs&&!atomic_get(&fault));
  assert(r2_lora_hw_take(&e)==1&&e.kind==R2_LORA_HW_TX_DONE&&e.tick==physical_tick);r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
 if(mode==30){abort_in_settx=true;settx_error=-EIO;assert(r2_lora_hw_tx(payload,80,5)==-EIO);
  assert(!set_tx_commits&&!counters.launch_aborts&&counters.spi_error==1&&atomic_get(&fault)==-EIO);closed();assert(r2_lora_hw_start(6,false)==-EIO);return 0;}
 if(mode==31){abort_in_settx=withhold_settx=true;assert(r2_lora_hw_tx(payload,80,5)==-ETIMEDOUT);
  assert(!set_tx_commits&&!counters.launch_aborts&&counters.spi_error==1&&atomic_get(&fault)==-ETIMEDOUT&&atomic_get(&dma_inflight));
  struct r2_lora_hw_ack ack;r2_lora_hw_stop_poll(&ack);assert(!ack.dma_retired&&!ack.capture_released&&ack.fem_off&&ack.radio_quiescent);assert(r2_lora_hw_start(6,false)<0);
  spi_done(&device,0,NULL);closed();assert(r2_lora_hw_start(6,false)==-ETIMEDOUT);return 0;}
 if(mode==32){abort_at_commit=true;assert(r2_lora_hw_tx(payload,80,5)==-ETIMEDOUT);
  assert(set_tx_commands==1&&set_tx_commits==1&&!counters.launch_aborts&&counters.cutoffs==1&&atomic_get(&fault)==-ETIMEDOUT);closed();return 0;}
 if(mode==33){expire_after_commit=true;assert(!r2_lora_hw_tx(payload,80,5));struct r2_lora_hw_event e;
  assert(set_tx_commands==1&&!counters.launch_aborts&&counters.cutoffs==1&&atomic_get(&fault)==-ETIMEDOUT);assert(r2_lora_hw_take(&e)==-ETIMEDOUT);closed();return 0;}
 if(mode==34){busy_on_settx=true;assert(r2_lora_hw_tx(payload,80,5)==-EINTR);
  assert(set_tx_commands==1&&counters.launch_aborts==1&&counters.busy_aborts==1&&counters.last_busy_op==0x83&&!counters.cutoffs&&!counters.spi_error&&!atomic_get(&fault));
  assert(!pins[12]&&!pins[16]&&!pins[30]&&!atomic_get(&running));closed();busy_high=0;assert(!r2_lora_hw_start(6,false));r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
 if(mode==35){
  for(unsigned i=0;i<3;i++){
   busy_at_fem=true;assert(r2_lora_hw_tx(payload,80,5+i*2)==-EINTR);assert(!set_tx_commands&&counters.busy_aborts==i+1&&counters.launch_aborts==i+1&&!atomic_get(&fault));
   assert(r2_lora_hw_start(6+i*2,false)==-EBUSY);closed();busy_high=0;assert(!r2_lora_hw_start(6+i*2,false));
  }
  counters.busy_aborts=UINT16_MAX;counters.launch_aborts=UINT32_MAX;busy_at_fem=true;assert(r2_lora_hw_tx(payload,80,20)==-EINTR);assert(counters.busy_aborts==UINT16_MAX&&counters.launch_aborts==UINT32_MAX);closed();return 0;}
 if(mode==36){busy_high=1;assert(r2_lora_hw_tx(payload,80,5)==-ETIMEDOUT);
  assert(!set_tx_commands&&!counters.busy_aborts&&!counters.launch_aborts&&counters.last_busy_op==0x80&&atomic_get(&fault)==-ETIMEDOUT);closed();return 0;}
 if(mode==37){busy_at_fem=ready_at_busy_deadline=true;assert(!r2_lora_hw_tx(payload,128,5));
  assert(set_tx_commands==1&&!counters.busy_aborts&&!counters.launch_aborts&&!counters.last_busy_op&&!atomic_get(&fault));inject(1);struct r2_lora_hw_event e;assert(r2_lora_hw_take(&e)==1);r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
 if(mode==38){busy_at_fem=cutoff_at_busy_deadline=true;assert(r2_lora_hw_tx(payload,80,5)==-EINTR);
  assert(!set_tx_commands&&counters.launch_aborts==1&&!counters.busy_aborts&&!counters.cutoffs&&!atomic_get(&fault));closed();return 0;}
 if(mode==39){settx_error=-ETIMEDOUT;busy_on_settx=true;assert(r2_lora_hw_tx(payload,80,5)==-ETIMEDOUT);
  assert(set_tx_commands==1&&!counters.busy_aborts&&!counters.launch_aborts&&counters.spi_error==1&&atomic_get(&fault)==-ETIMEDOUT);closed();return 0;}
 if(mode==40){busy_at_fem=error_at_busy_deadline=true;assert(r2_lora_hw_tx(payload,80,5)==-EIO);
  assert(!set_tx_commands&&!counters.busy_aborts&&!counters.launch_aborts&&!counters.last_busy_op&&atomic_get(&fault)==-EIO);closed();return 0;}
 if(mode==41){
  suppress_dma=1;assert(r2_lora_hw_tx(payload,80,5)==-ETIMEDOUT);
  assert(wd.terminal&&wd.serial==1&&wd.record[0]==R2_LORA_FAULT_MAGIC);
  assert((int32_t)wd.record[1]==-ETIMEDOUT&&(wd.record[3]>>8)==R2_LORA_STAGE_DMA&&(wd.record[3]&255)==0x80);
  assert(wd.record[5]&(1u<<9));uint32_t original[16];memcpy(original,wd.record,64);
  struct r2_lora_hw_ack ack;r2_lora_hw_stop_poll(&ack);assert(wd.closure==22&&!ack.dma_retired&&!ack.capture_released);
  r2_lora_hw_watchdog_trip(-EIO);assert(!memcmp(original,wd.record,64)&&wd.coalesced);
  spi_done(&device,0,NULL);closed();assert(wd.closure==31&&!memcmp(original,wd.record,64));return 0;
 }
 if(mode==42){
  assert(!r2_lora_hw_tx(payload,80,5));unsigned before=submissions;
  r2_lora_hw_watchdog_trip(-ETIMEDOUT);
  assert(wd.terminal&&submissions==before&&wd.record[6]==5&&(wd.record[5]&255)==3);
  assert((wd.record[5]&(1u<<12))&&!atomic_get(&running)&&!pins[12]&&!pins[16]);closed();assert(wd.closure==31);
  assert(r2_lora_hw_start(6,false)==-ETIMEDOUT);return 0;
 }
 if(mode==43){
  busy_on_settx=true;assert(r2_lora_hw_tx(payload,80,5)==-EINTR);
  assert(!wd.terminal&&wd.serial==1&&(wd.record[3]&255)==0x83&&(wd.record[10]&(1u<<16)));
  uint32_t original[16];memcpy(original,wd.record,64);closed();busy_high=0;assert(!r2_lora_hw_start(6,false));
  busy_at_fem=true;assert(r2_lora_hw_tx(payload,80,7)==-EINTR);assert(wd.serial==1&&wd.coalesced&&!memcmp(original,wd.record,64));closed();
  r2_lora_hw_watchdog_trip(-EIO);assert(wd.serial==2&&wd.terminal&&(int32_t)wd.record[1]==-EIO);return 0;
 }
 if(mode==13){r2_lora_hw_stop_begin(mock_us+200000);closed();pins[21]=1;stuck_dio=true;assert(r2_lora_hw_start(6,true)==-EIO);assert(!pins[12]&&!pins[30]&&!pins[16]);closed();return 0;}
 if(mode==12){r2_lora_hw_stop_begin(mock_us+200000);closed();assert(!r2_lora_hw_start(6,true));assert(attach_count==2&&detach_count==1);r2_lora_hw_stop_begin(mock_us+200000);closed();return 0;}
 assert(!"unknown mode");
}
