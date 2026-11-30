// VCN45-BEGIN
#pragma once
#include <stdint.h>
namespace n48psp {
// One boot-lifetime domain, including the boot loader. No reset/unpoison API.
// Only the owner thread accesses depth. Refusal never waits or changes buffers.
struct Owner {
 uintptr_t thread;
 uint32_t depth, uncertain;
 bool poisoned() const {return __atomic_load_n(&uncertain,__ATOMIC_ACQUIRE)!=0;}
 bool held(uintptr_t t) const {return t&&__atomic_load_n(&thread,__ATOMIC_ACQUIRE)==t;}
 bool enter(uintptr_t t) {
  if(!t||poisoned())return false;
  if(held(t)){if(depth==UINT32_MAX)return false;++depth;return true;}
  uintptr_t zero=0;
  if(!__atomic_compare_exchange_n(&thread,&zero,t,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return false;
  if(poisoned()){__atomic_store_n(&thread,uintptr_t(0),__ATOMIC_RELEASE);return false;}
  depth=1;return true;
 }
 void leave(uintptr_t t) {
  if(!held(t)||!depth)return;
  if(!--depth)__atomic_store_n(&thread,uintptr_t(0),__ATOMIC_RELEASE);
 }
 void poison(){__atomic_store_n(&uncertain,1u,__ATOMIC_RELEASE);}
};
enum class Outer { Smu, Dal, Display, Allocator };
// These acquisitions may precede PSP, never follow it. Reentrant SMU calls
// are also refused under PSP: no mailbox request is allowed in a PSP scope.
inline bool outerAllowed(bool pspHeld,Outer){return !pspHeld;}
struct Evidence {
 uint32_t command,type,sent,expected,observed,status,kr,wptrBefore,wptrAfter,elapsedUs;
 uint32_t raw[24]; // all 96 response bytes; status is not completion evidence
};
enum class Reply {Ok,Timeout,Unexplained};
inline Reply finishReply(Owner&owner,const Evidence&e,uint64_t elapsed,uint64_t budget,uint32_t wptr) {
 Reply r=Reply::Ok;
 if(!e.expected||e.observed!=e.expected||elapsed>=budget)r=Reply::Timeout;
 else if(e.status||wptr!=e.wptrAfter)r=Reply::Unexplained;
 if(r!=Reply::Ok)owner.poison();
 return r;
}
inline bool span(uint64_t off,uint64_t bytes,uint64_t end){return off<=end&&bytes<=end-off;}
// Zeroed 1024-byte LOAD_IP_FW request; command union begins at byte 28.
inline void loadCommand(uint8_t out[1024],uint64_t mc,uint32_t bytes,uint32_t type) {
 for(unsigned i=0;i<1024;++i)out[i]=0;
 auto put=[&](unsigned at,uint32_t value){for(unsigned i=0;i<4;++i)out[at+i]=uint8_t(value>>(8*i));};
 put(8,6);put(28,uint32_t(mc));put(32,uint32_t(mc>>32));put(36,bytes);put(40,type);
}
// Linux amdgpu_psp.c:3485-3492 / psp_gfx_if.h psp_gfx_rb_frame.
inline void frame(uint32_t out[16],uint64_t cmd,uint64_t fence,uint32_t seq) {
 for(unsigned i=0;i<16;++i)out[i]=0;
 out[0]=uint32_t(cmd);out[1]=uint32_t(cmd>>32);
 out[3]=uint32_t(fence);out[4]=uint32_t(fence>>32);out[5]=seq;
}
}
// VCN45-END
