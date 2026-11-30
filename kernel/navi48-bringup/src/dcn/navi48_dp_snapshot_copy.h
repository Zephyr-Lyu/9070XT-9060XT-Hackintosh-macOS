// Shared host/kernel implementation. Ring lock is held across run(); only the
// kernel adapter can supply IO. No client-provided packet or virtual address.
#pragma once
#include "../Navi48DpSnapshotCopy.h"
#include "../apple/sdma_gcr.h"
namespace n48dpsnapcopy {
constexpr uint64_t ImageBytes=3840ull*2160ull*4ull;
constexpr uint32_t ChunkBytes=0x400000u,WbOffset=0x200u,MaxDwords=73u;
constexpr uint64_t MaxWaitNs=2000000000ull;
enum Status:uint32_t { Ok=0,BadRequest=1,NoContext=2,Busy=3,Deadline=4,
 Queue=5,Spent=6,Ring=7,Fence=8,Readback=9 };
struct Environment { uint64_t vramMc,visibleBytes,ringMc,ringBytes,wbMc,wbBytes;uint32_t ringDwords; };
struct State { bool spent=false;uint32_t nextFence=0,published=0;Navi48DpSnapshotCopyReport receipt{}; };
// roadmap-4k160 829 (D1b-2; live 828 stopped a round at Capture with status Spent): the transition copy is one-shot. ANOTHER round
// may use the operator again only when its one copy COMPLETED and was published (a verified receipt): the queue state is then
// known. The fence counter keeps counting, so a new receipt can never equal an old one. An attempted copy that did not complete
// stays spent for the boot.
inline bool rearmable(const State&s){
 return s.spent&&s.published==1u&&s.receipt.status==Ok&&s.receipt.attempted==1u&&s.receipt.completed==1u&&s.receipt.fence&&
  s.receipt.fence==s.nextFence&&s.nextFence<UINT32_MAX-1u;
}
inline bool rearm_completed(State&s){
 if(!rearmable(s))return false;
 s.published=0;s.receipt=Navi48DpSnapshotCopyReport{};s.spent=false;return true;
}
inline bool range(uint64_t a,uint64_t n){return a&&n&&n<=UINT64_MAX-a;}
inline bool overlap(uint64_t a,uint64_t n,uint64_t b,uint64_t m){return a<b+m&&b<a+n;}
inline bool equal(const Navi48DpSnapshotCopyReport&a,const Navi48DpSnapshotCopyReport&b){
 return a.sourceMc==b.sourceMc&&a.destMc==b.destMc&&a.bytes==b.bytes&&a.nonce==b.nonce&&
 a.fence==b.fence&&a.status==b.status&&a.attempted==b.attempted&&a.completed==b.completed;
}
inline bool verified(const State&s,const Navi48DpSnapshotCopyReport&r){
 return __atomic_load_n(&s.published,__ATOMIC_ACQUIRE)==1u&&equal(s.receipt,r)&&
 r.status==Ok&&r.attempted==1u&&r.completed==1u&&r.fence;
}
inline bool valid(const Environment&e,const Navi48DpSnapshotCopyReport&r){
 if(!r.nonce||r.bytes!=ImageBytes||(r.sourceMc&255u)||(r.destMc&65535u)||
    !range(e.vramMc,e.visibleBytes)||!range(e.ringMc,e.ringBytes)||!range(e.wbMc,e.wbBytes)||
    e.wbBytes<WbOffset+4u||e.ringDwords<MaxDwords*2u||e.ringBytes!=uint64_t(e.ringDwords)*4u||
    !range(r.sourceMc,r.bytes)||!range(r.destMc,r.bytes))return false;
 for(unsigned i=0;i<2;++i){const uint64_t a=i?r.destMc:r.sourceMc;
  if(a<e.vramMc||a-e.vramMc>e.visibleBytes||r.bytes>e.visibleBytes-(a-e.vramMc)||
     overlap(a,r.bytes,e.ringMc,e.ringBytes)||overlap(a,r.bytes,e.wbMc,e.wbBytes))return false;
 }
 return !overlap(r.sourceMc,r.bytes,r.destMc,r.bytes);
}
inline uint32_t build(uint32_t*out,uint32_t cap,const Environment&e,const Navi48DpSnapshotCopyReport&r){
 if(!out||cap<MaxDwords||!valid(e,r)||!r.fence)return 0;
 uint32_t k=n48_sdma_gcr_req(out);uint64_t at=0;
 while(at<r.bytes){const uint32_t bytes=uint32_t(r.bytes-at>ChunkBytes?ChunkBytes:r.bytes-at);
  const uint64_t src=r.sourceMc+at,dst=r.destMc+at;
  out[k++]=1u|(1u<<28); // COPY / COPY_LINEAR / CPV, matching amdgpu_sdma.h
  out[k++]=bytes-1u;out[k++]=0;out[k++]=uint32_t(src);out[k++]=uint32_t(src>>32);
  out[k++]=uint32_t(dst);out[k++]=uint32_t(dst>>32);out[k++]=0;at+=bytes;
 }
 const uint64_t fence=e.wbMc+WbOffset;
 out[k++]=5u;out[k++]=uint32_t(fence);out[k++]=uint32_t(fence>>32);out[k++]=r.fence;
 return k;
}
// IO: now_ns(), idle(), clear_fence(), read_fence(), write_packet(), kick(),
// wait_us(). Queue ownership is external; this function performs no allocation.
template<class IO> bool run(State&s,const Environment&e,uint64_t deadline,
                            Navi48DpSnapshotCopyReport&r,IO&io){
 r.fence=0;r.attempted=0;r.completed=0;r.status=BadRequest;
 if(!valid(e,r))return false;
 if(s.spent||s.nextFence>=UINT32_MAX-1u){r.status=Spent;return false;}
 uint64_t now=io.now_ns();
 if(!now||deadline<=now){r.status=Deadline;return false;}
 const uint64_t end=deadline-now>MaxWaitNs?now+MaxWaitNs:deadline;
 if(io.now_ns()>=end){r.status=Deadline;return false;}
 r.fence=s.nextFence+1u;uint32_t packet[MaxDwords];
 const uint32_t n=build(packet,MaxDwords,e,r);
 if(n!=MaxDwords)return false;
 // First actual mutation is the private WB clear. Spend before calling it,
 // even if later ring publication is partial or doorbell delivery is unknown.
 s.spent=true;s.nextFence=r.fence;r.attempted=1;r.status=Ring;
 io.clear_fence();
 // sdma_wb_read32 can flush HDP for a VRAM-backed writeback page. Its
 // queue-idle probe is consequently inside the already-attempted boundary.
 if(!io.idle()){r.status=Queue;return false;}
 if(io.read_fence()!=0){r.status=Readback;return false;}
 if(io.now_ns()>=end){r.status=Deadline;return false;}
 if(io.write_packet(packet,n)!=n)return false;
 if(io.now_ns()>=end){r.status=Deadline;return false;}
 if(!io.kick())return false;
 for(unsigned poll=0;poll<40001u;++poll){
  if(io.now_ns()>=end){r.status=Deadline;return false;}
  const uint32_t seen=io.read_fence();
  if(seen==UINT32_MAX){r.status=Readback;return false;}
  if(seen==r.fence){
   if(io.now_ns()>=end){r.status=Deadline;return false;}
   r.completed=1;r.status=Ok;s.receipt=r;__atomic_store_n(&s.published,1u,__ATOMIC_RELEASE);return true;
  }
  io.wait_us(50);
 }
 r.status=Fence;return false;
}
} // namespace n48dpsnapcopy
