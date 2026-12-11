/* SPDX-License-Identifier: Apache-2.0
 * Bounded UI-only PPS session statistics. Never a timing/authority input.
 * Exact magnitude bins through1023ns; wider tails use explicit approximate
 * power-of-two bins. Mean and maximum retain every usable session sample. */
#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <limits.h>
#include "shadow_settle.h"
#include "precision_servo.h"
#define R2_SHADOW_EXACT_BINS 1024u
#define R2_SHADOW_BINS (R2_SHADOW_EXACT_BINS+19u)
struct r2_shadow_histogram {
 uint32_t carried[(R2_SHADOW_BINS+31u)/32u];
 uint8_t high[UINT8_MAX], high_used;
 uint8_t low[R2_SHADOW_BINS][3];
};
/* Each marked bin accounts for at least 2^24 accepted samples. The session
 * caps the total at UINT32_MAX, so at most 255 bins can have a high byte. */
static inline void r2_shadow_histogram_add(struct r2_shadow_histogram *h,unsigned bin){
 uint8_t *low=h->low[bin];
 if(++low[0]||++low[1]||++low[2])return;
 unsigned word=bin/32;
 uint32_t bit=UINT32_C(1)<<(bin%32);
 unsigned slot=(unsigned)__builtin_popcount(h->carried[word]&(bit-1));
 for(unsigned i=0;i<word;i++)slot+=(unsigned)__builtin_popcount(h->carried[i]);
 if(h->carried[word]&bit){++h->high[slot];return;}
 memmove(h->high+slot+1,h->high+slot,h->high_used-slot);
 h->high[slot]=1;
 ++h->high_used;
 h->carried[word]|=bit;
}
/* Rank readers visit all bins in order and consume the packed high bytes in
 * that same order. The common low-count read needs no population count. */
