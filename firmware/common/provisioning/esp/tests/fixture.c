/* Copyright (c) 2026 Jonathan Yantis. MIT */
#include "../esp_store.c"
#include <stdio.h>
static bool live(void *arg){return arg!=NULL;}
int main(void)
{
    struct ps_esp owner={0};
    entries=3;
    assert(!ps_esp_open(&owner,PS_N30));
    entries=sizeof table/sizeof table[0];
    table[3].address-=4096;
    assert(!ps_esp_open(&owner,PS_W12));
    table[3].address+=4096;
    assert(!ps_esp_open(&owner,PS_T096));
    for(unsigned t=PS_HV4;t<=PS_TWATCH;++t){
        if(t==PS_HT1)continue;
        memset(flash,255,sizeof flash);
        assert(ps_esp_open(&owner,t));
        assert(owner.store.device==UINT64_C(0x020304050607));
        for(unsigned g=1;g<=2;++g){
            for(unsigned k=PS_ENROLL;k<=(t==PS_N30?PS_PREFS:PS_MAP);++k){
                uint8_t page[PS_PAGE];
                assert(fread(page,1,sizeof page,stdin)==sizeof page);
                unsigned before=writes;
                assert(!ps_esp_replace(&owner,k,g-1,page,live,NULL));
                assert(!ps_esp_replace(&owner,k,g,page,live,&owner));
                assert(before==writes);
                assert(ps_esp_replace(&owner,k,g-1,page,live,&owner));
                assert(!ps_esp_replace(&owner,k,g-1,page,live,&owner));
            }
            ps_esp_close(&owner);
            assert(ps_esp_open(&owner,t));
            struct ps_runtime rt;
            uint8_t key[32]; uint64_t group; uint32_t epoch;
            assert(ps_boot(&owner.store,&rt,(struct ps_keys){key,&group,&epoch})==PS_ACTIVE);
            assert(group==9 && epoch==g && key[0]==g && rt.role==(t==PS_HV4 && g==2 ? 1 : 2));
            char name[25];assert(ps_alias(&rt,13,name) && !strcmp(name,"Peer"));
            if(t==PS_N30)assert(rt.clockwise==(g==1));
        }
        ps_esp_close(&owner);
    }
    return 0;
}
