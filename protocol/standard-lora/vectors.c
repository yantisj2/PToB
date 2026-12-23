/* Copyright (c) 2026 Jonathan Yantis. MIT. Synthetic codec vectors only. */
#include "lora_passive.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(int argc,char **argv){
 const struct r2_group_config group={.id=11,.epoch=1,.psk={1,2,3}};
 uint8_t wire[112],encoded[112],contexts[2][16]={{0}};
 struct lp_packet p;
 assert(argc==11);
 for(unsigned profile=0;profile<2;profile++){
  lp_radio_setting=profile;
  for(unsigned i=0;i<5;i++){
   const char *hex=argv[1+5*profile+i];
   size_t n=strlen(hex)/2;
   assert(n==(i<3?112:i==3?24:32));
   for(size_t j=0;j<n;j++)assert(sscanf(hex+2*j,"%2hhx",&wire[j])==1);
   assert(!lp_decode(&p,wire,n,contexts[profile],&group));
   if(!i)assert(!lp_context(contexts[profile],&p.scope,p.schedule,&group));
   assert(!lp_encode(encoded,sizeof encoded,&p,contexts[profile],&group));
   assert(!memcmp(wire,encoded,n));
   if(profile&&i>=3)assert(lp_decode(&p,wire,n,contexts[0],&group));
   for(size_t j=0;j<n;j++){
    wire[j]^=1;
    assert(lp_decode(&p,wire,n,contexts[profile],&group));
    wire[j]^=1;
   }
   lp_radio_setting=1-profile;
   assert(lp_decode(&p,wire,n,contexts[profile],&group));
   lp_radio_setting=profile;
  }
 }
 return 0;
}
