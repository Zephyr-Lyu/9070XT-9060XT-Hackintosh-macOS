// VCN46-BEGIN
#pragma once
#include "vcn_runtime45.h"
#include "vcn_decode.h"
namespace n48vcnrt {
Code allocate46(amdgpu::BringupContext&,amdgpu::VRAMAllocation*);
Code decodeResources(amdgpu::BringupContext&,Report&);
Code decodeTest(amdgpu::BringupContext&,Report&);
void cached46(Report&);
void pack46(const Report&,uint64_t*);
unsigned format46(const Report&,char*,size_t);
// Only the new op takes this path. All R1/R2/R3 admissions remain 924's.
template<class E> Code execute46(State&s,TestState&t,Op op,E&e,Report&r) {
 if(op!=Op::Decode)return execute45(s,t,op,e,r);
 r={};r.op=op;
 auto finish=[&](Code c){r.code=c;flags(s,r);r.test.attempted=t.attempted;r.decode.attempted=!!(t.attempted&4u);return c;};
 if(!s.enabled)return finish(Code::Disabled);
 if(s.quarantined)return finish(Code::Quarantined);
 if(!s.powered||!s.reserved)return finish(Code::NotUp);
 if(t.attempted&4u)return finish(Code::Tested);
 auto c=e.snapshot(r.before,true);
 if(c==Code::Ok)c=displayReason(r.before);
 if(c!=Code::Ok)return finish(c);
 c=e.resources();
 if(c==Code::Ok)c=e.decodeResources();
 if(c==Code::Owner)return finish(c);
 t.attempted|=4u;const auto start=e.now();
 if(c==Code::Ok){
  c=e.pspAcquire();
  if(c==Code::PspBusy){t.attempted&=~4u;return finish(c);}
  if(c==Code::Ok){
   c=e.prepare();if(c==Code::Ok)c=e.decodeTest();
   e.pspRelease();
  }
 }
 const auto after=e.snapshot(r.after,true);
 if(c==Code::Ok&&after!=Code::Ok)c=after;
 if(c==Code::Ok&&(displayReason(r.after)!=Code::Ok||r.before.lit!=r.after.lit||
   r.before.dfsF!=r.after.dfsF||!r.after.dfsD||r.after.dfsD>0x7fu||r.before.pll!=r.after.pll))c=Code::Frames;
 r.test.elapsedUs=uint32_t(e.now()-start);
 if(c!=Code::Ok)s.quarantined=true;else s.lastUs=e.now();
 return finish(c);
}
}
// VCN46-END
