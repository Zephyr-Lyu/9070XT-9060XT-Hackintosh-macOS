#pragma once
#include <stdint.h>
namespace n48trial144 {
// Closing and admission share one atomic word: termination cannot see idle
// and unmap while a request passes a separate closing check and starts.
class Gate {
 uint32_t word_=0;
 static constexpr uint32_t Closed=0x100;
public:
 enum Phase:uint32_t {Baseline,Busy,Verified,Failed};
 bool begin(){uint32_t expected=0;return __atomic_compare_exchange_n(&word_,&expected,Busy,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);}
 Phase phase()const{return static_cast<Phase>(__atomic_load_n(&word_,__ATOMIC_ACQUIRE)&0xff);}
 void close(){__atomic_fetch_or(&word_,Closed,__ATOMIC_ACQ_REL);}
 bool closed()const{return (__atomic_load_n(&word_,__ATOMIC_ACQUIRE)&Closed)!=0;}
 void finish(bool verified,bool mutated){
  uint32_t old=__atomic_load_n(&word_,__ATOMIC_ACQUIRE);
  while((old&0xff)==Busy){const uint32_t next=(old&Closed)|(verified?Verified:mutated?Failed:Baseline);
   if(__atomic_compare_exchange_n(&word_,&old,next,false,__ATOMIC_RELEASE,__ATOMIC_ACQUIRE))return;
  }
 }
};
}
