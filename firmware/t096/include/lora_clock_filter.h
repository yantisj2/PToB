/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
 * Adaptive LoRa clock. Only admitted radio observations enter the model.
 * Admission, expiry and delivered-clock continuity remain with the receiver. */
#pragma once
#include <string.h>
#include <math.h>
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

/* A positive UTC rate advances the desired FOLLOW release. The Q16
 * maps contain oscillator ticks/second and subtract their ppb adjustment.
 * Limit to a quarter slot. Signed rounding handles either direction. */
static inline uint32_t sr_grid_trim(int32_t ppb,uint64_t q16,bool source,bool hf){
    const int64_t nominal=INT64_C(16000000)*65536;
    int64_t rate=ppb;
    if(source){
        if(q16<15990000ULL*65536||q16>16010000ULL*65536)return 0;
        rate=(nominal-(int64_t)q16)*1000000000/nominal-rate;
    }
    /* 16 MHz ticks per 10,000 ppb over the nominal inter-packet time. */
    int64_t ticks=(-rate*(hf?46:56)+(rate<0?5000:-5000))/10000;
    return ticks>=-32&&ticks<=32?((uint32_t)ticks&127u):0;
}

/* State in ns, ppb and ppb/s. Symmetric covariance rows (p,c,l),
 * (c,d,m), (l,m,e). Slope decays between observations. */
typedef struct { float logw,phase,rate,p,c,d,slope,l,m,e; } sr_branch;
typedef struct {
    sr_branch a[4];
    uint64_t tick,ns;
    uint32_t cursor,count,context;
    uint8_t used,history;
    int16_t trend_ns;
} sr_bank;
/* Board-specific acquisition and capture noise, shared radio format. */
#ifdef CONFIG_BOARD_HT1
/* HT1 FOLLOW is inferred from the source slot. Shift both modes by
 * 40 ns and widen the narrow mode from 85 to 100 ns on FOLLOW only. */
static const float sr_weights[]={.5f,.5f};
static const float sr_means[]={-470.f,140.f};
static const float sr_sd[]={275.f,85.f};
static const float sr_initial_slope_variance=.1225f;
static const float sr_sync_offset=165.f, sr_follow_shift=40.f;
static const float sr_extra_variance[]={0.f,2775.f};
#else
static const float sr_weights[]={.35f,.65f};
static const float sr_means[]={-450.f,80.f};
static const float sr_sync_offset=105.5f, sr_follow_shift=0.f;
static const float sr_extra_variance[]={3600.f,3600.f};
static const float sr_sd[]={230.f,100.f};
static const float sr_initial_slope_variance=.0625f;
#endif

static inline float sr_diffusion_scale(int16_t trend_ns){
    float z=trend_ns*.01f;
    return 1.f+(z*z>4.f?4.f:z*z);
}

static inline float sr_diffusion(int16_t trend_ns){
    return .1225f*sr_diffusion_scale(trend_ns);
}

static inline void sr_bank_clear(sr_bank *s){*s=(sr_bank){0};}

/* Return correction to last label plus nominal elapsed time. The next radio
 * label isn't an input. Use exact integer half-ns for the nominal interval. */
static inline uint64_t filter_cadence_us(void){
#ifdef LP_CADENCE_BOUND_US
    return LP_CADENCE_BOUND_US;
#else
    return 6510000; /* standalone SR test */
#endif
}
static inline bool hf_capture_model(void){
#ifdef LP_HF
    return LP_HF;
#else
    return false;
#endif
}
/* T096 SR has a five-second prediction horizon. Limit rate diffusion
 * between pairs while allowing gradual changes in oscillator slope.
 * Keep the board-specific HT1 model and standalone builds independent. */
static inline bool t096_sr_model(void){
#if defined(R2_LORA_DUAL_PROFILE) && !defined(CONFIG_BOARD_HT1) && defined(LP_SCHEDULE)
    return LP_SCHEDULE==10;
#else
    return false;
#endif
}
static inline float sr_rate_noise(int16_t trend_ns){
    if(t096_sr_model())return .01f*sr_diffusion_scale(trend_ns);
    if(!hf_capture_model())return sr_diffusion(trend_ns);
    float scale=fminf(fabsf((float)trend_ns)/120.f,2.f);
    return .08f+.01f*scale*scale*scale*scale;
}

