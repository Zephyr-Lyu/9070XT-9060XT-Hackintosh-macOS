#pragma once
#include "Navi48FbWriters.h"
#define N48_DP_MODE_FUNCTION "Navi48MainModeV1"
namespace n48dpmode {
constexpr uint32_t Version=1;
enum Op : uint32_t { Check=0, Publish=1 };
// Kernel sibling only. Counts and elapsed time come from the coordinator's
// completed OTG0/OTG2 measurement, after its actual paired scanout validation.
struct Request {
 uint32_t version,size,op,reserved;
 n48fbw::Message owner;
 uint64_t windowUs,measuredAtNs;
 uint32_t mainDelta,hdmiDelta;
};
struct Reply { uint32_t version,size,milliHz,state; }; // state2 = published
static_assert(sizeof(Request)==136&&sizeof(Reply)==16,"private mode publication ABI");
inline bool rate(uint32_t frames,uint64_t us,uint32_t hz){
 if(us<150000u||us>1000000u||!frames)return false;
 const uint64_t actual=uint64_t(frames)*1000000u,expected=us*hz;
 // Same two-frame quantisation allowance as the controlled trial; this is
 // validation of a measured mode, not a user supplied refresh selector.
 return actual+2000000u>=expected&&actual<=expected+2000000u;
}
inline bool valid(const Request&r,uint64_t now){
 return r.version==Version&&r.size==sizeof(r)&&r.op==Publish&&!r.reserved&&r.measuredAtNs&&now>=r.measuredAtNs&&
  now-r.measuredAtNs<=2000000000u&&rate(r.mainDelta,r.windowUs,120)&&rate(r.hdmiDelta,r.windowUs,165);
}
}
