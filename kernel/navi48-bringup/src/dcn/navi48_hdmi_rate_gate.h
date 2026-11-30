#pragma once
#include <stdint.h>
namespace n48rates {
// Mode, lifecycle and admission in one atomic word. A stale caller cannot
// start a second transition after another caller has changed the source mode.
class Gate {
 uint32_t word_=1u<<8;
 static constexpr uint32_t Closed=1u<<16;
public:
 enum Phase:uint32_t{Baseline,Busy,Verified,Failed};
 uint32_t snapshot()const{return __atomic_load_n(&word_,__ATOMIC_ACQUIRE);}
 Phase phase()const{return static_cast<Phase>(snapshot()&255u);}
 uint32_t mode()const{return (snapshot()>>8)&255u;}
 void close(){__atomic_fetch_or(&word_,Closed,__ATOMIC_ACQ_REL);}
 bool begin(uint32_t from,bool repeated){
  if(from<1||from>4||(!repeated&&from!=1))return false;
  uint32_t expected=(from<<8)|(from==1?Baseline:Verified);
  return __atomic_compare_exchange_n(&word_,&expected,(from<<8)|Busy,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
 }
 void finish(uint32_t target,bool verified,bool mutated){
  uint32_t old=snapshot();
  while((old&255u)==Busy){
   const uint32_t from=(old>>8)&255u;
   if(verified&&(target<2||target>4)){verified=false;mutated=true;}
   const uint32_t mode=verified?target:mutated?0u:from;
   const uint32_t phase=verified?Verified:mutated?Failed:from==1?Baseline:Verified;
   const uint32_t next=(old&Closed)|(mode<<8)|phase;
   if(__atomic_compare_exchange_n(&word_,&old,next,false,__ATOMIC_RELEASE,__ATOMIC_ACQUIRE))return;
  }
 }
};
}
