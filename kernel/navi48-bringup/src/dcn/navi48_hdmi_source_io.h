#pragma once
#include "navi48_hdmi_source_plan.h"
// Actual masked source-register operations; IO supplies MMIO and ownership.
// The owner must exclude ALL writers of OTG_PIXEL_RATE_DIV (including main
// mode trials). The ordinary main present path does not need this register.
// This covers the two fields in source_plan, not the complete HDMI encoder.
namespace n48hdmisource {
struct Image { uint32_t bits[2]; bool valid; };
inline Plan layout() { Plan p={}; (void)build(389880,8,2,3,p); return p; }
inline bool image_valid(const Image &s) {
 if(!s.valid)return false;
 const auto p=layout();
 for(unsigned i=0;i<2;++i)if(s.bits[i]&~p.updates[i].mask)return false;
 return true;
}
template<class IO> bool capture(IO &io,Image &saved) {
 saved={};Image s={};const auto p=layout();
 for(unsigned i=0;i<2;++i){
  uint32_t v=0;
  if(!io.guard() || !io.read(p.updates[i].reg,v) || v==0xffffffffu)return false;
  s.bits[i]=v&p.updates[i].mask;
 }
 if(!io.guard())return false;
 s.valid=true;saved=s;return true;
}
template<class IO> bool program(IO &io,const Image &s) {
 if(!image_valid(s) || !io.guard() || !io.secondary_stopped() || !io.divider_exclusive())return false;
 const auto p=layout();
 for(unsigned i=0;i<2;++i){
  auto u=p.updates[i];u.value=s.bits[i];uint32_t before=0,after=0;
  if(!io.guard() || !io.secondary_stopped() || !io.divider_exclusive() ||
     !io.read(u.reg,before) || before==0xffffffffu)return false;
  const uint32_t wanted=merge(u,before);
  if(!io.guard() || !io.write(u.reg,wanted))return false;
  if(!io.read(u.reg,after) || after==0xffffffffu || (after&u.mask)!=s.bits[i])return false;
  // Divider belongs to several outputs. No unrelated output field may change.
  if(i==1 && ((after^before)&~u.mask))return false;
 }
 return io.guard() && io.secondary_stopped() && io.divider_exclusive();
}
template<class IO> bool apply165(IO &io) {
 const auto p=layout();Image s={{p.updates[0].value,p.updates[1].value},true};
 return program(io,s);
}
template<class IO> bool restore(IO &io,const Image &saved) { return program(io,saved); }
}
