// Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
#pragma once
#include "r2/r2-g1/time_zone.h"
namespace v12 {
// Local wall-clock preference. The wire lease and the timing source stay separate.
struct PortraitTimeZone {
 uint64_t group=0,parent=0,boot=0,root=0,root_boot=0;
 uint32_t key=0,epoch=0;
 r2_tz zone=r2_tz_unknown();
 void remember(r2_tz value,uint64_t mesh,uint32_t generation,uint64_t peer,uint64_t peer_boot,
               uint64_t origin,uint64_t origin_boot,uint32_t source_epoch){
  *this={mesh,peer,peer_boot,origin,origin_boot,generation,source_epoch,value};
 }
 r2_tz current(uint64_t mesh,uint32_t generation,uint64_t peer,uint64_t peer_boot,
               uint64_t origin,uint64_t origin_boot,uint32_t source_epoch){
  if(group!=mesh||key!=generation||(peer&&parent!=peer)||(peer_boot&&boot!=peer_boot)||
     (origin&&root!=origin)||(origin_boot&&root_boot!=origin_boot)||(source_epoch&&epoch!=source_epoch))*this={};
  return zone;
 }
};
}
