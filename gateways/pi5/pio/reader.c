/* SPDX-License-Identifier: MIT
 * Copyright (c) 2026 Jonathan Yantis.
 * Input-only RP1 PIO PPS/marker reader for long shadow captures.
 *
 * Streams one JSON record per line: PIO edge counters, host marker brackets
 * and the kernel's cached PPS assertion. Nothing is bounded by array size and
 * the 32-bit counter may wrap; consumers extend labels with host time.
 * No GPIO mux/direction/pull/output, clock adjustment, IRQ or PPS-driver
 * change. Closing the device releases this client's state machines/program.
 *
 * A marker asks the PIO for its counter while the host reads its clocks.
 * Direct markers are the primary kind: with FIFO_ADDRESS_HEX the host stores
 * the token into the query machine's TX FIFO register through /dev/mem and
 * loads the reply from its RX FIFO register, so the bracket holds two register
 * accesses and no firmware call. A staged probe first confirms through the
 * firmware that a host store reaches the FIFO and a host load pops it, and
 * every direct marker is checked the same way afterwards. Without the address,
 * or if the probe fails, markers go through the firmware interface alone; in
 * direct mode one firmware marker in ten remains as a cross-check.
 *
 * usage: reader SECONDS MARKER_MS PPS_ASSERT_PATH|- [FIFO_ADDRESS_HEX]
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <time.h>
#include <unistd.h>
#ifdef PTOB_PIO_FAKE
#include "fake_pio.h" /* offline host model; never part of a target build */
#else
#include <misc/rp1_pio_if.h>
#endif

static const uint16_t code[22]={
    0x0041,0x00c4,0x0500,0xa042,0xa0c1,0x8000,0x0087,0x0208,
    0x0049,0x00cc,0x0500,0xa042,0x0508,
    0x004e,0x8080,0xa047,0x00b3,0x030d,0xa042,0xa0c1,0x8000,0x010d
};
/* PPS machine: start 8 (wait for an existing high pulse to end), wrap 0..12.
 * Query machine: start 13, wrap 13..21. PULL NOBLOCK copies X when TX is
 * empty, so a host token equal to X would be unanswered: the token is the
 * last seen X with its top bit flipped, half a counter range (85.9 s) away.
 * Both decrement X once per exactly eight cycles on every branch, including
 * the wrap from zero, and sample their event at cycle 1 of that loop.
 * Event cycle = 8*((UINT32_MAX-X-1) mod 2^32 + 2^32*wraps)+1; 40 ns per tick
 * at the nominal 200 MHz. PPS Y counts every sampled edge, pushed or not. */

static int fd=-1;
static int direct_ok;
static uint64_t n_direct,n_direct_late;
#ifdef PTOB_PIO_FAKE
#define FIFO_TX(sm,v) fake_fifo_write(sm,v)
#define FIFO_RX(sm) fake_fifo_read(sm)
static int map_direct(unsigned long long address){(void)address;return 0;}
#else
static volatile uint32_t *fifo;   /* TXF0..3 at words 0..3, RXF0..3 at 4..7 */
/* Both registers are in one device block, so the store and the load reach
 * the bus in program order. PTOB_DIRECT_BARRIER adds a DSB after the store. */
#if PTOB_DIRECT_BARRIER
#define FIFO_TX(sm,v) do{fifo[(sm)]=(v);__asm__ volatile("dsb sy");}while(0)
#else
#define FIFO_TX(sm,v) do{fifo[(sm)]=(v);}while(0)
#endif
#define FIFO_RX(sm) (fifo[4+(sm)])
static int map_direct(unsigned long long address) {
    long page=sysconf(_SC_PAGESIZE);
    int mem=open("/dev/mem",O_RDWR|O_SYNC|O_CLOEXEC);if(mem<0)return -1;
    void *base=mmap(NULL,(size_t)page,PROT_READ|PROT_WRITE,MAP_SHARED,mem,(off_t)(address&~(unsigned long long)(page-1)));
    close(mem);if(base==MAP_FAILED)return -1;
    fifo=(volatile uint32_t *)((char *)base+(address&(unsigned long long)(page-1)));
    return 0;
}
#endif
static const char *where="start";
static uint32_t last_x=UINT32_MAX;
static uint64_t n_edges,n_marks,n_misses,n_orphans,n_floods,n_kpps;
static char last_assert[96];
static int have_assert,assert_error_reported;

