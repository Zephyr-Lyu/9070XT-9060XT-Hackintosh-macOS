#pragma once
#include <stdint.h>
// Snapshot of existing pinned scanout, NOT an allocator or ownership grant.
// Caller holds the drained admission gate. Native close/BoFree must retain
// backing memory and VM context when that gate refuses release (see retention).
namespace n48hdmibuffers {
struct View {
 uint32_t generation;uint64_t primary,early,pair[2],mc[3],bytes[3];
 bool used[3],pending,acquired,restoring,failed,want_restore,pinned,held,geometry;
};
inline bool address(uint64_t a){return a && a<0x1000000000000ull && !(a&0xffffull);}
inline bool metadata(const View&v){
 if(!v.acquired||v.restoring||v.failed||v.want_restore||!v.pinned||!v.held||!v.geometry||
    !v.generation||!address(v.pair[0])||!address(v.pair[1])||v.pair[0]==v.pair[1])return false;
 for(unsigned i=0;i<3;++i)if(v.used[i]&&(!address(v.mc[i])||v.bytes[i]<8294400ull||
    v.bytes[i]>0x1000000000000ull-v.mc[i]||v.mc[i]==v.pair[0]||v.mc[i]==v.pair[1]))return false;
 return true;
}
inline bool same(const View&a,const View&b){
 if(!metadata(a)||!metadata(b)||a.generation!=b.generation||a.pair[0]!=b.pair[0]||a.pair[1]!=b.pair[1])return false;
 for(unsigned i=0;i<3;++i)if(a.used[i]!=b.used[i]||(a.used[i]&&(a.mc[i]!=b.mc[i]||a.bytes[i]!=b.bytes[i])))return false;
 return true;
}
inline bool settled(const View&v){
 if(!metadata(v)||v.pending||v.primary!=v.early||!address(v.primary))return false;
 if(v.primary==v.pair[0]||v.primary==v.pair[1])return true;
 for(unsigned i=0;i<3;++i)if(v.used[i]&&v.primary==v.mc[i])return true;
 return false;
}
struct Snapshot {View view{};bool valid=false;};
// 100ms maximum, fixed poll cap even if monotonic clock is stuck. No writes.
// read() must lock the secondary leaf lock and release it before sleep_ms().
template<class IO>bool capture(IO&io,Snapshot&out,uint64_t deadline){
 out={};const uint64_t start=io.now_us();
 if(deadline<=start||deadline-start>100000)return false;
 View first{};
 for(unsigned i=0;i<101;++i){
  const auto now=io.now_us();if(now<start||now>=deadline||!io.guard())return false;
  View v{};if(!io.read(v)||!metadata(v))return false;
  if(i==0)first=v;else if(!same(first,v))return false;
  const auto end=io.now_us();if(end<now||end>=deadline||!io.guard())return false;
  if(settled(v)){out.view=v;out.valid=true;return true;}
  io.sleep_ms(1);
 }
 return false;
}
template<class IO>bool validate(IO&io,const Snapshot&s){
 if(!s.valid||!io.guard())return false;
 View v{};return io.read(v)&&io.guard()&&same(s.view,v)&&settled(v)&&v.primary==s.view.primary;
}
}
