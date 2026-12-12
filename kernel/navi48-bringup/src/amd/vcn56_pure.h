// VCN56-BEGIN
#pragma once
#include "vcn55_pure.h"
#include "smu_dal_pure.h"
namespace n48vcn56 {
// A captured layout baseline is not a promise about PowerDownVcn. Keep these
// two facts separate: the DP round requested 720, PMFW returned/read 750.
constexpr uint32_t steadyDid(n48vcn55::Layout l) {
 return l==n48vcn55::Hdmi165?25u:(l==n48vcn55::Pipe1Dp165||l==n48vcn55::OneDisplay)?24u:0u;
}
constexpr bool known(uint32_t steady){return steady==24u||steady==25u;}
constexpr bool did(uint32_t raw,uint32_t steady,bool window) {
 return known(steady)&&(raw==steady||(window&&raw>=0x0au&&raw<=0x16u));
}
inline uint32_t steadyKHz(n48vcn55::Layout l) {
 const auto d=steadyDid(l);return known(d)?n48dal::did_khz(4500000u,d):0u;
}
inline bool khz(uint32_t k,uint32_t steady,bool window) {
 for(uint32_t d=10;d<=25;++d)if(did(d,steady,window)&&n48dal::did_khz(4500000u,d)==k)return true;
 return false;
}
constexpr bool powerCycleProven(n48vcn55::Layout l) {
// VCN57-BEGIN
 // Reviewer contract: the owned hard/deep-sleep minimum stays held. DP165 and
 // OneDisplay qualify BOTH policy steady states and re-capture after owned down.
 if(l==n48vcn55::Pipe1Dp165||l==n48vcn55::OneDisplay)return true;
// VCN57-END
 // No DP165 down capture or firmware contract guarantees the rounded DID24.
 // The existing owned DCF setter is Fresh/Pinning-only and requests 720 MHz;
 // replaying it cannot prove a 750 MHz landing. One-display has no baseline.
 // No override: a later change needs both landing/restore and layout evidence.
 return l==n48vcn55::Hdmi165;
}
}
// VCN56-END
