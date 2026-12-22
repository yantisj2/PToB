// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#include "../main/relay_window.hpp"
#include <cassert>

int main(){
 using W=watch::RelayWindow;
 static_assert(W::Untrained==300000&&W::Trained==500000);
 assert(W::deadline(1500100,2000000,false)==300100);
 assert(W::deadline(1500100,2000000,true)==500100);
 assert(W::deadline(1500100,200100,true)==200100);
 assert(!W::deadline(1000000,2000000,true));
 W acquisition;
 acquisition.observe(400000,1,2,3,true,true,300000,500000);
 assert(acquisition.admitted&&!acquisition.settled);
 acquisition.observe(499999,1,2,3,true,true,300000,500000);assert(acquisition.admitted);
 acquisition.observe(500000,1,2,3,true,true,300000,500000);assert(!acquisition.admitted);
 acquisition.observe(500001,1,2,3,true,true,400000,600000);assert(!acquisition.admitted);
 acquisition.observe(500002,1,2,4,true,false,400000,600000);assert(!acquisition.admitted);
 acquisition.observe(500003,1,2,4,true,true,400000,600000);assert(!acquisition.admitted);
 acquisition.observe(500004,1,2,5,true,true,400000,600000);assert(acquisition.admitted);
 acquisition.withdraw(5);
 acquisition.observe(500005,1,2,5,true,true,400000,600000);assert(!acquisition.admitted);
 acquisition.observe(500006,1,2,6,true,true,400000,600000);assert(acquisition.admitted);
 acquisition.observe(500007,1,2,6,false,true,400000,600000);assert(!acquisition.admitted);
 acquisition.observe(500008,2,3,6,true,true,400000,600000);assert(!acquisition.admitted);
 W w;
 for(unsigned i=0;i<=800;++i){
  const uint64_t t=1000000+10000*i;
  // One 30ms outage per second. The intervening gaps must never count.
  const auto good=i%100<97;
  w.observe(t,5,6,i+1,true,good,t+300000,t+375000);
  if(!good||i<800)assert(!w.settled);
 }
 assert(w.ready()&&w.settled&&w.total==768);
 auto prior=w;
 w.observe(9010000,5,6,802,true,true,9010000,9085000);
 assert(w.settled);
 w.observe(9085000,5,6,802,true,true,9010000,9085000);
 assert(!w.settled&&w.ready());
 // A permission-only tuple or a mapped original already 500ms old
 // cannot re-activate extended tracking.
 w.observe(9090000,5,6,802,true,true,9200000,9275000);assert(!w.settled&&!w.admitted);
 w.observe(9100000,5,6,803,true,true,8900000,9100000);assert(!w.settled&&!w.admitted);
 w.observe(9110000,5,6,804,true,true,8910001,9110001);assert(w.settled&&w.admitted);
 w.observe(9120000,5,6,805,true,false,9200000,9275000);assert(!w.settled);
 for(unsigned i=0;i<100;++i)w.observe(9130000+10000*i,5,6,806+i,true,false,0,0);
 assert(!w.ready());
 for(unsigned i=0;i<6;++i){
  w=prior;
  w.observe(i==0?8999999:i==1?9250001:9010000,i==2?7:5,i==3?9:6,i==4?4:802,i!=5,true,9300000,9375000);
  assert(!w.ready()&&!w.settled);
 }
 w={};for(int i=0;i<8;++i)w.sample(1000000,900000);
 assert(w.ready());w.sample(1000000,899999);assert(!w.ready());
}
