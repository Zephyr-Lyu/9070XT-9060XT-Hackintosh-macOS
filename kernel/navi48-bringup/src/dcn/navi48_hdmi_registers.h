#pragma once
#include "navi48_hdmi_register_fields.h"
// Timing/DLG part of a future backend. Not a full modeset, no call from live glue.
// IO must hold a secondary lease, blank and STOP OTG2 before mutation, exclude
// other writers, check main fingerprint and enforce per-call deadlines.
// restore replays ONLY saved field bits, never status or W1C bits. Neither
// apply nor restore proves scanout frequency; that requires frame verification.
namespace n48hdmiregs {
struct Image { uint32_t bits[kCount]; bool valid; };
inline bool plan_valid(const n48modeplans::Plan &p) {
 const auto *known=n48modeplans::find(p.id);
 if(!known)return false;
 // Accept only the generated plan, including clock and route assumptions.
 if(p.pix_khz!=known->pix_khz || p.hactive!=1920 || p.vactive!=1080 ||
    p.det_kbytes!=192 || p.scrambling!=known->scrambling ||
    p.tmds_clock_ratio_1_40!=known->tmds_clock_ratio_1_40)return false;
 for(unsigned i=0;i<kCount;++i) {
  const auto &f=kFields[i];const auto v=value(i,p);
  if(v!=value(i,*known) || v>(f.mask>>f.shift))return false;
 }
 return true;
}
template<class IO> bool snapshot(IO &io,Image &out) {
 out={};Image tmp={};
 for(unsigned i=0;i<kCount;++i) {
  uint32_t v=0;
  if(!io.guard() || !io.read(kFields[i].reg,v) || v==0xffffffffu)return false;
  tmp.bits[i]=v&kFields[i].mask;
 }
 // A saved baseline cannot mix fields that changed during capture. This
 // second pass detects drift; ownership exclusion is still required.
 for(unsigned i=0;i<kCount;++i){uint32_t v=0;
  if(!io.guard()||!io.read(kFields[i].reg,v)||v==0xffffffffu||
     (v&kFields[i].mask)!=tmp.bits[i])return false;
 }
 if(!io.guard())return false;
 tmp.valid=true;out=tmp;return true;
}
inline bool image_valid(const Image &v) {
 if(!v.valid)return false;
 for(unsigned i=0;i<kCount;++i)if(v.bits[i]&~kFields[i].mask)return false;
 return true;
}
template<class IO> bool program(IO &io,const Image &v) {
 if(!image_valid(v) || !io.guard() || !io.secondary_stopped())return false;
 for(unsigned i=0;i<kCount;++i) {
  const auto &f=kFields[i];uint32_t before=0,after=0;
  if(!io.guard() || !io.read(f.reg,before) || before==0xffffffffu)return false;
  const uint32_t next=((before&~f.mask)|v.bits[i])&~f.write_zero;
  if(!io.guard() || !io.write(f.reg,next))return false;
  if(!io.read(f.reg,after) || after==0xffffffffu || (after&f.mask)!=v.bits[i])return false;
 }
 return io.guard() && io.secondary_stopped();
}
template<class IO> bool apply(IO &io,const n48modeplans::Plan &p) {
 if(!plan_valid(p))return false;
 Image v={};v.valid=true;
 for(unsigned i=0;i<kCount;++i)v.bits[i]=value(i,p)<<kFields[i].shift;
 return program(io,v);
}
template<class IO> bool restore(IO &io,const Image &saved) {return program(io,saved);}
}