/* Provisional excess RMS in ns, rounded from the positive part of
 * mean(PPS error^2 - model variance) by board and profile, then square
 * rooted. A sign-independent display allowance, never a phase correction.
 * Keep other profiles and standalone filter builds on their own model. */
static inline float sr_excess_rms_ns(unsigned schedule){
    /* HF replay also includes launch, RF path and reference residuals
     * not represented by the conditional capture distribution. */
    if(schedule==11)return 65.f;
#ifdef CONFIG_BOARD_HT1
    if(schedule==8)return 1200.f;
    if(schedule==9)return 375.f;
#else
    if(schedule==8)return 200.f;
#endif
    return 0.f;
}

/* Conditional RMS of the delivered clock relative to the radio model.
 * Project each posterior through the time since its last usable edge.
 * The squared offset includes branch disagreement, rate rounding and any
 * unfinished slew. Common source and propagation biases are unobservable.
 * Presentation only. Never use this as a freshness or accuracy bound. */
static inline uint32_t sr_clock_rms_ns(const sr_bank *s,uint64_t tick,uint64_t delivered){
    if(s->history<2||!s->used||s->used>4||tick<s->tick||delivered<s->ns)return UINT32_MAX;
    uint64_t dt=tick-s->tick,elapsed=delivered-s->ns;
    if(dt>filter_cadence_us()*32||elapsed>INT64_MAX/2)return UINT32_MAX;
    float offset=.5f*(float)((int64_t)(2*elapsed)-(int64_t)(125*dt));
    float t=(float)dt/16000000.f,u=.5f*t*t,q=sr_rate_noise(s->trend_ns);
    float sum=0,weight=0;
    for(unsigned i=0;i<s->used;i++){
        const sr_branch *a=&s->a[i];
        float delta=a->phase+t*a->rate+u*a->slope-offset;
        float variance=a->p+2*t*a->c+2*u*(a->d+a->l+t*a->m)+u*u*a->e+2*q*t*u/3;
        if(!(variance>=0))return UINT32_MAX;
        float w=expf(a->logw);
        sum+=w*(variance+delta*delta);
        weight+=w;
    }
    if(!(weight>0))return UINT32_MAX;
    float mse=sum/weight;
    if(!(mse>0))return UINT32_MAX;
#ifdef R2_LORA_DUAL_PROFILE
    float extra=sr_excess_rms_ns(LP_SCHEDULE);
    mse+=extra*extra;
#endif
    float rms=sqrtf(mse);
    return rms>0&&rms<4294967040.f?(uint32_t)ceilf(rms):UINT32_MAX;
}
static inline bool sr_bank_predict(const sr_bank *s,uint32_t context,uint64_t tick,float *phase,float *rate,float *slope){
    *phase=*rate=*slope=0;
    if(!context||context!=s->context||s->history<16||tick<=s->tick||tick-s->tick>filter_cadence_us()*32)return false;
    float t=(float)(tick-s->tick)/16000000.0f;
    for(unsigned i=0;i<s->used;i++){
        const sr_branch *a=s->a+i;
        float w=expf(a->logw);
        *phase+=w*(a->phase+t*a->rate+.5f*t*t*a->slope);
        *rate+=w*(a->rate+t*a->slope);
        *slope+=w*a->slope;
    }
    return isfinite(*phase)&&isfinite(*rate)&&isfinite(*slope);
}
static void sr_seed(sr_bank *s,uint32_t context,uint64_t tick,uint64_t ns,uint32_t cursor,uint32_t count){
    *s=(sr_bank){.tick=tick,.ns=ns,.cursor=cursor,.count=count,.context=context,.used=2,.history=1};
    if(hf_capture_model()){
        s->used=1;
        s->a[0]=(sr_branch){0,0,0,350.f*350.f,0,25000000,0,0,0,sr_initial_slope_variance};
        return;
    }
    for(unsigned j=0;j<2;j++)
        s->a[j]=(sr_branch){logf(sr_weights[j]),-sr_means[j],0,sr_sd[j]*sr_sd[j],0,25000000,0,0,0,sr_initial_slope_variance};
}
/* HF HeaderValid errors have a narrow peak and a roughly one-microsecond
 * shelf on its early side. A single Gaussian lets the changing proportion
 * of shelf hits move the clock. Approximate the capture likelihood by a
 * Gaussian plus a smoothed uniform density, convolved with the phase prior.
 * Parameters are pooled radio-path estimates, not accuracy guarantees. */
