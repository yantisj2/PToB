/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "../esp_store.c"
#include "../esp_setup.c"
static uint64_t now;
static uint32_t link = 1;
static uint64_t millis(void){return now;}
static uint32_t connection(void){return link;}
int main(int argc,char **argv)
{
    assert(argc==2);
    struct ps_esp owner={0};
    memset(flash,255,sizeof flash);
    assert(ps_esp_open(&owner,!strcmp(argv[1],"n30")?PS_N30:!strcmp(argv[1],"hv4")?PS_HV4:
        !strcmp(argv[1],"ss3")?PS_SS3:!strcmp(argv[1],"corese")?PS_CORESE:
        !strcmp(argv[1],"twatch")?PS_TWATCH:PS_W12));
    struct ps_setup s={.backend=&owner,.next=1,.boot=9,.millis=millis,.connection=connection};
    char line[200],response[512];
    while(fgets(line,sizeof line,stdin)){
        if(!strcmp(line,"expire\n")){now+=60000;continue;}
        if(!strcmp(line,"disconnect\n")){++link;continue;}
        int n=ps_setup_line(&s,"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa",
                            line,strlen(line),response,sizeof response);
        assert(n>0);
        fputs(response,stdout);
        fflush(stdout);
    }
    ps_setup_cancel(&s);
    ps_esp_close(&owner);
}
