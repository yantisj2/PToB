/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Jonathan Yantis.
 * Virtual-time behavioural model for offline reader tests. It is not a
 * hardware measurement: latencies, rates and jitter are invented constants
 * chosen to exercise wrap, loss and bracket logic against a known truth.
 *
 * Environment: PTOB_FAKE_TRUTH=path (JSON lines of true event times),
 * PTOB_FAKE_DROP_MARK=n, PTOB_FAKE_LATE_MARK=n, PTOB_FAKE_SKIP_PULSE=n,
 * PTOB_FAKE_FAIL_GET=n, PTOB_FAKE_SLOW_REPLY=n (zero-based indices; unset
 * disables each), PTOB_FAKE_NO_DIRECT=1 (host stores never reach the FIFO),
 * PTOB_FAKE_JMP_GPIO=pin (expected input selected by the PPS state machine).
 */
#define PTOB_FAKE_IMPL
#include "fake_pio.h"
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RAW0 INT64_C(54836929463240)
#define RT_OFFSET INT64_C(1793680546222815000)
#define RT_PPM 7.2       /* CLOCK_REALTIME rate relative to MONOTONIC_RAW */
#define PIO_PPM (-49.03) /* PIO clock rate relative to MONOTONIC_RAW */
#define IRQ_NS 5000      /* modelled kernel timestamp delay */
#define DEPTH 8

static int64_t vraw=RAW0;
static uint32_t lcg=12345;
static FILE *truth;
static int enabled,claimed;
static double t_enable;
static double stop_cycles=-1;
static uint32_t fifo[2][DEPTH];static int level[2];
static uint32_t late_word;static int64_t late_ready;static int late_pending;
static uint32_t isr[2];
static uint64_t y_events;
static long pulse_index,mark_index,get_index,kernel_sequence=4100;
static char assertion[96];

static uint32_t noise(uint32_t span){lcg=lcg*1664525u+1013904223u;return (lcg>>8)%span;}
static long option(const char *name){const char *v=getenv(name);return v?strtol(v,NULL,10):-1;}
/* Epoch nanoseconds exceed 2^53: keep them in integers and only the small
 * elapsed term in floating point. */
static int64_t rt_ns(int64_t raw){return raw+RT_OFFSET+(int64_t)floor((double)(raw-RAW0)*RT_PPM*1e-6);}
static double cycles_at(double raw){return (raw-t_enable)*0.2*(1+PIO_PPM*1e-6);}
static double raw_of_cycle(double cycle){return t_enable+cycle/(0.2*(1+PIO_PPM*1e-6));}
static void push(int sm,uint32_t word){if(level[sm]<DEPTH)fifo[sm][level[sm]++]=word;}
static int64_t event_tick(double cycle){double n=ceil((cycle-1)/8);return n<0?0:(int64_t)n;}
static uint32_t x_of(int64_t tick){return (uint32_t)(UINT32_MAX-(uint32_t)(tick&0xffffffff)-1u);}

/* Pulse k rises when CLOCK_REALTIME reads a whole second plus small jitter. */
static double pulse_raw(long k,int64_t *second,double *jitter) {
    static int64_t first;
    if(!first)first=rt_ns((int64_t)t_enable)/1000000000+1;
    uint32_t saved=lcg;lcg=(uint32_t)(k*2654435761u+7u);*jitter=(double)noise(121)-60;lcg=saved;
    *second=first+k;
    double elapsed_rt=(double)(*second*INT64_C(1000000000)-RAW0-RT_OFFSET)+*jitter;
    return (double)RAW0+elapsed_rt/(1+RT_PPM*1e-6);
}
#define LINK_NS 480   /* one-way link latency of a direct register access */
static uint32_t direct_token;static int64_t direct_arrive;static int direct_pending;
static long direct_index;
static void generate(void) {
    if(late_pending&&vraw>=late_ready){push(1,late_word);late_pending=0;}
    if(direct_pending&&vraw>=direct_arrive+(direct_index==option("PTOB_FAKE_SLOW_REPLY")?2000:65)) {
        /* The store reached the FIFO at direct_arrive; the reply follows 13 cycles later. */
        int64_t tick=event_tick(cycles_at((double)direct_arrive));uint32_t x=x_of(tick);
        if(truth)fprintf(truth,"{\"dmark\":%ld,\"raw_ns\":%.3f,\"tick\":%lld,\"arrive_ns\":%lld}\n",direct_index++,
                         raw_of_cycle((double)(8*tick+1)),(long long)tick,(long long)direct_arrive);
        if(enabled&&direct_token!=x)push(1,x);
        direct_pending=0;
    }
    if(!enabled)return;
    for(;;) {
        int64_t second;double jitter,rise=pulse_raw(pulse_index,&second,&jitter);
        if(rise>(double)vraw)return;
        long k=pulse_index++;
        if(k==option("PTOB_FAKE_SKIP_PULSE"))continue;
        double cycle=cycles_at(rise);int64_t tick=event_tick(cycle);
        int dropped=level[0]>=DEPTH;
        push(0,x_of(tick));y_events++;
        int64_t stamp=second*INT64_C(1000000000)+(int64_t)llround(jitter)+IRQ_NS+noise(1500);
        snprintf(assertion,sizeof assertion,"%lld.%09lld#%ld\n",(long long)(stamp/1000000000),
                 (long long)(stamp%1000000000),++kernel_sequence);
        if(truth)fprintf(truth,"{\"pulse\":%ld,\"raw_ns\":%.3f,\"rt_ns\":%lld,\"rt_frac_ns\":%.3f,\"tick\":%lld,"
                         "\"kernel_ns\":%lld,\"dropped\":%s}\n",k,rise,(long long)(second*INT64_C(1000000000)),
                         jitter,(long long)tick,(long long)stamp,dropped?"true":"false");
    }
}
static void advance(int64_t ns){vraw+=ns;generate();}