static bool hf_moments(float z,float p,bool sync,float *gain,float *info){
    const float width=1060.f, density=.45f/width;
    const float r=-z-320.f-(sync?0.f:55.f);
    if(!(p>0.f && p<60000.f && fabsf(z)<900.f))return false;
    float peak_var=p+65.f*65.f, edge_var=p+90.f*90.f;
    float a=1.f/sqrtf(peak_var), b=1.f/sqrtf(edge_var);
    float x=r*a,lo=(r+width)*b,hi=r*b;
    float peak=.55f*.39894228f*a*expf(-.5f*x*x);
    float left=density*.39894228f*b*expf(-.5f*lo*lo);
    float right=density*.39894228f*b*expf(-.5f*hi*hi);
    float mass=peak+.5f*density*(erff(.70710678f*lo)-erff(.70710678f*hi));
    if(!(mass>1.e-10f))return false;
    /* The first and second log derivatives give the conditional mean
     * and covariance updates. Limit variance growth between modes and
     * keep a weak broad observation for recovery after oscillator motion. */
    float inv=1.f/(mass+1.e-6f*expf(-.5f*r*r/4000000.f));
    float score=(peak*x*a+right-left)*inv;
    float curvature=score*score-(peak*(x*x-1.f)/peak_var+(right*hi-left*lo)*b)*inv;
    float broad=.1f/(350.f*350.f+p);
    *gain=.9f*score+broad*(-z-(sync?25.f:95.f));
    *info=fminf(.95f/p,fmaxf(-.16f/p,.9f*curvature+broad));
    return true;
}

static bool sr_update(sr_bank *,uint64_t,uint64_t,uint32_t,uint32_t,bool);
/* Process each distinct accepted event once. false means initialization or
 * reset. Tick and ns discontinuities restart acquisition with this event. */