static inline uint32_t r2_shadow_histogram_read(const struct r2_shadow_histogram *h,
 unsigned bin,unsigned *high_cursor){
 const uint8_t *low=h->low[bin];
 uint32_t count=low[0]|((uint32_t)low[1]<<8)|((uint32_t)low[2]<<16);
 if(h->carried[bin/32]&(UINT32_C(1)<<(bin%32)))count|=(uint32_t)h->high[(*high_cursor)++]<<24;
 return count;
}
enum r2_shadow_page_state {R2_SHADOW_OFF,R2_SHADOW_DWELL,R2_SHADOW_WAIT_PPS,R2_SHADOW_WAIT_MAP,R2_SHADOW_GM,R2_SHADOW_RUNNING,R2_SHADOW_FULL,R2_SHADOW_SETTLING};
struct r2_shadow_session_view {
 uint64_t elapsed_ms;int64_t mean_tenth_ns;
 uint32_t session,samples,skipped,missing,p95_ns,p99_ns,max_ns,rms_ns;
 uint32_t warmup,warmup_skipped,warmup_missing,warmup_resets,settling_ms;
 uint8_t state;bool active,valid,approximate;
};
struct r2_shadow_session {
 /* Startup and measured histogram are disjoint phases. Reuse their storage
  * instead of taking another permanent allocation from the small RAM margin. */
 union {struct r2_shadow_histogram histogram;struct r2_shadow_settle startup;};uint32_t squares_hi;int64_t sum;
 /* Exact 96-bit sum: UINT32_MAX samples at the accepted +/-500ms limit.
  * Three limbs avoid target-specific 128-bit arithmetic and lost tails. */
 uint64_t squares_lo;
 /* Once HT1's BLE session starts, the entry time is only a monotonic guard.
  * Keep the latest accepted witness there for the short RF-gap deadline. */
 union {uint64_t entered_ms,last_ble_ms;};
 uint64_t started_ms,elapsed_ms,start_tick,epoch;
 uint32_t session,samples,skipped,missing,max_ns,cursor;
 bool entered,active,settled;
 unsigned state;
};
static inline void r2_shadow_session_stop(struct r2_shadow_session *s,uint64_t now){
 if(s->active&&now>=s->started_ms)s->elapsed_ms=now-s->started_ms;
 s->active=false;s->entered=false;s->state=R2_SHADOW_OFF;
}
/* True exactly when a new dwell-qualified session needs a hardware boundary. */
static inline bool r2_shadow_session_step(struct r2_shadow_session *s,bool visible,bool gm,bool pps,uint64_t now){
 if(gm&&visible){if(s->state!=R2_SHADOW_GM){uint32_t session=s->session;r2_shadow_session_stop(s,now);memset(s,0,sizeof *s);s->session=session;s->state=R2_SHADOW_GM;}return false;}
 if(!visible){r2_shadow_session_stop(s,now);return false;}
 if(!s->entered){uint32_t session=s->session;memset(s,0,sizeof *s);s->session=session;s->entered=true;s->entered_ms=now;}
 if(now<s->entered_ms){r2_shadow_session_stop(s,now);return false;}
 if(s->active){s->elapsed_ms=now>=s->started_ms?now-s->started_ms:0;s->state=pps?R2_SHADOW_RUNNING:R2_SHADOW_WAIT_PPS;return false;}
 if(s->state==R2_SHADOW_FULL)return false;
 if(now-s->entered_ms<1000){s->state=R2_SHADOW_DWELL;return false;}
 s->state=pps?R2_SHADOW_WAIT_MAP:R2_SHADOW_WAIT_PPS;
 return pps;
}
static inline bool r2_shadow_session_begin(struct r2_shadow_session *s,uint64_t now,uint64_t tick,uint64_t epoch,uint32_t cursor){
 if(!s->entered||s->active||!tick||!epoch||s->session==UINT32_MAX)return false;
 memset(&s->histogram,0,sizeof s->histogram);s->settled=true;
 s->started_ms=now;s->start_tick=tick;s->epoch=epoch;s->cursor=cursor;s->active=true;s->state=R2_SHADOW_RUNNING;++s->session;return true;
}
static inline unsigned r2_shadow_bin(uint32_t ns){
 if(ns<R2_SHADOW_EXACT_BINS)return ns;
 unsigned b=R2_SHADOW_EXACT_BINS;uint32_t edge=2048;
 while(ns>=edge&&b+1<R2_SHADOW_BINS){++b;edge*=2;}
 return b;
}
static inline uint32_t r2_shadow_bin_value(unsigned b){
 if(b<R2_SHADOW_EXACT_BINS)return b;
 uint32_t lo=UINT32_C(1024)<<(b-R2_SHADOW_EXACT_BINS);
 return lo+lo/2-1;
}
static inline void r2_shadow_session_sample(struct r2_shadow_session *s,uint32_t sequence,uint64_t tick,uint64_t epoch,bool usable,int64_t phase){
 if(!s->active||sequence<=s->cursor)return;
 uint32_t gap=sequence-s->cursor-1;s->missing=gap>UINT32_MAX-s->missing?UINT32_MAX:s->missing+gap;s->cursor=sequence;
 if(epoch!=s->epoch||tick<=s->start_tick||!usable||phase<-500000000||phase>500000000){if(s->skipped<UINT32_MAX)++s->skipped;return;}
 if(s->samples==UINT32_MAX){s->active=false;s->state=R2_SHADOW_FULL;return;}
 uint32_t ns=(uint32_t)(phase<0?-phase:phase);
 r2_shadow_histogram_add(&s->histogram,r2_shadow_bin(ns));++s->samples;s->sum+=phase;
 uint64_t square=(uint64_t)ns*ns,previous=s->squares_lo;s->squares_lo+=square;
 s->squares_hi+=s->squares_lo<previous;
 if(ns>s->max_ns)s->max_ns=ns;
}
static inline uint32_t r2_shadow_rank(const struct r2_shadow_session *s,uint32_t rank,bool *approximate){
 uint64_t total=0;unsigned high=0;
 for(unsigned i=0;i<R2_SHADOW_BINS;i++){total+=r2_shadow_histogram_read(&s->histogram,i,&high);if(total>rank){*approximate|=i>=R2_SHADOW_EXACT_BINS;return r2_shadow_bin_value(i);}}
 return 0;
}
static inline uint32_t r2_shadow_percentile(const struct r2_shadow_session *s,unsigned p,bool *approximate){
 uint64_t scaled=(uint64_t)(s->samples-1)*p;uint32_t rank=(uint32_t)(scaled/100),fraction=(uint32_t)(scaled%100);
 uint32_t lo=r2_shadow_rank(s,rank,approximate),hi=fraction?r2_shadow_rank(s,rank+1,approximate):lo;
 return (uint32_t)(((uint64_t)lo*(100-fraction)+(uint64_t)hi*fraction+50)/100);
}
/* One histogram pass supplies the four interpolation endpoints. Keep the
 * historical representatives/rounding, including explicit approximate tails.
 * Ranks may coincide or interleave for small populations. */
