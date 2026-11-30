// VCN50-BEGIN
#include "vcn50.h"
// VCN50-END
// VCN45-BEGIN
#include "psp_owner.h"
#include "vcn_runtime.h"
#include "amdgpu_psp.h"
#include "amdgpu_gfx.h"
#include <kern/thread.h>
#include <kern/clock.h>
namespace n48psp {
static Owner owner{};
static bool shortBudget=false;
static Evidence last{}; // PSP owner protects it through response consumption
static uintptr_t me(){return reinterpret_cast<uintptr_t>(current_thread());}
bool enabled(){return n48vcnrt::enabled();}
// VCN50-BEGIN
bool acquire(bool runtime){
 const bool nested=owner.held(me());
 if(!nested&&runtime&&!n48vcn50::pspEnter())return false;
 if(!owner.enter(me())){if(!nested&&runtime)n48vcn50::pspExit();return false;}
 if(!nested)shortBudget=runtime;else if(runtime)shortBudget=true;return true;
}
void release(){owner.leave(me());if(!owner.held(me()))n48vcn50::pspExit();}
#if 0
// VCN50-END
bool acquire(bool runtime){const bool nested=owner.held(me());if(!owner.enter(me()))return false;
 if(!nested)shortBudget=runtime;else if(runtime)shortBudget=true;return true;}
void release(){owner.leave(me());}
// VCN50-BEGIN
#endif
// VCN50-END
bool held(){return enabled()&&owner.held(me());}
bool poisoned(){return enabled()&&owner.poisoned();}
void poison(){if(enabled())owner.poison();}
bool allowOuter(Outer o){return outerAllowed(held(),o);}
Evidence evidence(){return held()?last:Evidence{};}
static uint64_t now(){uint64_t t=0,n=0;clock_get_uptime(&t);absolutetime_to_nanoseconds(t,&n);return n/1000ull;}
kern_return_t submit(amdgpu::DeviceContext&d,amdgpu::PSPContext&p,const void*cmd,uint32_t bytes,uint32_t*out) {
 using namespace amdgpu;
 if(!held()||poisoned())return kIOReturnNotPermitted;
 last={};last.status=UINT32_MAX;
 if(out)*out=UINT32_MAX;
 if(!cmd||bytes!=kPSPGfxCmdRespSize)return kIOReturnBadArgument;
 if(!p.sosAlive||!p.ringCreated||!d.bar0||!d.rmmio||
    !d.ip.isResolved(IPBlock::MP0))return kIOReturnNotReady;
 if(p.ringSize!=4096||!span(p.ringVRAMOffset,p.ringSize,d.bar0Size)||
    !span(p.cmdVRAMOffset,kPSPCmdBufSize,d.bar0Size)||!span(p.fenceVRAMOffset,kPSPFenceBufSize,d.bar0Size)||
    p.cmdBusAddr!=d.vramMC(p.cmdVRAMOffset)||p.fenceBusAddr!=d.vramMC(p.fenceVRAMOffset)||p.fenceCounter==UINT32_MAX){
  poison();return kIOReturnBadArgument;
 }
 const uint32_t reg=SOC15_REG_OFFSET(d,IPBlock::MP0,MP0Regs::C2PMSG_67);
 if(uint64_t(reg)*4+4>d.rmmioSize)return kIOReturnBadArgument;
 memcpy(&last.command,static_cast<const uint8_t*>(cmd)+8,4);
 if(last.command==PSPGfxCmd::LOAD_IP_FW)memcpy(&last.type,static_cast<const uint8_t*>(cmd)+40,4);
 const uint32_t before=RREG32(d,reg);
 last.wptrBefore=before;
 if(before>=1024||(before&15u)){poison();last.kr=uint32_t(kIOReturnIOError);return kIOReturnIOError;}
 const uint64_t start=now();
 const uint32_t seq=++p.fenceCounter;
 last.expected=seq;
 uint32_t rb[16];frame(rb,p.cmdBusAddr,p.fenceBusAddr,seq);
 static_assert(sizeof(rb)==sizeof(PSPGfxRBFrame),"PSP frame size");
 bar0_memcpy_to_vram(d,p.cmdVRAMOffset,cmd,bytes);
 WBAR0_32(d,p.fenceVRAMOffset,0);
 bar0_memcpy_to_vram(d,p.ringVRAMOffset+uint64_t(before)*4,rb,sizeof rb);
 amdgpu_hdp_flush(d);
 last.wptrAfter=(before+16u)%1024u;last.sent=1;
 WREG32(d,reg,last.wptrAfter);
 // Runtime: at most 1000 sleeps AND one second of elapsed time; no resend.
 // Boot retains Linux's 20s budget, but still uses this same owner/transport.
 // The outer runtime scope selects the short budget, also for DMUB.
 const uint32_t polls=shortBudget?1000u:20000u;
 const uint64_t budget=uint64_t(polls)*1000u;
 for(uint32_t i=0;i<polls;++i){
  last.observed=RBAR0_32(d,p.fenceVRAMOffset);
  if(last.observed==seq||now()-start>=budget)break;
  IOSleep(1);
 }
 for(unsigned i=0;i<24;++i)last.raw[i]=RBAR0_32(d,p.cmdVRAMOffset+kPSPGfxRespOffset+i*4);
 const uint64_t elapsed=now()-start;
 last.status=last.raw[0];last.elapsedUs=elapsed>UINT32_MAX?UINT32_MAX:uint32_t(elapsed);
 if(out)*out=last.status;
 const auto reply=finishReply(owner,last,elapsed,budget,RREG32(d,reg));
 const kern_return_t result=reply==Reply::Timeout?kIOReturnTimeout:reply==Reply::Unexplained?kIOReturnIOError:kIOReturnSuccess;
 last.kr=uint32_t(result);
 return result;
}
}
// VCN45-END