static bool __attribute__((noinline)) sr_bank_ingest(sr_bank *s,uint32_t context,uint64_t tick,uint64_t ns,uint32_t cursor,uint32_t count){
    if(!context||!tick||!ns||!count){sr_bank_clear(s);return false;}
    if(!s->used||context!=s->context||cursor<=s->cursor||
       (cursor-s->cursor!=2&&cursor-s->cursor!=4)||
       count!=s->count+1||tick<=s->tick||tick-s->tick>filter_cadence_us()*32||ns<=s->ns||ns-s->ns>filter_cadence_us()*2000||
       (cursor-s->cursor==2&&tick-s->tick>filter_cadence_us()*16)||
       (cursor-s->cursor==4&&tick-s->tick<=filter_cadence_us()*16)){
        sr_seed(s,context,tick,ns,cursor,count);return false;
    }
    return sr_update(s,tick,ns,cursor,count,true);
}
static bool __attribute__((noinline)) sr_update(sr_bank *s,uint64_t tick,uint64_t ns,uint32_t cursor,uint32_t count,bool sync){
    uint64_t delta=tick-s->tick;
    float t=(float)delta/16000000.0f;
    float y=0.5f*(float)(2*(int64_t)(ns-s->ns)-125*(int64_t)delta);
    /* Limit the effect of one capture on the next interval. */
    float q=sr_rate_noise(s->trend_ns),decay=expf(-t/180.f),innovation=sr_sync_offset-(sync?0.f:sr_follow_shift);
    const bool hf=hf_capture_model();
    /* Let the rate slope change as the oscillator warms. Without
     * process noise its variance collapses and sustained curvature is
     * eventually interpreted as a persistent phase offset. Units are
     * (ppb/s)^2 per second, injected at the end of each prediction. */
    float slope_noise=hf ? .0001f*t : (t096_sr_model() ? .00001f*t : 0.f);
    if(hf){
        innovation=sync?0.f:-32.f;
    }
    sr_branch best[4];unsigned n=0;
    for(unsigned i=0;i<s->used;i++){
        sr_branch a=s->a[i];
        float u=.5f*t*t;
        float z=a.phase+t*a.rate+u*a.slope-y;
        innovation-=expf(a.logw)*z;
        float p=a.p+2*t*a.c+2*u*(a.d+a.l+t*a.m)+u*u*a.e+2*q*t*u/3;
        float c=a.c+t*(a.d+a.l)+3*u*a.m+u*t*a.e+q*u;
        float l=a.l+t*a.m+u*a.e,m=a.m+t*a.e;
        float gain,info;
        if(hf && s->history>=16 && hf_moments(z,p,sync,&gain,&info)){
            /* Covariance update P - info * column0 * column0^T.
             * Apply slope decay after conditioning, as in the broad fit. */
            float k=1-p*info;
            sr_branch post={0,z+p*gain,a.rate+t*a.slope+c*gain,p*k,c*k,
                a.d+2*t*a.m+t*t*a.e+q*t-c*c*info,
                decay*(a.slope+l*gain),decay*l*k,decay*(m-c*l*info),
                decay*decay*(a.e-l*l*info)+slope_noise};
            if(!(post.d>0.f && post.e>=0.f && isfinite(post.phase) &&
                 isfinite(post.rate) && isfinite(post.slope) && isfinite(post.d) &&
                 isfinite(post.e) && isfinite(post.c) && isfinite(post.l) && isfinite(post.m))){
                sr_bank_clear(s);return false;
            }
            best[n++]=post;
            continue;
        }
        for(unsigned j=0;j<(hf?1:2);j++){
            float mean=hf?(sync?0.f:32.f):sr_means[j]+(sync?0.f:sr_follow_shift);
            float R=hf?350.f*350.f:sr_sd[j]*sr_sd[j]+(sync?0.f:sr_extra_variance[j]);
            float v=-z-mean;
            if(hf){
                /* SYNC and inferred FOLLOW have similar spread on HF. Downweight
                 * isolated residuals above 900 ns after learning the rate. */
                if(s->history>=8&&fabsf(v)>900.f){
                    float extra=fminf(fabsf(v)-900.f,4000.f);
                    R+=extra*extra;
                }
            }
            /* An isolated late capture on a slow link must not steer a
             * full beat of holdover. Bound the extra variance so sustained
             * changes can still reacquire. Leave acquisition and SR alone. */
            if(sync&&filter_cadence_us()>10000000&&s->history>=4&&fabsf(v)>2000.f){
                float excess=fabsf(v)-2000.f;
                if(excess>4000.f)excess=4000.f;
                R+=excess*excess;
            }
            float S=p+R;
            float logw=a.logw+(hf?0.f:logf(sr_weights[j]))-0.5f*(logf(S)+v*v/S);
            if(n==4&&logw<=best[3].logw)continue;
            /* Joseph form for rate variance avoids cancellation during acquisition. */
            float g=c/S,w=1-g*t,f=t-g*u;
            float dpost=g*g*(a.p+R)+w*w*a.d+f*f*a.e-2*g*w*a.c-2*g*f*a.l+
                        2*w*f*a.m+q*t*(w+g*g*t*t/3);
            sr_branch b={logw,-mean-R*v/S,a.rate+t*a.slope+g*v,p*R/S,c*R/S,dpost,
                         decay*(a.slope+l*v/S),decay*l*R/S,decay*(m-c*l/S),decay*decay*(a.e-l*l/S)+slope_noise};
            if(!isfinite(b.slope)||!isfinite(b.m)||!isfinite(b.l)||!(b.e>=0)||
               !isfinite(logw)||!isfinite(b.phase)||!isfinite(b.rate)||!(dpost>0)||!isfinite(dpost)){
                sr_bank_clear(s);return false;
            }
            unsigned k=n<4?n++:3;
            while(k&&b.logw>best[k-1].logw){best[k]=best[k-1];k--;}
            best[k]=b;
        }
    }
    if(s->history>1){
        float clipped=innovation>500.f?500.f:innovation< -500.f?-500.f:innovation;
        s->trend_ns=(int16_t)((7*s->trend_ns+clipped)/8);
    }
    float sum=0,highest=best[0].logw;
    for(unsigned i=0;i<n;i++){best[i].logw-=highest;sum+=expf(best[i].logw);}
    float norm=logf(sum);
    for(unsigned i=0;i<n;i++){best[i].logw-=norm;s->a[i]=best[i];}
    s->tick=tick;s->ns=ns;s->cursor=cursor;s->count=count;s->used=n;
    if(sync&&s->history<16)s->history++;
    return true;
}

