#pragma once
#include <cstdint>
extern "C" {
#include "r2/rc7/protocol/rc_dynamic.h"
}
namespace v12::rc7_path_snapshot {
constexpr unsigned Bytes=89, HexChars=178, Capacity=179;
inline void clear(char (&out)[Capacity]){
  for(unsigned i=0;i<HexChars;++i)out[i]='0';
  out[HexChars]=0;
}
namespace detail {
inline char digit(unsigned n){return char(n<10?'0'+n:'a'+n-10);}
inline void put(char (&out)[Capacity],unsigned at,uint64_t value,unsigned bytes){
  for(unsigned i=0;i<bytes;++i){const auto b=unsigned((value>>(8*i))&255u);
    out[2*(at+i)]=digit(b>>4);out[2*(at+i)+1]=digit(b&15);}
}
// Compact diagnostic only. Roles are implied and four two-bit phases fit
// in one byte. Base64url keeps the full path within the legacy console budget.
inline void deep(char (&out)[Capacity],const rc7_path& p){
  uint8_t bytes[126]{};
  r2_group_put(bytes,p.source_epoch,4);bytes[4]=p.depth;
  for(unsigned i=0;i<RC_DYNAMIC_PATH_NODES;++i){
    const auto& n=p.node[i];auto* entry=bytes+6+24*i;
    if(i)bytes[5]|=n.slot<<(2*(i-1));
    r2_group_put(entry,n.id,8);r2_group_put(entry+8,n.boot,8);
    r2_group_put(entry+16,n.train,4);r2_group_put(entry+20,n.epoch,4);
  }
  constexpr char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
  out[0]='d';out[1]=':';
  unsigned written=2;
  for(unsigned i=0;i<sizeof bytes;i+=3){
    const auto group=(uint32_t(bytes[i])<<16)|(uint32_t(bytes[i+1])<<8)|bytes[i+2];
    for(unsigned j=0;j<4;++j)out[written++]=alphabet[(group>>(18-6*j))&63];
  }
  out[written]=0;
}
}
// Worker snapshot serialization only: no allocation, crypto, RF or authority.
// A null/unbound/invalid path emits the canonical89 zero bytes. Serialize
// fields explicitly so host ABI padding never becomes diagnostic wire data.
inline void encode(char (&out)[Capacity],const rc7_path* bound_path){
  clear(out);
  if(!bound_path||!rc7_path_valid(bound_path))return;
  const auto& p=*bound_path;
  detail::put(out,0,p.source_epoch,4);detail::put(out,4,p.depth,1);
  if(p.depth>RC7_LEGACY_DEPTH){detail::deep(out,p);return;}
  for(unsigned i=0;i<3;++i){const auto& n=p.node[i];const auto at=5+28*i;
    detail::put(out,at,n.id,8);detail::put(out,at+8,n.boot,8);
    detail::put(out,at+16,n.train,4);detail::put(out,at+20,n.epoch,4);
    detail::put(out,at+24,n.slot,1);detail::put(out,at+25,n.role,1);
  }
}
}