void fake_fifo_write(int sm,uint32_t value) {
    (void)sm;advance(2);
    if(option("PTOB_FAKE_NO_DIRECT")==1)return;
    /* A store is posted: it reaches the device a little ahead of the load behind it. */
    direct_token=value;direct_arrive=vraw+LINK_NS-100;direct_pending=1;
}
uint32_t fake_fifo_read(int sm) {
    advance(LINK_NS);uint32_t value=0;
    if(level[sm]){value=fifo[sm][0];memmove(fifo[sm],fifo[sm]+1,sizeof(uint32_t)*(size_t)--level[sm]);}
    advance(LINK_NS);return value;
}
int fake_open(const char *path) {
    advance(2000);
    if(!strcmp(path,"/dev/pio0")) {
        const char *name=getenv("PTOB_FAKE_TRUTH");
        if(name&&!truth)truth=fopen(name,"w");
        if(!assertion[0])snprintf(assertion,sizeof assertion,"%lld.%09d#%ld\n",
                                  (long long)(rt_ns(vraw)/1000000000-1),5300,kernel_sequence);
        return 1000;
    }
    return 1001;
}
int fake_close(int fd) {
    if(fd==1000&&truth){fprintf(truth,"{\"closed\":true,\"enabled\":%s}\n",enabled?"true":"false");fclose(truth);truth=NULL;}
    return 0;
}
ssize_t fake_read(int fd,void *buffer,size_t size) {
    advance(3000);
    if(fd!=1001){errno=EBADF;return -1;}
    size_t n=strlen(assertion);if(n>size)n=size;
    memcpy(buffer,assertion,n);return (ssize_t)n;
}
int fake_clock_gettime(clockid_t clock,struct timespec *out) {
    advance(25);
    int64_t value=clock==CLOCK_REALTIME?rt_ns(vraw):vraw;
    out->tv_sec=(time_t)(value/1000000000);out->tv_nsec=(long)(value%1000000000);return 0;
}
int fake_nanosleep(const struct timespec *request,struct timespec *remaining) {
    (void)remaining;advance((int64_t)request->tv_sec*1000000000+request->tv_nsec+noise(50000));return 0;
}
int fake_ioctl(int fd,int request,void *arg) {
    if(fd!=1000){errno=EBADF;return -1;}
    int64_t latency=9000+noise(2000),before=latency*6/10;
    advance(before);int result=0;
    switch(request) {
    case PIO_IOC_SM_CLAIM:result=claimed++;break;
    case PIO_IOC_ADD_PROGRAM:result=0;break;
    case PIO_IOC_SM_INIT: {
        struct rp1_pio_sm_init_args *init=arg;
        long expected=option("PTOB_FAKE_JMP_GPIO");
        if(init->initial_pc==8&&expected>=0&&((init->config.execctrl>>24)&31u)!=(unsigned long)expected) {
            errno=EINVAL;return -1;
        }
        break;
    }
    case PIO_IOC_SM_ENABLE_SYNC:enabled=1;t_enable=(double)vraw;break;
    case PIO_IOC_SM_SET_ENABLED:
        if(!((struct rp1_pio_sm_set_enabled_args *)arg)->enable&&enabled){
            enabled=0;stop_cycles=floor(cycles_at((double)vraw));
            if(truth)fprintf(truth,"{\"disabled\":true}\n");
        }
        break;
    case PIO_IOC_SM_EXEC: {
        struct rp1_pio_sm_exec_args *a=arg;
        uint32_t x=stop_cycles<0?UINT32_MAX:x_of((int64_t)floor(stop_cycles/8));
        if(a->instr==0xa0c1)isr[a->sm]=x;
        else if(a->instr==0xa0c2)isr[a->sm]=(uint32_t)(UINT32_MAX-y_events);
        else if(a->instr==0x8000)push(a->sm,isr[a->sm]);
        break;
    }
    case PIO_IOC_SM_PUT: {
        struct rp1_pio_sm_put_args *a=arg;long index=mark_index++;
        int64_t tick=event_tick(cycles_at((double)vraw));uint32_t x=x_of(tick);
        int answered=a->data!=x&&index!=option("PTOB_FAKE_DROP_MARK");
        if(truth)fprintf(truth,"{\"mark\":%ld,\"raw_ns\":%.3f,\"tick\":%lld,\"answered\":%s}\n",index,
                         raw_of_cycle((double)(8*tick+1)),(long long)tick,answered?"true":"false");
        if(!answered)break;
        if(index==option("PTOB_FAKE_LATE_MARK")){late_word=x;late_ready=vraw+300000000;late_pending=1;}
        else push(1,x);
        break;
    }
    case PIO_IOC_SM_GET: {
        struct rp1_pio_sm_get_args *a=arg;
        if(get_index++==option("PTOB_FAKE_FAIL_GET")){errno=EIO;result=-1;break;}
        if(!level[a->sm]){errno=EAGAIN;result=-1;break;}
        a->data=fifo[a->sm][0];memmove(fifo[a->sm],fifo[a->sm]+1,sizeof(uint32_t)*(size_t)--level[a->sm]);
        break;
    }
    case PIO_IOC_SM_FIFO_STATE: {
        struct rp1_pio_sm_fifo_state_args *a=arg;
        a->level=(uint16_t)level[a->sm];a->empty=!level[a->sm];a->full=level[a->sm]>=DEPTH;break;
    }
    default:errno=ENOTTY;result=-1;
    }
    advance(latency-before);return result;
}
