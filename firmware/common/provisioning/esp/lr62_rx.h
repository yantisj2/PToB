/* Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT */
#pragma once
/* Single radio owner. Zero denotes META, 1..64 denote channel + 1. */
static uint64_t lr_epoch;
static unsigned lr_applied;
static bool lr_slot(uint64_t at,uint32_t *cursor,uint64_t *due){
 const struct lp_rx *r=&receiver;
 if(!r->cached||!lr_epoch||!lp_tracking(r,at,lr_epoch))return false;
 const bool carry=at>=r->observed_deadline_us;
 const uint64_t first=carry?r->last_us:r->observed_deadline_us-LP_LEASE_US+LP_SYNC_OFFSET_US;
 const uint32_t base=carry?r->highest:r->meta_cursor;
 const uint64_t n=at>first?(at-first+LP_BEAT_US/2)/LP_BEAT_US:0;
 if(base>UINT32_MAX-2||n>(UINT32_MAX-2-base)/2)return false;
 *cursor=base+2*n;*due=first+n*LP_BEAT_US;
 return !r->last_tick||*cursor>r->highest;
}
unsigned esp_lr_target(uint64_t now){
 struct lp_rx *r=&receiver;
 if(!LP_LR62||!r->cached||!lr_epoch||!lp_tracking(r,now,lr_epoch))return 0;
 if(r->pending&&now<r->pending_deadline_us)return 1+lp_channel(r->order,r->pending_cursor+1);
 uint32_t cursor;uint64_t due;
 if(!lr_slot(now,&cursor,&due)||now+LP_RX_TUNE_LEAD_US<due||now>due+LP_PREDICT_HINT_RETIRE_US)return 0;
 return 1+lp_channel(r->order,cursor);
}
void esp_lr_tuned(unsigned target){lr_applied=target;}
static bool lr_admit(const struct lp_packet *p,uint64_t at,uint64_t epoch){
 if(p->kind==LP_META)return !lr_applied&&p->has_pair&&p->time_valid;
 if(!receiver.cached||!epoch||lr_epoch!=epoch||!lp_tracking(&receiver,at,epoch))return false;
 const bool follow=p->kind==LP_FOLLOW;
 if(lr_applied!=1+lp_channel(receiver.order,p->cursor+follow))return false;
 if(follow)return receiver.pending&&receiver.pending_epoch==epoch&&receiver.pending_cursor==p->cursor&&
                    at>receiver.pending_us&&at<receiver.pending_deadline_us;
 uint32_t cursor;uint64_t due;
 return p->kind==LP_SYNC&&!receiver.pending&&lr_slot(at,&cursor,&due)&&p->cursor==cursor&&
        at+LP_PREDICT_HEADER_WINDOW_US>=due&&at<=due+LP_PREDICT_HEADER_WINDOW_US;
}
