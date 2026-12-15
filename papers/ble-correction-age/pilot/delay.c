#include <string.h>
// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Reuse the edition's model, fitter and exact update path.
#define main baseline_program
#include "fork.c"
#undef main
#include <assert.h>

enum { N=5 };
static const unsigned target[N]={277500,282500,287500,292500,297500};

static bool in_cell(unsigned age, unsigned center){
    return age>=center-2500 && age<center+2500;
}
// Nearest physical tick at the target age. Firmware rounds age up to us.
static uint64_t when(const struct event *e, int ppb, unsigned us){
    if(e->age>us) return 0;
    uint64_t numerator=(uint64_t)(us-e->age)*16*(1000000000LL+ppb);
    return e->rx+(numerator+500000000)/1000000000;
}
static bool project(const struct model *m,uint64_t t,uint64_t *ns,unsigned *age){
    const struct rc5_map *q=current(m);
    uint64_t elapsed;
    if(!q->continuous || !rc5_map_project(q,t,ns,&elapsed)) return false;
    *age=q->age_us+(elapsed+999)/1000;
    return true;
}
struct test {
    uint64_t t[N],pulse,next;
    unsigned age[N],prior_age[N],intervening;
    int64_t residual[N+2]; // skip, prompt, delayed
};
static const char *trial(struct model prior, struct model live,
                         const struct event *e,size_t count,uint64_t end,
                         struct test *z,bool zero){
    int n=zero?1:N;
    for(int k=0;k<n;k++){
        z->t[k]=zero?e->tick:when(e,live.fit.ppb,target[k]);
        if(z->t[k]<e->tick) return "already_late";
    }
    uint64_t last=z->t[n-1];
    if(last+SECOND>=end) return "truncated";
    const struct event *pulse=NULL;
    for(size_t j=1;j<count && e[j].tick<=last+SECOND;j++){
        if(e[j].type=='U'){
            if(e[j].tick<=last) return "overtaken";
            if(!z->next)z->next=e[j].tick;
        } else {
            if(e[j].tick<=z->t[0]){
                if(e[j].tick==z->t[0])return "tie";
                continue;
            }
            if(e[j].tick<=last)return "pulse_between";
            if(e[j].type!='R'||pulse||e[j].tick>z->t[0]+SECOND)return "no_common_pps";
            pulse=e+j;
        }
    }
    if(!pulse||e[count-1].tick<last+SECOND)return "no_common_pps";
    z->pulse=pulse->tick;
    struct model m[N+2]={prior,live};
    for(int k=0;k<n;k++){
        uint64_t ns;
        if(!project(&prior,z->t[k],&ns,&z->prior_age[k]))return "prior_invalid";
        struct event delayed=*e;
        delayed.tick=z->t[k];
        m[k+2]=prior;
        if(!update(&m[k+2],&delayed)||!current(&m[k+2])->continuous)return "discontinuous";
        z->age[k]=current(&m[k+2])->age_us;
        if(!zero&&!in_cell(z->age[k],target[k]))return "age_miss";
    }
    for(size_t j=1;j<count && e[j].tick<=last+SECOND;j++){
        if(e[j].type=='U'){
            if(e[j].tick<pulse->tick)z->intervening++;
            for(int k=0;k<n+2;k++)
                if(!update(&m[k],e+j)||!current(&m[k])->continuous)return "later_invalid";
        } else if(e+j==pulse){
            for(int k=0;k<n+2;k++){
                uint64_t ns;unsigned age;
                if(!project(&m[k],pulse->tick,&ns,&age))return "projection";
                z->residual[k]=(int64_t)ns-(int64_t)pulse->ns;
            }
        }
    }
    return "ok";
}
static void checks(void){
    assert(in_cell(275000,277500)&&!in_cell(274999,277500));
    assert(in_cell(299999,297500)&&!in_cell(300000,297500));
    struct model m={0};
    struct event a[4]={{0}};
    for(unsigned i=1;i<=60;i++){
        a[0]=(struct event){i*1000000+1000000,i*1000000,i*62500000,170000,0,'U'};
        if(i<60)update(&m,a);
    }
    struct model live=m;assert(update(&live,a));
    a[1]=(struct event){.tick=61900000,.type='U'};
    a[2]=(struct event){.tick=78000000,.type='R'};
    struct test z={0};
    assert(!strcmp(trial(m,live,a,3,90000000,&z,false),"overtaken"));
    a[1]=(struct event){.tick=65000000,.type='X'};
    assert(!strcmp(trial(m,live,a,3,90000000,&z,false),"no_common_pps"));
    a[1].type='R';a[1].ns=4062500000;a[2].tick=81000000;
    assert(!strcmp(trial(m,live,a,3,90000000,&z,false),"ok"));
    for(int k=0;k<N;k++) assert(z.age[k]==target[k] && z.residual[k+2]==0);
}
int main(int argc,char **argv){
    checks();
    assert(argc==3);
    uint64_t end=strtoull(argv[1],NULL,10);
    bool zero=atoi(argv[2]);
    size_t n=0;
    struct event *a=calloc(100000,sizeof(*a));assert(a);
    while(n<100000){
        struct event *e=a+n;
        if(scanf(" %c %"SCNu64" %"SCNu64" %"SCNu64" %u %u",&e->type,&e->tick,&e->rx,&e->ns,&e->age,&e->burst)!=6)break;
        n++;
    }
    assert(feof(stdin)&&n>48);
    struct model live={0};unsigned inputs=0;
    for(size_t i=0;i<n;i++){
        if(a[i].type!='U')continue;
        struct model prior=live;
        bool ok=update(&live,a+i);
        if(++inputs<=48)continue;
        assert(ok && current(&live)->continuous);
        struct test z={0};
        const char *why=trial(prior,live,a+i,n-i,end,&z,zero);
        printf("%"PRIu64" %u %u %s",a[i].tick,a[i].burst,current(&live)->age_us,why);
        if(!strcmp(why,"ok")){
            printf(" %"PRIu64" %"PRIu64" %u %"PRId64" %"PRId64,z.pulse,z.next,z.intervening,z.residual[0],z.residual[1]);
            for(int k=0;k<(zero?1:N);k++)
                printf(" %"PRIu64" %u %u %"PRId64,z.t[k],z.age[k],z.prior_age[k],z.residual[k+2]);
        }
        puts("");
    }
    free(a);
}
