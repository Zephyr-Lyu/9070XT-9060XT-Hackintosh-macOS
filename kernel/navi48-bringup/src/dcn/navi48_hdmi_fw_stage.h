#pragma once
#include "navi48_hdmi_dmub.h"
// RX4 ordering differs from the legacy stopped-only transport. Determine the
// required stage from the exact packet, never a caller-supplied stage number.
// This does not authorize packets: n48hdmidm::allowed still applies separately.
namespace n48hdmifwstage {
enum class Stage { Invalid, StoppedDetached, RunningDetached, RunningConnected };
inline Stage classify(const n48hdmiclock::Packet&p){
 using namespace n48hdmiclock;
 if(equals_template(p,8))return Stage::StoppedDetached;
 if(equals_template(p,12))return Stage::RunningDetached;
 if(equals_template(p,10))return Stage::RunningConnected;
 Packet q{};
 for(unsigned hdmi=0;hdmi<2;++hdmi){buildDisableCandidate(kRoute,hdmi,q);if(n48hdmidm::equal(p,q))return Stage::StoppedDetached;}
 const Kind kinds[]={Kind::PixelClock,Kind::Encoder,Kind::TransmitterEnable};
 const Stage stages[]={Stage::StoppedDetached,Stage::RunningDetached,Stage::RunningConnected};
 for(unsigned i=0;i<3;++i){build165(kinds[i],kRoute,q);if(n48hdmidm::equal(p,q))return stages[i];
  // Exact144 equivalents, differing only in the clock field.
  q.dw[kinds[i]==Kind::PixelClock?1:2]=kinds[i]==Kind::PixelClock?3284300:32843;
  if(n48hdmidm::equal(p,q))return stages[i];
  q.dw[kinds[i]==Kind::PixelClock?1:2]=kinds[i]==Kind::PixelClock?2887900:28879;
  if(n48hdmidm::equal(p,q))return stages[i];
 }
 return Stage::Invalid;
}
struct Field {uint32_t reg,mask,value;};
// Main timing remains a read-only fingerprint. DPG black + AVMUTE are used
// during this sequence; HUBP blank is not a substitute for those conditions.
constexpr Field common[]={
 {0x4fea,0xffffffffu,3999},{0x4fef,0xffffffffu,2221},
 {0x4dc8,0x71,0x41},{0x58d4,1,1},{0x58bf,7,2},
 {0x014b,7,3},{0x53d0,7,3},{0x0163,0x710,0x310}
};
template<class IO>bool check(IO&io,const n48hdmiclock::Packet&p){
 const auto stage=classify(p);if(stage==Stage::Invalid||!io.guard())return false;
 const bool run=stage!=Stage::StoppedDetached,connected=stage==Stage::RunningConnected;
 const Field state[]={
  {0x5103,0x10001,run?0x10001u:0u},
  {0x58e8,0x7f00,connected?0x800u:0u},
  {0x58c7,0x303,connected?1u:0u},
  {0x58c1,1,connected?1u:0u},
  {0x58c0,0x10,connected?0x10u:0u}
 };
 // Two passes reject a state changing while it is sampled. The exclusive
 // owner remains required; sampling alone is not mutual exclusion.
 for(unsigned pass=0;pass<2;++pass){
  for(const auto&f:common){uint32_t v;if(!io.read(f.reg,v)||v==0xffffffffu||(v&f.mask)!=f.value)return false;}
  for(const auto&f:state){uint32_t v;if(!io.read(f.reg,v)||v==0xffffffffu||(v&f.mask)!=f.value)return false;}
 }
 return io.guard();
}
}
