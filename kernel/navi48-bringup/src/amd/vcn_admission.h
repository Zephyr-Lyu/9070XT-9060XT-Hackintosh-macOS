// VCN48-BEGIN
#pragma once
#include "vcn_runtime_pure.h"
namespace n48vcnrt {
// SMU reservation is still execute()'s State.reserved. Display admission exists
// only in this power transaction, and drops even on quarantine/uncertainty.
template<class E> Code executePower48(State&s,Op op,E&e,Report&r){
 struct Drop {E&e;~Drop(){e.displayRelease();}} drop{e};
 if((op==Op::Down||op==Op::IdleDown)&&s.powered&&!s.quarantined){
  const auto c=e.displayAcquire();
  if(c!=Code::Ok){r={};r.op=op;r.code=c;flags(s,r);return c;}
 }
 return execute(s,op,e,r);
}
inline bool serviceIdleDue(const State&s,unsigned active,uint64_t now){return !active&&idleDue(s,now);}
}
// VCN48-END
