// VCN45-BEGIN
#pragma once
#include "vcn_runtime_pure.h"
namespace n48vcnrt {
constexpr unsigned HistoryEntries=32,HistoryLineBytes=3072;
inline unsigned historySlot(uint64_t sequence){return unsigned((sequence-1)%HistoryEntries);}
unsigned format45(const Report&,uint64_t,char*,size_t);
inline bool tryOperation(uint32_t&busy){uint32_t zero=0;return __atomic_compare_exchange_n(&busy,&zero,1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);}
inline void leaveOperation(uint32_t&busy){__atomic_store_n(&busy,0u,__ATOMIC_RELEASE);}
struct ResourceState {bool attempted,ready;uintptr_t context;};
template<class Alloc,class Area> bool allocateFour(Alloc&a,Area*out) {
 const uint64_t bytes[]={0xa1000,0x1000,0x1000,0x4000};
 const uint64_t align[]={0x10000,0x4000,0x4000,0x4000};
 for(unsigned i=0;i<4;++i)if(!a.alloc(bytes[i],align[i],&out[i]))return false;
 return true;
}
template<class E> Code onceResources(ResourceState&s,uintptr_t context,E&e) {
 if(!s.attempted){
  const auto c=e.allocate();
  if(c==Code::Owner)return c;
  s.attempted=true;s.context=context;s.ready=c==Code::Ok;
  if(!s.ready)return c;
 }
 return s.ready&&s.context==context?Code::Ok:Code::Resources;
}
// R1 stays the single source of power transitions. This wrapper opens only
// the two new verbs; Env runs the same DPG implementation as the host tests.
template<class E> Code execute45(State&s,TestState&t,Op op,E&e,Report&r) {
 if(op!=Op::Ring&&op!=Op::Ib)return execute(s,op,e,r);
 r={};r.op=op;
 auto finish=[&](Code c){r.code=c;flags(s,r);r.test.attempted=t.attempted;return c;};
 if(!s.enabled)return finish(Code::Disabled);
 if(s.quarantined)return finish(Code::Quarantined);
 if(!s.powered||!s.reserved)return finish(Code::NotUp);
 const uint32_t bit=op==Op::Ring?1u:2u;
 if(t.attempted&bit)return finish(Code::Tested);
 auto c=e.snapshot(r.before,true);
 if(c==Code::Ok)c=displayReason(r.before);
 if(c!=Code::Ok)return finish(c); // admission only: no firmware or VCN write
 c=e.resources(); // once, under the pool lock; no PSP scope while allocating
 if(c==Code::Owner)return finish(c); // contention never consumes an attempt
 t.attempted|=bit;
 const auto start=e.now();
 if(c==Code::Ok){
  c=e.pspAcquire();
  if(c==Code::PspBusy){t.attempted&=~bit;return finish(c);}
  if(c==Code::Ok){
   c=e.prepare();
   if(c==Code::Ok)c=e.test(op==Op::Ib); // always attempts stop once after start
   e.pspRelease();
  }
 }
 // There is no VCPU to stop on discovery/allocation/firmware-load refusal.
 // Once DPG was attempted, its own bounded cleanup has already run.
 const auto after=e.snapshot(r.after,true);
 if(c==Code::Ok&&after!=Code::Ok)c=after;
 // REVIEW 924 (15 Nov card result): while VCN is powered the SMU moves the DCFCLK divider 0x16e72 by itself once the block runs
 // (0x0a after PowerUpVcn -> 0x16 after the ring test, OTGs untouched): any valid divider is accepted here; down still requires 25.
 if(c==Code::Ok&&(displayReason(r.after)!=Code::Ok||r.before.lit!=r.after.lit||
    r.before.dfsF!=r.after.dfsF||!r.after.dfsD||r.after.dfsD>0x7fu||r.before.pll!=r.after.pll))c=Code::Frames;
 r.test.elapsedUs=uint32_t(e.now()-start);
 if(c!=Code::Ok)s.quarantined=true;
 // Busy idle ticks cannot enter this transaction. Ten seconds starts again
 // only after a successful stop and the final OTG measurement.
 if(c==Code::Ok)s.lastUs=e.now();
 return finish(c);
}
inline void pack45(const Report&r,uint64_t*w) {
 pack(r,w);
 if(!(r.flags&1u)||(r.op!=Op::Ring&&r.op!=Op::Ib))return;
 const auto&t=r.test;const auto&x=t.ring;
 w[0]=(w[0]&0x00ffffffffffffffull)|(2ull<<56);
 w[2]=pair(uint32_t(x.error),t.retainedMask|(t.attempted<<8)|(uint32_t(x.stopped)<<16)|
   (uint32_t(x.ibOk)<<17)|(uint32_t(x.sramApplied)<<18)|(t.pspPoisoned<<19)|(t.phase<<24));
 w[3]=pair(t.fw.status,t.fw.kr);w[4]=pair(t.table.status,t.table.kr);
 w[5]=pair(x.rptrBefore,x.rptrAfter);w[6]=pair(x.wptr,x.stopRptr);
 w[7]=pair(x.stopWptr,x.powerAfterStop);w[8]=pair(x.ibFence[0],x.ibFence[1]);
 w[9]=pair(x.ibWaitedUs[0],x.ibWaitedUs[1]);w[10]=pair(x.waitedUs,t.elapsedUs);
 w[11]=pair(t.fw.expected,t.fw.observed);w[12]=pair(t.table.expected,t.table.observed);
}
}
// VCN45-END
