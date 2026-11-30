#pragma once
#include "navi48_hdmi_clockphy.h"
#include "navi48_dmubcmd_flow.h"
// Private display-transition transport. No user-client selector uses this.
// Caller owns the drained HDMI lease, shared DMUB lock, stopped secondary,
// saved baseline provenance and main fingerprint. E::guard checks these.
// Ok means the ring consumed a packet, NOT that the requested mode works.
namespace n48hdmidm {
using Packet=n48hdmiclock::Packet;
using Result=n48hdmiclock::Result;
inline bool equal(const Packet&a,const Packet&b) {
 for(unsigned i=0;i<16;++i)if(a.dw[i]!=b.dw[i])return false;
 return true;
}
inline bool allowed(const Packet&p) {
 // PHY enable prototype differs from pinned Linux TMDS encoding; neither it
 // nor the disable candidate is qualified for transport. Keep both blocked.
 Packet candidate{};
 const n48hdmiclock::Kind kinds[]={n48hdmiclock::Kind::PixelClock,n48hdmiclock::Kind::TransmitterEnable,n48hdmiclock::Kind::Encoder};
 for(auto k:kinds) {
  if(n48hdmiclock::k165ProtocolQualified&&n48hdmiclock::build165(k,n48hdmiclock::kRoute,candidate)&&equal(p,candidate))return true;
 }
 return n48hdmiclock::equals_template(p,8)||n48hdmiclock::equals_template(p,10)||n48hdmiclock::equals_template(p,12);
}
// Private, explicitly opted-in one-shot144 experiment. Never used by legacy
// commands, and never admits165 or arbitrary firmware packets.
inline bool allowed144(const Packet&p) {
 Packet q{};n48hdmiclock::buildDisableCandidate(n48hdmiclock::kRoute,false,q);
 if(equal(p,q))return true;
 const n48hdmiclock::Kind kinds[]={n48hdmiclock::Kind::PixelClock,n48hdmiclock::Kind::Encoder,n48hdmiclock::Kind::TransmitterEnable};
 for(auto k:kinds){n48hdmiclock::build165(k,n48hdmiclock::kRoute,q);
  q.dw[k==n48hdmiclock::Kind::PixelClock?1:2]=k==n48hdmiclock::Kind::PixelClock?3284300:32843;
  if(equal(p,q))return true;
 }return false;
}
// Separate exact165 opt-in; legacy and144 whitelists remain unchanged.
inline bool allowed165(const Packet&p) {
 Packet q{};n48hdmiclock::buildDisableCandidate(n48hdmiclock::kRoute,false,q);
 if(equal(p,q))return true;
 const n48hdmiclock::Kind kinds[]={n48hdmiclock::Kind::PixelClock,n48hdmiclock::Kind::Encoder,n48hdmiclock::Kind::TransmitterEnable};
 for(auto k:kinds) {
  if(n48hdmiclock::build165(k,n48hdmiclock::kRoute,q)&&equal(p,q))return true;
 }
 return false;
}
// Exact packets for an explicit user-selected transition. No baseline restore
// packet, arbitrary clock, alternate route or automatic fallback is admitted.
inline bool allowedRates(const Packet&p,uint32_t from,uint32_t to) {
 if(from<1||from>4||to<2||to>4||from==to)return false;
 Packet q{};n48hdmiclock::buildDisableCandidate(n48hdmiclock::kRoute,from!=1,q);
 if(equal(p,q))return true;
 const uint32_t khz=to==2?288790u:to==3?328430u:389880u;
 const n48hdmiclock::Kind kinds[]={n48hdmiclock::Kind::PixelClock,n48hdmiclock::Kind::Encoder,n48hdmiclock::Kind::TransmitterEnable};
 for(auto k:kinds){n48hdmiclock::build165(k,n48hdmiclock::kRoute,q);
  q.dw[k==n48hdmiclock::Kind::PixelClock?1:2]=k==n48hdmiclock::Kind::PixelClock?khz*10:khz/10;
  if(equal(p,q))return true;
 }
 return false;
}
// Lifetime must span forward AND restore; poison cannot be cleared in this boot.
struct State { bool poisoned=false; };
template<class E> Result send(E&e,State&s,const Packet&p,uint64_t deadline_us,bool trial144=false,bool trial165=false,uint32_t from=0,uint32_t to=0) {
 if(s.poisoned||(trial144&&trial165)||((from||to)&&(trial144||trial165))||!((from||to)?allowedRates(p,from,to):trial165?allowed165(p):trial144?allowed144(p):allowed(p))||!e.guard())return Result::Refused;
 const uint64_t start=e.now_us();
 if(deadline_us<=start || deadline_us-start>2000000ull)return Result::Refused;
 auto valid=[&](){const auto n=e.now_us();return n>=start&&n<deadline_us&&e.guard();};
 n48dm::Probe probe;
 uint64_t base=~0ull;
 if(!e.probe(&probe)||n48dm::window_base(probe,&base)!=N48DR_OK||
    n48dm_precheck(&probe.pre)!=N48DR_OK)return Result::Refused;
 const uint32_t old=probe.pre.wptr,next=old+N48DM_SLOT_BYTES;
 uint32_t back[16]{};
 if(!valid()||!e.wr(base+old,p.dw,16))return Result::Failed;
 if(!valid()||!e.rd(base+old,back,16))return Result::Failed;
 for(unsigned i=0;i<16;++i)if(back[i]!=p.dw[i])return Result::Failed;
 if(!valid()||e.wptr()!=old||e.rptr()!=old)return Result::Failed;
 // After attempting the doorbell, any uncertain result poisons transport.
 // Even a false return may represent a write that reached the device.
 if(!valid())return Result::Failed;
 if(!e.wrWptr(next)){s.poisoned=true;return Result::Failed;}
 bool consumed=false;
 for(unsigned i=0;i<200000;++i){
  if(!valid()){s.poisoned=true;return Result::Timeout;}
  const auto r=e.rptr();
  if(r==next){consumed=true;break;}
  if(r!=old){s.poisoned=true;return Result::Failed;}
  e.delay_us(10);
 }
 if(!consumed){s.poisoned=true;return Result::Timeout;}
 // Preserve the existing firmware ring-variable convention; never reset the
 // mailbox or wrap it. An inconsistency after consumption also poisons it.
 const uint32_t vars[3]={N48DM_VAR_CMDSIZE_VALUE,old,next};uint32_t vback[3]{};
 if(!valid()||!e.wr(base+N48DM_VAR_LASTSIZE,vars,3)||!valid()||
    !e.rd(base+N48DM_VAR_LASTSIZE,vback,3)) {s.poisoned=true;return Result::Failed;}
 for(unsigned i=0;i<3;++i)if(vars[i]!=vback[i]){s.poisoned=true;return Result::Failed;}
 if(!valid()){s.poisoned=true;return Result::Failed;}
 return Result::Ok;
}
}
