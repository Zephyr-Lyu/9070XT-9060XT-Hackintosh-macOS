// VCN45-BEGIN
// Included in native_s1c.cpp at global scope after amdgpu. This is the same
// gCliLock as all native VRAM pool clients. The legacy allocator/writer entry
// points are disabled by native_s1b_latched; refuse outside that environment.
// REVIEW 935-BEGIN
// The pool lock is only ever TRIED here (lock order: native session -> runtime busy -> pool OR PSP), never waited for without
// bound. On the card (0.0.934, busy desktop) a single attempt lost the race about once in six CREATE calls (reason 9 Owner).
// Try for up to ~40 ms (thread context, no PSP held, no IRQ); then give up as before.
static bool n48vcn_pool_trylock(){
 if(!amdgpu::gCliLock)return false;
 for(unsigned i=0;i<40u;++i){if(IOLockTryLock(amdgpu::gCliLock))return true;IOSleep(1);}
 return false;
}
// REVIEW 935-END
n48vcnrt::Code n48vcnrt::allocate(amdgpu::BringupContext&ctx,amdgpu::VRAMAllocation*a) {
 using namespace amdgpu;
 if(!enabled()||!native_s1b_latched()||!ctx.dev||!ctx.gmc.inited||!ctx.gmc.vram_alloc.is_inited())return Code::Resources;
// REVIEW 935-BEGIN
 if(!n48psp::allowOuter(n48psp::Outer::Allocator)||!n48vcn_pool_trylock())return Code::Owner;
#if 0
// REVIEW 935-END
 if(!n48psp::allowOuter(n48psp::Outer::Allocator)||!gCliLock||!IOLockTryLock(gCliLock))return Code::Owner;
// REVIEW 935-BEGIN
#endif
// REVIEW 935-END
 // Allocation only: no log, register IO, PSP, SMU, or display call under lock.
 const bool ok=allocateFour(ctx.gmc.vram_alloc,a);
 IOLockUnlock(gCliLock);
 // Partial success is pinned too. No free and no second allocation attempt.
 return ok?Code::Ok:Code::Resources;
}
// VCN45-END
// VCN46-BEGIN
n48vcnrt::Code n48vcnrt::allocate46(amdgpu::BringupContext&ctx,amdgpu::VRAMAllocation*a) {
 using namespace amdgpu;
 if(!enabled()||!native_s1b_latched()||!ctx.dev||!ctx.gmc.inited||!ctx.gmc.vram_alloc.is_inited())return Code::Resources;
// REVIEW 935-BEGIN
 if(!n48psp::allowOuter(n48psp::Outer::Allocator)||!n48vcn_pool_trylock())return Code::Owner;
#if 0
// REVIEW 935-END
 if(!n48psp::allowOuter(n48psp::Outer::Allocator)||!gCliLock||!IOLockTryLock(gCliLock))return Code::Owner;
// REVIEW 935-BEGIN
#endif
// REVIEW 935-END
 const bool ok=n48vcn46::allocate(ctx.gmc.vram_alloc,a);
 IOLockUnlock(gCliLock);return ok?Code::Ok:Code::Resources;
}
// VCN46-END
// REVIEW 936-BEGIN
// System-memory picture output: reserve `bytes` of GART address space ONCE (bump allocator; never returned). Only the
// shared bump offset is touched under the pool lock; the caller writes its own PTEs afterwards (no IO under the lock).
n48vcnrt::Code n48vcnrt::gartReserve(amdgpu::BringupContext&ctx,uint64_t bytes,uint64_t*offset){
 using namespace amdgpu;
 if(!offset||!bytes||(bytes&4095ull))return Code::Argument;
 if(!enabled()||!native_s1b_latched()||!ctx.dev||!ctx.gmc.inited||!ctx.gmc.gart_pt_bus||!ctx.gmc.mmhub.gart_enabled)return Code::Resources;
 if(!n48psp::allowOuter(n48psp::Outer::Allocator)||!n48vcn_pool_trylock())return Code::Owner;
 auto&g=ctx.gmc;
 const bool ok=!(g.gart_bump_offset&4095ull)&&g.gart_bump_offset<=g.gart_size&&bytes<=g.gart_size-g.gart_bump_offset;
 if(ok){*offset=g.gart_bump_offset;g.gart_bump_offset+=bytes;}
 IOLockUnlock(gCliLock);
 return ok?Code::Ok:Code::Resources;
}
// REVIEW 936-END