struct sr_forecast {
    int32_t error_ns, rate_ppb;
    int32_t packet_error_ns; /* observed SYNC minus prior packet forecast */
    uint32_t cost_us;
    uint8_t history;
    bool valid;
    int16_t slope_milli_ppb_s;
};

struct sr_observer {
    sr_bank bank;
    uint8_t context[16];
    uint64_t epoch;
    struct sr_forecast result;
};

/* Each independent admission owns a filter. This code runs only once per
 * accepted FOLLOW, after rearm. No witness values enter the state. */
static void __attribute__((noinline,unused)) sr_observe(struct sr_observer *o,
        const uint8_t context[16], uint64_t epoch, uint64_t tick, uint64_t ns,
        uint32_t cursor, uint32_t count) {
    sr_bank *b=&o->bank;
    if(epoch!=o->epoch || memcmp(context,o->context,16)){
        sr_bank_clear(b);
        memcpy(o->context,context,16);
        o->epoch=epoch;
    }
    struct sr_forecast result={0};
    float phase,rate,slope;
    /* Full context equality above. Generation 1 denotes this admitted run. */
    bool ready=sr_bank_predict(b,1,tick,&phase,&rate,&slope);
    /* A packet arrives with a nonzero mean capture residual. Forecast it
     * with the independent frozen packet offset before ingesting either edge.
     * Keep the clock prior and both updates independent of this offset. */
    const float packet_phase=hf_capture_model()?phase:phase-105.5f;
    uint64_t dt=tick-b->tick, elapsed=ns-b->ns;
    if(sr_bank_ingest(b,1,tick,ns,cursor,count) && ready){
        float observed=0.5f*(float)(2*(int64_t)elapsed-125*(int64_t)dt);
        float error=observed-phase, packet=observed-packet_phase;
        if(fabsf(slope)<32.f && fabsf(error)<2147483000.f && fabsf(packet)<2147483000.f && fabsf(rate)<2147483000.f){
            result.packet_error_ns=(int32_t)(packet+(packet<0?-.5f:.5f));
            result.error_ns=(int32_t)(error+(error<0?-.5f:.5f));
            result.rate_ppb=(int32_t)(rate+(rate<0?-.5f:.5f));
            result.slope_milli_ppb_s=(int16_t)(1000*slope+(slope<0?-.5f:.5f));
            result.valid=true;
        }
    }
    result.history=b->history;
    o->result=result;
}

/* Infer an integer number of TX slots, never treating RX arrival as a
 * source timestamp. Retain the SYNC cursor/count and 16-pair warmup.
 * A missing or ambiguous second edge leaves the SYNC posterior intact. */
static bool __attribute__((noinline,unused)) sr_follow(struct sr_observer *o,uint64_t tick){
    sr_bank *s=&o->bank;
    if(!s->used||tick<=s->tick)return false;
    uint64_t dt=tick-s->tick;
    if(dt<1600000||dt>16000000)return false;
    /* Wait for two SYNCs to learn local rate. Convert to source slots
     * before gating the residual, especially for uncompensated crystals. */
    if(s->history<2)return false;
    float rate=0;
    for(unsigned i=0;i<s->used;i++)rate+=expf(s->a[i].logw)*s->a[i].rate;
    if(!(fabsf(rate)<100000.f))return false;
    float correction=(float)dt*rate*1e-9f;
    int32_t coarse=(int32_t)dt+(int32_t)(correction+(correction<0?-.5f:.5f));
    uint64_t slots=(uint32_t)(coarse+64)/128;
    float residual=(int32_t)dt-(int32_t)(slots*128)+correction;
    if(residual < -32||residual > 32||s->ns>UINT64_MAX-slots*8000)return false;
    return sr_update(s,tick,s->ns+slots*8000,s->cursor,s->count,false);
}
