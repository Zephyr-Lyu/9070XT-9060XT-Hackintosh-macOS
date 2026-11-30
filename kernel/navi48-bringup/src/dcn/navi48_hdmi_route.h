#pragma once
#include <stdint.h>
// DIG3 detach/reattach only. Serialized owner and exclusion of other writers
// are required. Does not disable PHY, stop OTG, restore timing or verify a mode.
namespace n48hdmiroute {
struct Field {uint32_t reg,mask,connected;};
constexpr Field fields[]={{0x58c7,0x300,0},{0x58e8,0x7f00,0x800},
                         {0x163,0x710,0x310},{0x53d0,7,3}};
enum class Phase:uint8_t {Empty,Connected,Changing,Detached,Failed};
struct State {
 uint32_t token=0,saved[4]{},expected[4]{};
 Phase phase=Phase::Empty;
};
template<class IO>bool matches(IO&io,const State&s,uint32_t token){
 if(!token||s.token!=token||s.phase==Phase::Empty||s.phase==Phase::Failed||!io.guard())return false;
 for(unsigned i=0;i<4;++i){uint32_t v;
  if(!io.read(fields[i].reg,v)||v==0xffffffffu||(v&fields[i].mask)!=s.expected[i])return false;
 }
 return io.guard();
}
template<class IO>bool stable(IO&io,const State&s,uint32_t token){
 return (s.phase==Phase::Connected||s.phase==Phase::Detached)&&matches(io,s,token);
}
template<class IO>bool capture(IO&io,State&s,uint32_t token){
 // Never overwrite a baseline or discard a partially completed operation.
 if(!token||(s.token==token&&s.phase!=Phase::Empty)||
    s.phase==Phase::Failed||s.phase==Phase::Changing||s.phase==Phase::Detached||!io.guard())return false;
 State next;next.token=token;
 for(unsigned i=0;i<4;++i){uint32_t v;
  if(!io.read(fields[i].reg,v)||v==0xffffffffu||
     (v&fields[i].mask)!=fields[i].connected)return false;
  next.saved[i]=next.expected[i]=v&fields[i].mask;
 }
 next.phase=Phase::Connected;if(!stable(io,next,token))return false;
 s=next;return true;
}
template<class IO>bool transition(IO&io,State&s,uint32_t token,bool restore,uint64_t deadline){
 const uint64_t start=io.now_us();
 if(s.phase!=(restore?Phase::Detached:Phase::Connected)||
    deadline<=start||deadline-start>200000||!io.stopped()||!stable(io,s,token))return false;
 auto valid=[&](){auto n=io.now_us();return n>=start&&n<deadline&&io.stopped()&&matches(io,s,token);};
 // Detach follows reset_dio_stream_encoder then disable_symclk_se/map removal.
 // Restore restores only these saved route fields, before FIFO restart.
 const unsigned off[]={0,1,2,3},on[]={2,3,1,0};
 s.phase=Phase::Changing;
 for(unsigned step=0;step<4;++step){
  const unsigned i=(restore?on:off)[step];const auto&f=fields[i];uint32_t old,back;
  if(!valid()||!io.read(f.reg,old)||old==0xffffffffu){s.phase=Phase::Failed;return false;}
  const uint32_t value=restore?s.saved[i]:0;
  if((old&f.mask)!=s.expected[i]||!io.write(f.reg,(old&~f.mask)|value)||
     !io.read(f.reg,back)||back==0xffffffffu||back!=((old&~f.mask)|value)){
   s.phase=Phase::Failed;return false;
  }
  s.expected[i]=value;
  if(!valid()){s.phase=Phase::Failed;return false;}
 }
 s.phase=restore?Phase::Connected:Phase::Detached;
 return true;
}
}
