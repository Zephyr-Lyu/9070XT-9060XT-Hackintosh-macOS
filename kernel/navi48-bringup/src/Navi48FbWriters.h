// Kernel-to-kernel main framebuffer writer handoff. No user selector or MMIO.
#pragma once
#include <stdint.h>
#define N48_FB_WRITERS_FUNCTION "Navi48MainWritersV1"
namespace n48fbw {
constexpr uint32_t Version=1, Begin=1, Poll=2, MaxRanges=3;
struct Range { uint64_t base,bytes; }; // CPU physical aperture addresses
struct Message {
 uint32_t version,size,op,reserved;
 uint32_t lease,generation,count,held;
 Range ranges[MaxRanges];
 uint32_t ready,closing,active,reserved2;
};
static_assert(sizeof(Message)==96,"private framebuffer handoff ABI");
inline bool valid(Range a){return a.base&&a.bytes&&a.bytes<=UINT64_MAX-a.base;}
inline bool overlap(Range a,Range b){return a.base<b.base+b.bytes&&b.base<a.base+a.bytes;}
inline bool disjoint(const Message&m,Range console,Range cursor){
 if(m.version!=Version||m.size!=sizeof(m)||m.reserved||m.reserved2||!m.lease||!m.generation||
    !m.count||m.count>MaxRanges||!valid(console)||(cursor.bytes&&!valid(cursor)))return false;
 for(uint32_t i=0;i<m.count;++i){
  if(!valid(m.ranges[i])||(m.ranges[i].base&4095u)||(m.ranges[i].bytes&4095u)||overlap(m.ranges[i],console)||(cursor.bytes&&overlap(m.ranges[i],cursor)))return false;
  for(uint32_t j=0;j<i;++j)if(overlap(m.ranges[i],m.ranges[j]))return false;
 }
 for(uint32_t i=m.count;i<MaxRanges;++i)if(m.ranges[i].base||m.ranges[i].bytes)return false;
 return true;
}
inline bool identity(const Message&a,const Message&b){
 if(a.version!=b.version||a.size!=b.size||a.lease!=b.lease||a.generation!=b.generation||a.count!=b.count)return false;
 for(uint32_t i=0;i<MaxRanges;++i)if(a.ranges[i].base!=b.ranges[i].base||a.ranges[i].bytes!=b.ranges[i].bytes)return false;
 return !b.reserved&&!b.reserved2;
}
// Admission CAS is the linearization point: Begin never succeeds while any
// callback is inside its actual cursor/DPMS/map operation. No timed reopening.
class Gate {
 uint32_t state_=0;
 static constexpr uint32_t Ready=1,Closing=2,Held=4,One=8;
public:
 bool enter(){
  uint32_t s=__atomic_load_n(&state_,__ATOMIC_ACQUIRE);
  do{if((s&(Closing|Held))||s>UINT32_MAX-One)return false;}
  while(!__atomic_compare_exchange_n(&state_,&s,s+One,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE));
  return true;
 }
 void leave(){__atomic_fetch_sub(&state_,One,__ATOMIC_RELEASE);}
 void ready(){__atomic_fetch_or(&state_,Ready,__ATOMIC_RELEASE);}
 bool begin(){uint32_t s=Ready;return __atomic_compare_exchange_n(&state_,&s,Ready|Held,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);}
 // Only the retained provider's completed return transaction may call this.
 // Closing or any active callback refuses atomically; no timed reopening.
 bool resume(){uint32_t s=Ready|Held;return __atomic_compare_exchange_n(&state_,&s,Ready,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);}
 bool close(){const uint32_t s=__atomic_fetch_or(&state_,Closing,__ATOMIC_ACQ_REL);return !(s&Held)&&s/One==0;}
 bool healthy()const{return __atomic_load_n(&state_,__ATOMIC_ACQUIRE)==(Ready|Held);}
 bool held()const{return (__atomic_load_n(&state_,__ATOMIC_ACQUIRE)&Held)!=0;}
 uint32_t active()const{return __atomic_load_n(&state_,__ATOMIC_ACQUIRE)/One;}
 bool closing()const{return (__atomic_load_n(&state_,__ATOMIC_ACQUIRE)&Closing)!=0;}
 bool isReady()const{return (__atomic_load_n(&state_,__ATOMIC_ACQUIRE)&Ready)!=0;}
};
class Admission {
 Gate&g_;bool ok_;
public:
 explicit Admission(Gate&g):g_(g),ok_(g.enter()){}
 ~Admission(){if(ok_)g_.leave();}
 explicit operator bool()const{return ok_;}
 Admission(const Admission&)=delete;Admission&operator=(const Admission&)=delete;
};
} // namespace n48fbw