static inline void r2_shadow_percentiles(const struct r2_shadow_session *s,
 uint32_t *p95,uint32_t *p99,bool *approximate){
 uint32_t ranks[4],values[4]={0},fraction[2];
 for(unsigned j=0;j<2;j++){
  uint64_t scaled=(uint64_t)(s->samples-1)*(95+4*j);
  ranks[2*j]=(uint32_t)(scaled/100);fraction[j]=(uint32_t)(scaled%100);
  ranks[2*j+1]=ranks[2*j]+(fraction[j]!=0);
 }
 uint64_t total=0;unsigned high=0;
 for(unsigned i=0;i<R2_SHADOW_BINS;i++){
  uint64_t before=total;total+=r2_shadow_histogram_read(&s->histogram,i,&high);
  if(before!=total){
   for(unsigned j=0;j<4;j++)if(before<=ranks[j]&&ranks[j]<total){
    values[j]=r2_shadow_bin_value(i);*approximate|=i>=R2_SHADOW_EXACT_BINS;
   }
  }
  if(total>ranks[3])break;
 }
 *p95=(uint32_t)(((uint64_t)values[0]*(100-fraction[0])+(uint64_t)values[1]*fraction[0]+50)/100);
 *p99=(uint32_t)(((uint64_t)values[2]*(100-fraction[1])+(uint64_t)values[3]*fraction[1]+50)/100);
}
/* UI-only consumer may reuse its already published view. Session+sample
 * count identifies immutable moments/bins; elapsed/rejected/missing/state
 * remain fresh. No extra histogram/cache allocation or renderer state. */
static inline void r2_shadow_session_refresh(const struct r2_shadow_session *s,struct r2_shadow_session_view *v){
 bool changed=v->session!=s->session||v->samples!=s->samples;
 v->elapsed_ms=s->elapsed_ms;v->session=s->session;v->samples=s->samples;
 v->skipped=s->skipped;v->missing=s->missing;v->max_ns=s->max_ns;
 v->state=(uint8_t)s->state;v->active=s->active;v->valid=s->samples!=0;
 if(!changed)return;
 v->mean_tenth_ns=0;v->rms_ns=v->p95_ns=v->p99_ns=0;v->approximate=false;
 if(!s->samples)return;
 int64_t q=s->sum/s->samples,r=s->sum%s->samples;
 v->mean_tenth_ns=q*10+(r*10+(r<0?-(int64_t)s->samples/2:(int64_t)s->samples/2))/s->samples;
 uint64_t upper=((uint64_t)s->squares_hi<<32)|(s->squares_lo>>32);
 uint64_t square_mean=(upper/s->samples)<<32;
 square_mean|=(((upper%s->samples)<<32)|(uint32_t)s->squares_lo)/s->samples;
 v->rms_ns=r2_servo_rms_floor(square_mean,1);
 r2_shadow_percentiles(s,&v->p95_ns,&v->p99_ns,&v->approximate);
}
static inline void r2_shadow_session_view(const struct r2_shadow_session *s,struct r2_shadow_session_view *v){
 memset(v,0,sizeof *v);r2_shadow_session_refresh(s,v);
}
