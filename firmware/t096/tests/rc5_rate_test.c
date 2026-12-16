/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#include "rc_boundary.h"
#include <assert.h>
#include <stdio.h>

/* T096 fits a centered 16-point rate. Other targets share the wire
 * depth tests but may use different clock estimators. */
static void rate_window(void) {
  struct rc5_rate_fit fit={0};
  struct rc5_reference ref={.valid=true};
  for(unsigned i=0;i<48;i++){
    /* Uneven packet loss, a wrapped ring and a +1000 ppb receiver. */
    uint64_t k=i+i/3;
    ref.rx=100+k*1000001;
    ref.parent_tx_ns=1000+k*62500000;
    bool ready=rc5_rate_add(&fit,&ref);
    assert(ready==(k>=8));
    if(ready)assert(fit.valid && fit.ppb==1000);
  }
  assert(!rc5_rate_add(&fit,&ref) && fit.valid);
  ref.rx+=1000001+4;
  ref.parent_tx_ns+=62500000;
  assert(rc5_rate_add(&fit,&ref));
  /* A single 250 ns endpoint error must not steer the entire clock. */
  assert(fit.ppb>1000 && fit.ppb<1100);
  uint32_t rms;
  assert(rc5_rate_rms(&fit,&rms) && rms>0);
  ref.rx+=2000000;
  ref.parent_tx_ns+=62500000;
  assert(!rc5_rate_add(&fit,&ref) && !fit.valid);
  assert(!rc5_rate_rms(&fit,&rms));
}

int main(void) {
  rate_window();
  puts("PASS T096 centered rate fit, uneven loss, endpoint jitter and invalidation");
}
