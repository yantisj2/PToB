// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
// Only the LoRa worker owns these trials. Freeze the delivered clock at
// publication, including any remaining slew. Score physical SYNC timestamps
// only after authentication, before the next model is delivered.
static const uint8_t hold_beats[]={1,2,3,4,5,6,7,8,9,10,11,12,16,20,24,28,32};
struct lor_trial {struct delivered frozen;uint64_t start;uint8_t next;bool failed;};
static struct {
 struct lor_trial trial[36];
 struct lor_bin bin[sizeof hold_beats];
 uint64_t last_us;
 uint32_t cursor;
 uint8_t beat_s,bins;
} horizon;
_Static_assert(sizeof horizon<=4096,"LoRa observer exceeds 4 KiB");
static void horizon_clear(void){
 if(horizon.beat_s)memset(&horizon,0,sizeof horizon);
}
static void horizon_start(uint64_t tick){
 if(!horizon.beat_s){
  horizon.beat_s=LP_BEAT_US/1000000;
  horizon.last_us=receiver.last_us;horizon.cursor=receiver.highest;
  // Leave room for the FOLLOW delay and the first witness beyond the age.
  while(horizon.bins<sizeof hold_beats&&
        (hold_beats[horizon.bins]+1u)*LP_BEAT_US<=LP_HOLD_US)++horizon.bins;
 }
 if(!horizon.bins||tick<model.tick)return;
 for(unsigned i=0;i<sizeof horizon.trial/sizeof horizon.trial[0];++i){
  struct lor_trial *run=&horizon.trial[i];
  if(run->start)continue;
  *run=(struct lor_trial){.frozen=model,.start=tick};
  return;
 }
}
static void horizon_observe(uint32_t cursor){
 if(!horizon.beat_s)return;
 const uint64_t tick=receiver.last_tick,actual=receiver.last_tx_ns;
 const bool gap=horizon.last_us&&(cursor<=horizon.cursor||cursor-horizon.cursor!=2||
  receiver.last_us<=horizon.last_us||receiver.last_us-horizon.last_us>LP_CADENCE_BOUND_US);
 horizon.last_us=receiver.last_us;horizon.cursor=cursor;
 for(unsigned i=0;i<sizeof horizon.trial/sizeof horizon.trial[0];++i){
  struct lor_trial *run=&horizon.trial[i];
  if(!run->start)continue;
  uint64_t ns;
  const bool valid=tick>run->start&&project(&run->frozen,tick,receiver.last_epoch,&ns);
  if(valid&&(ns>=actual?ns-actual:actual-ns)>=1000)run->failed=true;
  // A missing witness aborts every unfinished prefix. Preserve observed
  // crossings even if a later prediction returns below the threshold.
  while(run->next<horizon.bins){
   const uint64_t age=hold_beats[run->next]*LP_BEAT_US*16;
   if(valid&&!gap&&tick-run->start<age)break;
   lor_add(&horizon.bin[run->next++],run->failed?LorFail:valid&&!gap?LorPass:LorUnknown);
  }
  if(run->next==horizon.bins)run->start=0;
 }
}
static struct lor_hold_view horizon_view(unsigned percentile){
 struct lor_hold_view v={0};
 for(unsigned i=0;i<horizon.bins;++i){
  const struct lor_bin *b=&horizon.bin[i];
  enum lor_outcome result=lor_result(b,percentile);
  if(i==0||result==LorPass){v.trials=b->n;v.bad=b->bad;v.unknown=b->unknown;}
  if(result==LorUnknown)break;
  v.ready=true;v.lower=result==LorPass;
  if(result==LorFail)break;
  v.seconds=hold_beats[i]*horizon.beat_s;
 }
 return v;
}