static int64_t stamp(clockid_t clock) {
    struct timespec t;clock_gettime(clock,&t);
    return (int64_t)t.tv_sec*1000000000+t.tv_nsec;
}
static int64_t raw(void){return stamp(CLOCK_MONOTONIC_RAW);}
static int64_t rt(void){return stamp(CLOCK_REALTIME);}
/* Keep the raw bounds of every PHC read, including failed reads. */
static int phc_fd=-1;
struct anchor {int64_t before,ns,after;int error;};
static struct anchor anchor(void) {
    struct anchor a={0};
#ifndef PTOB_PIO_FAKE
    if(phc_fd>=0) {
        struct timespec ts;
        clockid_t id=(clockid_t)((~(unsigned)phc_fd<<3)|3u);
        a.before=raw();
        if(clock_gettime(id,&ts))a.error=errno;
        else a.ns=(int64_t)ts.tv_sec*1000000000+ts.tv_nsec;
        a.after=raw();
    }
#endif
    return a;
}
static void emit_anchor(char suffix,struct anchor a) {
    if(phc_fd>=0)
        printf(",\"phc%c\":[%" PRId64 ",%" PRId64 ",%" PRId64 ",%d]",suffix,a.before,a.ns,a.after,a.error);
}
static int get_word(int sm,uint32_t *word) {
    struct rp1_pio_sm_get_args a={.sm=sm,.blocking=0};
    if(ioctl(fd,PIO_IOC_SM_GET,&a)<0)return -1;
    *word=a.data;return 0;
}
static int rx_empty(int sm) {
    struct rp1_pio_sm_fifo_state_args a={.sm=sm,.tx=0};
    if(ioctl(fd,PIO_IOC_SM_FIFO_STATE,&a)<0)return -1;
    return a.empty?1:0;
}
static int drain_pps(int sm) {
    where="drain";
    for(unsigned int n=0;n<64;n++) {
        int e=rx_empty(sm);if(e<0)return -1;if(e)return 0;
        uint32_t x;if(get_word(sm,&x)<0)return -1;
        printf("{\"t\":\"edge\",\"x\":%" PRIu32 ",\"raw_ns\":%" PRId64 "}\n",x,raw());
        last_x=x;n_edges++;
    }
    /* A noisy input can refill the FIFO; record it and keep the capture. */
    printf("{\"t\":\"flood\",\"raw_ns\":%" PRId64 "}\n",raw());n_floods++;
    return 0;
}
static int drain_orphans(int sm) {
    for(unsigned int n=0;n<16;n++) {
        int e=rx_empty(sm);if(e<0)return -1;if(e)return 0;
        uint32_t x;if(get_word(sm,&x)<0)return -1;
        printf("{\"t\":\"orphan\",\"x\":%" PRIu32 ",\"raw_ns\":%" PRId64 "}\n",x,raw());
        n_orphans++;
    }
    errno=EPROTO;return -1;
}
static int request_mark(int sm) {
    where="mark";
    if(drain_orphans(sm)<0)return -1; /* a reply later than its timeout */
    uint32_t token=last_x^UINT32_C(0x80000000),x;
    struct rp1_pio_sm_put_args put={.sm=sm,.blocking=0,.data=token};
    struct anchor a=anchor();
    int64_t rt0=rt(),raw0=raw();
    if(ioctl(fd,PIO_IOC_SM_PUT,&put)<0)return -1;
    /* The token was consumed before the firmware call returned. */
    int64_t rawp=raw(),rtp=rt();
    struct anchor p=anchor();
    for(;;) {
        int e=rx_empty(sm);if(e<0)return -1;
        if(!e)break;
        int64_t waited=raw();
        if(waited-raw0>200000000) {
            printf("{\"t\":\"miss\",\"token\":%" PRIu32 ",\"rt0\":%" PRId64 ",\"raw0\":%" PRId64
                   ",\"rawp\":%" PRId64 ",\"rtp\":%" PRId64 ",\"raw_timeout\":%" PRId64,
                   token,rt0,raw0,rawp,rtp,waited);
            emit_anchor('0',a);emit_anchor('p',p);puts("}");
            n_misses++;return 0;
        }
    }
    if(get_word(sm,&x)<0)return -1;
    int64_t raw1=raw(),rt1=rt();
    struct anchor b=anchor();
    printf("{\"t\":\"mark\",\"via\":\"mailbox\",\"x\":%" PRIu32 ",\"token\":%" PRIu32 ",\"rt0\":%" PRId64 ",\"raw0\":%" PRId64
           ",\"rawp\":%" PRId64 ",\"rtp\":%" PRId64 ",\"raw1\":%" PRId64 ",\"rt1\":%" PRId64,
           x,token,rt0,raw0,rawp,rtp,raw1,rt1);
    emit_anchor('0',a);emit_anchor('p',p);emit_anchor('1',b);puts("}");
    last_x=x;n_marks++;
    return 0;
}
static void nap(long ns){struct timespec pause={.tv_nsec=ns};nanosleep(&pause,NULL);}
/* Staged check, one access at a time, each confirmed through the firmware. */
static int direct_probe(int sm) {
    where="direct_probe";
    if(drain_orphans(sm)<0)return -1;
    uint32_t empty_read=FIFO_RX(sm),via_mailbox=0,direct=0,left=0;
    int empty_after=rx_empty(sm);if(empty_after<0)return -1;
    if(!empty_after&&drain_orphans(sm)<0)return -1;
    int wrote=0,popped=0;
    FIFO_TX(sm,last_x^UINT32_C(0x80000000));nap(2000000);
    int e=rx_empty(sm);if(e<0)return -1;
    if(!e){wrote=1;if(get_word(sm,&via_mailbox)<0)return -1;last_x=via_mailbox;}
    if(wrote) {
        FIFO_TX(sm,last_x^UINT32_C(0x80000000));nap(2000000);
        direct=FIFO_RX(sm);
        e=rx_empty(sm);if(e<0)return -1;
        popped=e;
        if(!e){if(get_word(sm,&left)<0)return -1;last_x=left;}
    }
    direct_ok=wrote&&popped;
    printf("{\"t\":\"direct_probe\",\"raw_ns\":%" PRId64 ",\"empty_read\":%" PRIu32 ",\"empty_after_empty_read\":%s,"
           "\"store_reaches_fifo\":%s,\"reply_via_mailbox\":%" PRIu32 ",\"direct_read\":%" PRIu32 ",\"load_pops\":%s,"
           "\"left_in_fifo\":%" PRIu32 ",\"direct_ok\":%s}\n",
           raw(),empty_read,empty_after?"true":"false",wrote?"true":"false",via_mailbox,direct,popped?"true":"false",left,
           direct_ok?"true":"false");
    return 0;
}
static int direct_mark(int sm) {
    where="direct_mark";
    if(drain_orphans(sm)<0)return -1;
    uint32_t token=last_x^UINT32_C(0x80000000),x,late=0;
    int64_t rt0=rt(),raw0=raw();
    FIFO_TX(sm,token);
    x=FIFO_RX(sm);
    /* The reply was read back, so the token was consumed before this stamp. */
    int64_t raw1=raw(),rt1=rt();
    /* A load that beat the reply leaves the reply queued: fetch and flag it. */
    nap(1000000);
    int e=rx_empty(sm);if(e<0)return -1;
    if(!e&&get_word(sm,&late)<0)return -1;
    printf("{\"t\":\"mark\",\"via\":\"direct\",\"x\":%" PRIu32 ",\"token\":%" PRIu32 ",\"rt0\":%" PRId64 ",\"raw0\":%" PRId64
           ",\"rawp\":%" PRId64 ",\"rtp\":%" PRId64 ",\"raw1\":%" PRId64 ",\"rt1\":%" PRId64
           ",\"popped\":%s,\"direct_x\":%" PRIu32 "}\n",
           e?x:late,token,rt0,raw0,raw1,rt1,raw1,rt1,e?"true":"false",x);
    last_x=e?x:late;n_direct++;if(!e)n_direct_late++;
    return 0;
}
static void poll_assert(const char *path) {
    char text[96];
    int f=open(path,O_RDONLY|O_CLOEXEC);
    ssize_t n=f<0?-1:read(f,text,sizeof text-1);
    if(f>=0)close(f);
    int64_t seen=raw();
    if(n>0&&text[n-1]=='\n')n--;
    int valid=n>0;
    for(ssize_t i=0;valid&&i<n;i++)
        valid=(text[i]>='0'&&text[i]<='9')||text[i]=='.'||text[i]=='#';
    if(!valid) {
        if(!assert_error_reported)
            printf("{\"t\":\"kpps_error\",\"raw_ns\":%" PRId64 "}\n",seen);
        assert_error_reported=1;return;
    }
    text[n]=0;assert_error_reported=0;
    if(have_assert&&!strcmp(text,last_assert))return;
    /* The first cached assertion predates the capture: a seed, not an edge. */
    printf("{\"t\":\"kpps\",\"assert\":\"%s\",\"raw_ns\":%" PRId64 ",\"seed\":%s}\n",
           text,seen,have_assert?"false":"true");
    memcpy(last_assert,text,(size_t)n+1);have_assert=1;n_kpps++;
}
static int reg(int sm,uint16_t instruction,uint32_t *value) {
    struct rp1_pio_sm_exec_args a={.sm=sm,.instr=instruction,.blocking=1};
    if(ioctl(fd,PIO_IOC_SM_EXEC,&a)<0)return -1;
    a.instr=0x8000;if(ioctl(fd,PIO_IOC_SM_EXEC,&a)<0)return -1;
    return get_word(sm,value);
}
static int stop_pending(const sigset_t *stops) {
    sigset_t pending;
    if(sigpending(&pending))return SIGTERM;
    for(int s=1;s<32;s++)if(sigismember(stops,s)&&sigismember(&pending,s))return s;
    return 0;
}
int main(int argc,char **argv) {
    int sm0=-1,sm1=-1,origin=-1,rc=1,saved_errno=0,running=0,stopped_by=0;
    uint16_t mask=0;uint32_t terminal_x0=0,terminal_x1=0,terminal_y0=0;
    int terminal_valid=0;int64_t e0=0,e1=0,stopped=0;
    long seconds=argc>=3?strtol(argv[1],NULL,10):0,marker_ms=argc>=3?strtol(argv[2],NULL,10):0;
    const char *assert_path=argc>=4&&strcmp(argv[3],"-")?argv[3]:NULL;
    int mailbox=argc==6&&!strcmp(argv[4],"-");
    char *fifo_end=NULL;
    unsigned long long fifo_address=argc>=5&&!mailbox?strtoull(argv[4],&fifo_end,16):0;
    const char *gpio_arg=argc==6?argv[5]:"16";
    unsigned int gpio=!strcmp(gpio_arg,"6")?6u:16u;
    if(argc<4||argc>6||(argc>=5&&!mailbox&&(!fifo_address||*fifo_end))||
       (strcmp(gpio_arg,"6")&&strcmp(gpio_arg,"16"))||(gpio==6&&fifo_address)||seconds<1||seconds>691200||
       (marker_ms!=100&&marker_ms!=250&&marker_ms!=500&&marker_ms!=1000)) {
        fprintf(stderr,"usage: reader SECONDS(1..691200) MARKER_MS(100|250|500|1000) PPS_ASSERT_PATH|- [FIFO_ADDRESS_HEX|- [GPIO(6|16)]]\n");
        return 2;
    }
    /* Stops are polled so a firmware call is never interrupted mid-request. */
    sigset_t stops;sigemptyset(&stops);
    sigaddset(&stops,SIGTERM);sigaddset(&stops,SIGINT);sigaddset(&stops,SIGHUP);
    sigprocmask(SIG_BLOCK,&stops,NULL);signal(SIGPIPE,SIG_IGN);
    setvbuf(stdout,NULL,_IOLBF,0);
    struct rp1_pio_sm_claim_args claim={0};
    struct rp1_pio_add_program_args program={.num_instrs=22,.origin=0};
    memcpy(program.instrs,code,sizeof(code));
    /* Map before claiming anything, so a refused mapping changes nothing. */
#ifndef PTOB_PIO_FAKE
    const char *phc=getenv("PTOB_OBSERVE_PHC");
    if(phc) {
        where="phc";errno=EINVAL;
        if(!mailbox||strncmp(phc,"/dev/ptp",8)||!phc[8]||strspn(phc+8,"0123456789")!=strlen(phc+8))goto done;
        phc_fd=open(phc,O_RDONLY|O_CLOEXEC|O_NOFOLLOW);
        if(phc_fd<0)goto done;
    }
#endif
    where="map";if(fifo_address&&map_direct(fifo_address)<0)goto done;
    where="open";fd=open("/dev/pio0",O_RDWR|O_CLOEXEC);if(fd<0)goto done;
    where="claim";sm0=ioctl(fd,PIO_IOC_SM_CLAIM,&claim);if(sm0<0)goto done;
    sm1=ioctl(fd,PIO_IOC_SM_CLAIM,&claim);if(sm1<0)goto done;
    mask=(uint16_t)((1u<<sm0)|(1u<<sm1));
    where="program";origin=ioctl(fd,PIO_IOC_ADD_PROGRAM,&program);if(origin<0)goto done;
    if(origin!=0){errno=EPROTO;goto done;}
    where="init";
    for(int i=0;i<2;i++) {
        int sm=i?sm1:sm0;
        struct rp1_pio_sm_init_args init={.sm=sm,.initial_pc=i?13:8,
            .config={.clkdiv=1u<<16,.execctrl=i?((21u<<12)|(13u<<7)):((12u<<12)|(gpio<<24)),
                     .shiftctrl=(i?0:(1u<<31))|(1u<<19)|(1u<<18),.pinctrl=i?0:(16u<<15)}};
        if(ioctl(fd,PIO_IOC_SM_INIT,&init)<0)goto done;
        struct rp1_pio_sm_exec_args a={.sm=sm,.instr=0xa02b,.blocking=1};
        if(ioctl(fd,PIO_IOC_SM_EXEC,&a)<0)goto done; /* X=UINT32_MAX */
        a.instr=0xa04b;if(ioctl(fd,PIO_IOC_SM_EXEC,&a)<0)goto done; /* Y=UINT32_MAX */
    }
    struct rp1_pio_sm_enable_sync_args sync={.mask=mask};
    struct rp1_pio_sm_set_enabled_args enable={.mask=mask,.enable=1};
    where="enable";e0=raw();if(ioctl(fd,PIO_IOC_SM_ENABLE_SYNC,&sync)<0)goto done;
    e1=raw();running=1;
    printf("{\"t\":\"start\",\"schema\":1,\"sm_pps\":%d,\"sm_query\":%d,\"origin\":%d,"
           "\"enable_raw0_ns\":%" PRId64 ",\"enable_raw1_ns\":%" PRId64 ",\"start_rt_ns\":%" PRId64 ","
           "\"clock_hz_nominal\":200000000,\"tick_cycles\":8,\"gpio\":%u,\"gpio_operations\":0,"
           "\"planned_seconds\":%ld,\"marker_ms\":%ld,\"poll_ms\":25,\"direct_requested\":%s}\n",
           sm0,sm1,origin,e0,e1,rt(),gpio,seconds,marker_ms,fifo_address?"true":"false");
    int64_t period=marker_ms*1000000LL,next_mark=e1+100000000,end=e0+seconds*1000000000LL;
    unsigned int marker_count=0;
    if(fifo_address&&direct_probe(sm1)<0)goto done;
    while(raw()<end) {
        if((stopped_by=stop_pending(&stops)))break;
        if(ferror(stdout)){errno=EPIPE;where="output";goto done;}
        if(drain_pps(sm0)<0)goto done;
        if(assert_path)poll_assert(assert_path);
        int64_t now=raw();
        if(now>=next_mark) {
            if(direct_ok) {
                if(direct_mark(sm1)<0)goto done;
                /* One firmware marker in ten keeps the two kinds comparable. */
                if(++marker_count%10==0){nap(5000000);if(request_mark(sm1)<0)goto done;}
            } else if(request_mark(sm1)<0)goto done;
            next_mark+=period;
            if(next_mark<=now)next_mark=now+period; /* never burst after a stall */
        }
        nap(25000000);
    }
    where="stop";enable.enable=0;
    if(ioctl(fd,PIO_IOC_SM_SET_ENABLED,&enable)<0)goto done;
    running=0;stopped=raw();
    if(drain_pps(sm0)<0)goto done;
    if(assert_path)poll_assert(assert_path);
    where="terminal";
    if(drain_orphans(sm1)<0)goto done;
    if(reg(sm0,0xa0c1,&terminal_x0)<0 || reg(sm1,0xa0c1,&terminal_x1)<0 || reg(sm0,0xa0c2,&terminal_y0)<0)goto done;
    terminal_valid=1;rc=0;
done:
    saved_errno=errno;
    if(phc_fd>=0)close(phc_fd);
    if(fd>=0) {
        if(running) {
            struct rp1_pio_sm_set_enabled_args disable={.mask=mask,.enable=0};
            if(ioctl(fd,PIO_IOC_SM_SET_ENABLED,&disable)<0 && rc==0){rc=1;saved_errno=errno;}
            stopped=raw();
        }
        close(fd); /* Kernel releases only this client's SMs/program. */
    }
    if(rc) {
        fprintf(stderr,"PIO reader (%s): %s\n",where,strerror(saved_errno));
        printf("{\"t\":\"error\",\"where\":\"%s\",\"errno\":%d}\n",where,saved_errno);
    }
    printf("{\"t\":\"end\",\"rc\":%d,\"signal\":%d,\"stopped_raw_ns\":%" PRId64 ",\"terminal_valid\":%s,"
           "\"terminal_x_pps\":%" PRIu32 ",\"terminal_x_query\":%" PRIu32 ",\"terminal_y_pps\":%" PRIu32 ","
           "\"edges\":%" PRIu64 ",\"marks\":%" PRIu64 ",\"misses\":%" PRIu64 ",\"orphans\":%" PRIu64 ","
           "\"floods\":%" PRIu64 ",\"kpps\":%" PRIu64 ",\"direct\":%" PRIu64 ",\"direct_late\":%" PRIu64 "}\n",
           rc,stopped_by,stopped,terminal_valid?"true":"false",terminal_x0,terminal_x1,terminal_y0,
           n_edges,n_marks,n_misses,n_orphans,n_floods,n_kpps,n_direct,n_direct_late);
    return rc;
}
