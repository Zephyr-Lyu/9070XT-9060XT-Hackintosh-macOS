// VCN50-BEGIN
#include "vcn50.h"
// VCN50-END
#include "card_profile.h"   // 981 port: Navi 44 identity (smu_704_setup)
// VCN45-BEGIN
#include "psp_owner.h"
// VCN45-END
// PORTED from lemonade-sdk/mac-amdgpu (MIT) dext/amdgpu/smu_v14_0.cpp @ 3bdeed2.
//
//  smu_v14_0.cpp — SMU v14_0_3 (PMFW) mailbox primitives.
//
//  Reference provenance, kept verbatim from the file we ported:
//
//      Source: upstream/linux/drivers/gpu/drm/amd/pm/swsmu/smu_cmn.c
//          smu_cmn_wait_for_response          (line ~125)
//          smu_cmn_send_smc_msg_with_param    (line ~162)
//          smu_cmn_send_smc_msg               (line ~186)
//
//      Note: real Linux path runs through a msg_ctl abstraction
//      (smu_msg_v1_send_msg / smu_msg_v1_wait_response) so different
//      SMU generations can share code. We collapse to direct register
//      pokes here because we only target SMU v14_0_3.
//
//  mac-amdgpu is MIT-licensed (Copyright (c) lemonade-sdk contributors);
//  see NOTICE at the root of this kext. Register semantics cross-checked
//  against Linux amdgpu (GPL-2.0) used as documentation only.
//
//  HARDWARE (RX 9070 XT, 1002:7550, SMU 14.0.3): the MP1 mailbox lives at
//  MP1 BASE_IDX **1** — msg regMP1_SMN_C2PMSG_66 (dword 0x0082), param
//  C2PMSG_82 (0x0092), resp C2PMSG_90 (0x009A); responses 1 OK, 0xFF
//  failed, 0xFE unknown, 0xFD prereq, 0xFC busy. These match the
//  reference and our own regs.hpp/surveySMU() constants exactly — no
//  divergence was found, so nothing here had to be re-derived.
//
// ---------------------------------------------------------------------
//  Deviations from reference
// ---------------------------------------------------------------------
//  1. Platform: kernel kext, not a DriverKit dext. os_log -> IOLog via
//     SMU_LOG (amdgpu_log.h); no <os/log.h> / <DriverKit/IOLib.h>; no
//     "%{public}s"; "%#x" spelled "0x%x" because the kernel's _doprnt is
//     the only printf we get. No dynamic allocation of any kind here.
//  2. smu_smc_hw_setup() takes `uint64_t driver_table_mc` instead of
//     `PSPContext &psp`. The reference bump-allocates the 64 KB driver
//     table out of psp.fwBuf; this module instead reserves a fixed
//     64 KiB slot at dev.vramBase + 14 MiB, below PSP fw_buf at +16 MiB
//     and the general allocation arena beginning at +24 MiB. The slot
//     overlaps neither. Callers can pass their own MC address, but the
//     COMBO diagnostic accepts only the acknowledged fixed slot.
//     MC address = dev.vramMC(dev.vramBase + 0x0E00000), i.e. the same
//     "VRAM through GMC" path the reference used.
//  3. The fixed slot is zeroed (bar0_memset_vram) before its address is
//     given to PMFW. The reference does not: its slot came from a bump
//     allocator over memory the PSP module had already staged. Ours is
//     raw post-UEFI VRAM, so we make the handoff deterministic. This is
//     a VRAM write at dev.vramBase + 14 MiB (absolute 46 MiB for the
//     captured 32 MiB base). Later diagnostic table transfers let PMFW
//     write that reserved slot and then read back its contents.
//  4. smu_send_msg_with_param() bounds-checks the three mailbox dwords
//     against dev.rmmioSize before poking them. Required here: our
//     RREG32() returns 0xFFFFFFFF for an out-of-range dword, which the
//     "wait for non-zero response" loop would happily mistake for a real
//     (bogus) SMU response. The reference's accessors can't do that.
//  5. Every message logs id + name + param on the way out and response +
//     return value on the way back (project rule 6: on hardware the log
//     is all we get). The reference only logs failures. No extra MMIO.
//  6. Added, with no change to any reference function's name or
//     signature: smu_get_driver_if_version() (the reference inlines that
//     message inside smc_hw_setup), smu_hw_init() (the body of
//     `case BringupStage::SMUInit` from the reference's
//     amdgpu_init.cpp:785, which is not ported yet), and
//     smu_disable_all_features() / smu_set_soft_freq_range() /
//     smu_set_power_state() (ported from the reference's user-client,
//     dext/MacAMDGPU.cpp selectors 33 and 40 — only the PMFW-facing
//     halves were ported there; message ids,
//     param encoding, order and the MHz table are unchanged).
//  7. Nothing else was left unported. smu_v14_0.cpp has no table
//     staging beyond the driver table, no IODMACommand use, and no
//     sysmem buffers, so amdgpu::SysMem is not needed by this module.
//

// VCN43-BEGIN
#include "vcn_runtime.h"
// VCN43-END
#include "amdgpu_smu.h"
#include "display_memory_observer.h"
#include "smu_dpm_table_reader.h"
#include "smu_dp_memory.h"
#include "smu_display_clock_api.h"
#include "amdgpu_log.h"
#include "smu_clock_capture.h"
#include "smu_dal_pure.h"       // the same six mailbox offsets as the DAL sender
#include "smu_early_dal.h"      // 698: bounded, opt-in DAL identity/table evidence
#include "smu_late_dal.h"       // 700: private six-query transport allowlist
#include "smu_live_telemetry.h"
#include "smu_live_telemetry_api.h"
#include "smu_dp_thermal_api.h"

#include <kern/thread.h>          // current_thread(): the owner of the shared mailbox lock (0.0.604)
#include <kern/clock.h>
#include <libkern/OSAtomic.h>
#include <pexpert/pexpert.h>
#include <IOKit/IOMessage.h>
#include <IOKit/pwr_mgt/RootDomain.h>
#include <IOKit/pwr_mgt/IOPM.h>

// Existing map-option report, CPU metadata only. Unknown/default mapping is
// refused by the diagnostic instead of assuming a coherent CPU cache mode.
bool navi48_bar0_write_combined(void);

namespace amdgpu {

// ---------------------------------------------------------------------------------------------------------------------
//  0.0.604 (an internal design note C6): ONE lock for the PPSMC mailbox and the DAL mailbox (smu_dal.cpp), so a
//  metrics read, a power-state change, the boot-time init and a DAL experiment step can never interleave. It is RECURSIVE
//  for its owning thread, so a caller that needs several messages back to back (the user client's doMetrics / doPowerState)
//  holds it across the whole sequence while each message still takes it itself. If IOLockAlloc fails smu_lock_enter()
//  returns false and the PPSMC path runs unlocked exactly as before 0.0.604; the DAL sender refuses instead.
// ---------------------------------------------------------------------------------------------------------------------
static IOLock *gSmuLock;
static thread_t gSmuOwner;
static uint32_t gSmuDepth;
static uint32_t gLiveMetricsFault;
static bool smu_live_metrics_table_owned();
static bool smu_dp_thermal_table_owned();
static bool smu_dp_thermal_query_allowed(uint32_t,uint32_t);

bool smu_lock_enter()
{
// VCN45-BEGIN
    if (!n48psp::allowOuter(n48psp::Outer::Smu)) return false;
// VCN45-END
    if (gSmuLock == nullptr) {
        IOLock *l = IOLockAlloc();
        if (l != nullptr && !OSCompareAndSwapPtr(nullptr, l, (void *volatile *)&gSmuLock)) IOLockFree(l);
    }
    IOLock *l = gSmuLock;
    if (l == nullptr) return false;
    const thread_t me = current_thread();
    if (__atomic_load_n(&gSmuOwner, __ATOMIC_ACQUIRE) == me) { gSmuDepth++; return true; }   // only this thread ever stores `me`
    IOLockLock(l);
    __atomic_store_n(&gSmuOwner, me, __ATOMIC_RELEASE);
    gSmuDepth = 1;
    return true;
}

void smu_lock_exit()
{
    if (gSmuDepth == 0 || gSmuLock == nullptr) return;
    if (--gSmuDepth == 0) {
        __atomic_store_n(&gSmuOwner, (thread_t)nullptr, __ATOMIC_RELEASE);
        IOLockUnlock(gSmuLock);
    }
}

// Runtime telemetry never waits behind an existing mailbox owner and never
// allocates a lock on demand. Boot setup must already have initialized it.
bool smu_lock_try_enter() {
// VCN45-BEGIN
    if (!n48psp::allowOuter(n48psp::Outer::Smu)) return false;
// VCN45-END
    IOLock *lock=gSmuLock;
    if(!lock)return false;
    const auto me=current_thread();
    if(__atomic_load_n(&gSmuOwner,__ATOMIC_ACQUIRE)==me){if(gSmuDepth==UINT32_MAX)return false;++gSmuDepth;return true;}
    if(!IOLockTryLock(lock))return false;
    __atomic_store_n(&gSmuOwner,me,__ATOMIC_RELEASE);gSmuDepth=1;return true;
}

// Message-id -> name, for the log. Diagnostic only; no MMIO.
static const char *smu_msg_name(uint32_t msgId)
{
    switch (msgId) {
    case PPSMC::TestMessage:                return "TestMessage";
    case PPSMC::GetSmuVersion:              return "GetSmuVersion";
    case PPSMC::GetDriverIfVersion:         return "GetDriverIfVersion";
    case PPSMC::SetAllowedFeaturesMaskLow:  return "SetAllowedFeaturesMaskLow";
    case PPSMC::SetAllowedFeaturesMaskHigh: return "SetAllowedFeaturesMaskHigh";
    case PPSMC::EnableAllSmuFeatures:       return "EnableAllSmuFeatures";
    case PPSMC::DisableAllSmuFeatures:      return "DisableAllSmuFeatures";
    case PPSMC::GetRunningSmuFeaturesLow:   return "GetRunningSmuFeaturesLow";
    case PPSMC::GetRunningSmuFeaturesHigh:  return "GetRunningSmuFeaturesHigh";
    case PPSMC::SetDriverDramAddrHigh:      return "SetDriverDramAddrHigh";
    case PPSMC::SetDriverDramAddrLow:       return "SetDriverDramAddrLow";
    case PPSMC::SetToolsDramAddrHigh:       return "SetToolsDramAddrHigh";
    case PPSMC::SetToolsDramAddrLow:        return "SetToolsDramAddrLow";
    case PPSMC::TransferTableSmu2Dram:      return "TransferTableSmu2Dram";
    case PPSMC::TransferTableDram2Smu:      return "TransferTableDram2Smu";
    case PPSMC::UseDefaultPPTable:          return "UseDefaultPPTable";
    case PPSMC::SetSoftMinByFreq:           return "SetSoftMinByFreq";
    case PPSMC::SetSoftMaxByFreq:           return "SetSoftMaxByFreq";
    case PPSMC::SetHardMinByFreq:           return "SetHardMinByFreq";
    case PPSMC::GetMaxDpmFreq:              return "GetMaxDpmFreq";
    case PPSMC::GetMinDpmFreq:              return "GetMinDpmFreq";
    case PPSMC::NotifyPowerSource:          return "NotifyPowerSource";
    case PPSMC::RunDcBtc:                   return "RunDcBtc";
    default:                                return "?";
    }
}

// Response-code -> name, for the log. SMUResp lives in amdgpu_ip.h.
static const char *smu_resp_name(uint32_t resp)
{
    switch (resp) {
    case SMUResp::OK:                return "OK";
    case SMUResp::Failed:            return "Failed";
    case SMUResp::UnknownCmd:        return "UnknownCmd";
    case SMUResp::CmdRejectedPrereq: return "CmdRejectedPrereq";
    case SMUResp::CmdRejectedBusy:   return "CmdRejectedBusy";
    default:                         return "?";
    }
}

//
// smu_wait_for_response — port of smu_cmn_wait_for_response.
// Polls C2PMSG_90 until non-zero or timeout. Returns the latched
// response value via *outResp (zero on timeout).
//
static bool
smu_wait_for_response(const DeviceContext &dev, uint32_t *outResp)
{
    if (!dev.ip.isResolved(IPBlock::MP1, /*baseIdx=*/1)) {
        if (outResp) *outResp = 0;
        return false;
    }
    const uint32_t reg = SOC15_REG_OFFSET_BIDX(dev, IPBlock::MP1, 1,
                                               MP1Regs::C2PMSG_90);
    // Upstream uses `adev->usec_timeout * 20 = 100 ms * 20 = 2 s` here.
    const uint64_t kBudgetUs = 2 * 1000000;
    uint32_t v = 0;
    bool ok = poll_reg(dev, reg, 0xFFFFFFFFu, 0u, /*invert below*/
                       0, &v);
    (void)ok;
    // poll_reg's mask/expected semantics don't fit "wait for non-zero"
    // — do it explicitly instead.
    // (The vestigial poll_reg call above is retained from the reference
    //  so the MMIO trace matches it read-for-read; with timeout 0 it is
    //  one side-effect-free read of the response register.)
    uint32_t cur = 0;
    uint64_t elapsed = 0;
    const uint64_t kStep = 1000;  // 1 ms
    while (elapsed < kBudgetUs) {
        cur = RREG32(dev, reg);
        if (cur != 0) {
            if (outResp) *outResp = cur;
            return true;
        }
        IOSleep(1);
        elapsed += kStep;
    }
    if (outResp) *outResp = 0;
    return false;
}

// The PPSMC message body: the pre-0.0.604 smu_send_msg_with_param text, unchanged (tests/native_s2_dal_test.cpp pins the wrapper/body split in the
// source; there is no automated disassembly test - the 0.0.604 builder compared the object code by hand against a pristine build of the base and found
// it identical apart from alignment padding and its jump table); the public entry below only adds the shared lock around it.
// Monotonic provenance token, including requests that later time out.
static uint64_t gPpsmcGeneration; // includes DAL traffic too
uint64_t smu_traffic_serial(){return __atomic_load_n(&gPpsmcGeneration,__ATOMIC_SEQ_CST);}
void smu_note_traffic(){__atomic_add_fetch(&gPpsmcGeneration,1ull,__ATOMIC_SEQ_CST);}
static uint32_t gQueryProbeOwned;
// Candidate capture retains exclusion if completion is ambiguous.
static uint32_t gClockCaptureBlocked;
static uint32_t g704Blocked;
static bool g704Initializing;
static bool smu_704_legacy_guard(const DeviceContext &);
static kern_return_t smu_704_send(const DeviceContext &,uint32_t,uint32_t,uint32_t *);
// Legacy =1 diagnostic reservation. The =2 setup-table reader never sets
// this latch or the runtime probe reservation, including on timeout.
static uint32_t gEarlyUclkBlocked;
static uint32_t gEarlyUclkAttempted;
bool smu_early_uclk_attempted(){return __atomic_load_n(&gEarlyUclkAttempted,__ATOMIC_ACQUIRE)!=0;}
// VCN43-BEGIN
// Preserve the old predicate verbatim as the other-owner check. The public
// predicate additionally excludes traffic during the runtime VCN bracket.
static bool vcnrtOtherSmuOwner();
#define smu_query_probe_owned vcnrtOtherSmuOwner
// VCN43-END
bool smu_query_probe_owned(){return __atomic_load_n(&gQueryProbeOwned,__ATOMIC_ACQUIRE)!=0 ||
    __atomic_load_n(&gLiveMetricsFault,__ATOMIC_ACQUIRE)!=0 ||
    __atomic_load_n(&gEarlyUclkBlocked,__ATOMIC_ACQUIRE)!=0 ||
    __atomic_load_n(&gClockCaptureBlocked,__ATOMIC_ACQUIRE)!=0 ||
    __atomic_load_n(&g704Blocked,__ATOMIC_ACQUIRE)!=0;}
// VCN43-BEGIN
#undef smu_query_probe_owned
// VCN48-BEGIN
uint32_t gSmuResumeLadder;   // 0.1.31, see amdgpu_smu.h
bool smu_query_probe_owned(){return !__atomic_load_n(&gSmuResumeLadder,__ATOMIC_ACQUIRE)&&(n48vcnrt::powerReserved()||vcnrtOtherSmuOwner());}
#if 0
// VCN48-END
bool smu_query_probe_owned(){return n48vcnrt::reserved()||vcnrtOtherSmuOwner();}
// VCN48-BEGIN
#endif
// VCN48-END
// VCN43-END
struct DriverTableBootAddress {
    const DeviceContext *dev;
    const volatile uint8_t *bar0;
    uint64_t mc, offset, serial;
    bool acknowledged;
};
// CPU provenance of the existing boot address notifications, not a firmware
// readback. Invalidated before every later attempt to replace either half.
static DriverTableBootAddress gDriverTableBootAddress{};

namespace {
uint64_t probe_now_us() {
    uint64_t t=0,ns=0;clock_get_uptime(&t);absolutetime_to_nanoseconds(t,&ns);
    return ns/1000ull;
}
kern_return_t probe_response_rc(uint32_t response) {
    switch(response) {
    case 0: return kIOReturnTimeout;
    case SMUResp::OK: return kIOReturnSuccess;
    case SMUResp::Failed: return kIOReturnError;
    case SMUResp::UnknownCmd: return kIOReturnUnsupported;
    case SMUResp::CmdRejectedPrereq: return kIOReturnNotReady;
    case SMUResp::CmdRejectedBusy: return kIOReturnBusy;
    case 0xffffffffu: return kIOReturnNoDevice;
    default: return kIOReturnInternalError;
    }
}
void probe_mailbox_snapshot(const DeviceContext&dev,uint32_t*out,
                            uint32_t msg,uint32_t arg,uint32_t resp) {
    out[0]=RREG32(dev,msg);out[1]=RREG32(dev,arg);out[2]=RREG32(dev,resp);
}
}

// VCN43-BEGIN
#include "vcn_runtime_smu.inc"
// VCN50-BEGIN
#include "vcn50_smu.inc"
// VCN50-END
// VCN43-END
#include "smu_early_uclk.inc"
#include "smu_display_clock_refresh.inc"
#include "kernel_capture_adapter.inc"
#include "kernel_boot_capture.inc"
#include "kernel_smu_table_hdp.inc"   // roadmap-4k160 E7c: also used by the early DAL watermark upload
#include "smu_early_dal.inc"
#include "smu_late_dal_access.inc"

// Strict transport for the two separately gated diagnostics. It never calls the
// boot/runtime PPSMC body below. The coordinator owns gDalOwner and SmuSeq for
// the entire sequence; every write is preceded by a fresh guard.
static kern_return_t ppsmc_probe_query_checked(const DeviceContext&dev,uint32_t msg,
                                  uint32_t param,uint64_t deadline,
                                  Navi48PpsmcProbeMessage*out,
                                  const Navi48PpsmcProbeMessage*previous,
                                  bool table) {
    if(!out)return kIOReturnBadArgument;
    *out=Navi48PpsmcProbeMessage{};out->message=msg;out->param=param;
    auto refuse=[&](kern_return_t rc){out->rc=(uint32_t)rc;return rc;};
    const bool allowed=table ? (((msg==2u||msg==3u)&&param==0u)||(msg==0x12u&&param==1u)) :
        (((msg==2u||msg==3u||msg==0xcu)&&param==0u)||(msg==0x1fu&&param==0x000200ffu));
    SmuSeq sequence;
    if(!sequence.held)return refuse(kIOReturnNoResources);
    if(!allowed||!(table?dal_ppsmc_table_sending():dal_ppsmc_probe_sending())||smu_dp_policy_owned())
        return refuse(kIOReturnNotPermitted);
    if(!dev.smuOnline||!dev.ip.isResolved(IPBlock::MP1,1))
        return refuse(kIOReturnNotReady);
    const uint32_t msgReg=SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_66);
    const uint32_t argReg=SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_82);
    const uint32_t respReg=SOC15_REG_OFFSET_BIDX(dev,IPBlock::MP1,1,MP1Regs::C2PMSG_90);
    // This diagnostic is for the reviewed Navi48 mailbox mapping only.
    if(msgReg!=n48dal::kPpsmcMsg||argReg!=n48dal::kPpsmcArg||respReg!=n48dal::kPpsmcResp)
        return refuse(kIOReturnNoDevice);
    const uint32_t regs[6]={msgReg,argReg,respReg,n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp};
    for(auto reg:regs)if(!dev.rmmio||uint64_t(reg)*4ull+4ull>dev.rmmioSize)
        return refuse(kIOReturnNoDevice);
    probe_mailbox_snapshot(dev,out->ppsmc_before,msgReg,argReg,respReg);
    probe_mailbox_snapshot(dev,out->dal_before,n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp);
    // Snapshot continuity also covers the gap between two approved queries.
    // Equal snapshots still cannot exclude an external writer restoring bytes.
    if(previous)for(unsigned i=0;i<3;++i)
        if(out->ppsmc_before[i]!=previous->ppsmc_after[i]||
           out->dal_before[i]!=previous->dal_after[i])return refuse(kIOReturnBusy);
    if(out->ppsmc_before[2]!=SMUResp::OK||out->dal_before[2]!=SMUResp::OK)
        return refuse(kIOReturnNotReady);
    const uint64_t start=probe_now_us();
    if(start>=deadline)return refuse(kIOReturnTimeout);
    if(smu_traffic_serial()==UINT64_MAX)return refuse(kIOReturnOverrun);
    if(!(table?dal_ppsmc_table_sending():dal_ppsmc_probe_sending())||smu_dp_policy_owned()||
       RREG32(dev,respReg)!=SMUResp::OK||RREG32(dev,n48dal::kRegResp)!=SMUResp::OK)
        return refuse(kIOReturnNotReady);
    if(probe_now_us()>=deadline)return refuse(kIOReturnTimeout);
    // Retain exclusion before even the response-clear write. A timeout or an
    // invalid result never releases this owner or permits a fallback request.
    __atomic_store_n(&gQueryProbeOwned,1u,__ATOMIC_RELEASE);
    out->sent=1u;smu_note_traffic();
    WREG32(dev,respReg,0u);WREG32(dev,argReg,param);WREG32(dev,msgReg,msg);
    uint32_t response=0;
    for(;;) {
        response=RREG32(dev,respReg);
        if(response||probe_now_us()>=deadline)break;
        IOSleep(1);
    }
    const uint64_t end=probe_now_us();
    const uint64_t elapsed=end-start;
    out->elapsed_us=elapsed>UINT32_MAX?UINT32_MAX:(uint32_t)elapsed;
    out->response=response;out->reply=RREG32(dev,argReg);
    probe_mailbox_snapshot(dev,out->ppsmc_after,msgReg,argReg,respReg);
    probe_mailbox_snapshot(dev,out->dal_after,n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp);
    kern_return_t rc=end>=deadline?kIOReturnTimeout:probe_response_rc(response);
    bool changed=false;
    for(unsigned i=0;i<3;++i)changed|=out->dal_before[i]!=out->dal_after[i];
    const bool ours=out->ppsmc_after[0]==msg&&out->ppsmc_after[1]==out->reply&&
                    out->ppsmc_after[2]==response;
    if(rc==kIOReturnSuccess&&(changed||!ours))rc=kIOReturnBusy;
    out->rc=(uint32_t)rc;
    SMU_LOG("PPSMC %s probe: msg=%x arg=%x response=%x reply=%x rc=%x us=%u; PPSMC %x/%x/%x -> %x/%x/%x DAL %x/%x/%x -> %x/%x/%x",
        table?"COMBO":"UCLK",msg,param,response,out->reply,(unsigned)rc,out->elapsed_us,
        out->ppsmc_before[0],out->ppsmc_before[1],out->ppsmc_before[2],
        out->ppsmc_after[0],out->ppsmc_after[1],out->ppsmc_after[2],
        out->dal_before[0],out->dal_before[1],out->dal_before[2],
        out->dal_after[0],out->dal_after[1],out->dal_after[2]);
    return rc;
}

kern_return_t smu_ppsmc_probe_query(const DeviceContext&dev,uint32_t msg,uint32_t param,
                                  uint64_t deadline,Navi48PpsmcProbeMessage*out,
                                  const Navi48PpsmcProbeMessage*previous) {
    return ppsmc_probe_query_checked(dev,msg,param,deadline,out,previous,false);
}
kern_return_t smu_ppsmc_table_query(const DeviceContext&dev,uint32_t msg,uint32_t param,
                                  uint64_t deadline,Navi48PpsmcProbeMessage*out,
                                  const Navi48PpsmcProbeMessage*previous) {
    return ppsmc_probe_query_checked(dev,msg,param,deadline,out,previous,true);
}

uint32_t smu_ppsmc_table_address(const DeviceContext&dev,Navi48PpsmcTableProbe*out) {
    if(!out||__atomic_load_n(&gSmuOwner,__ATOMIC_ACQUIRE)!=current_thread())return kN48TableNoLock;
    const auto&a=gDriverTableBootAddress;
    out->driver_table_mc=a.mc;out->vram_offset=a.offset;out->driver_address_serial=a.serial;
    out->address_acknowledged=a.acknowledged?1u:0u;
    out->vram_limit=dev.vramLimit;out->bar0_bytes=dev.bar0Size;
    out->mapping_write_combined=navi48_bar0_write_combined()?1u:0u;
    if(!a.acknowledged||a.dev!=&dev||a.bar0!=dev.bar0||!a.serial||
       a.serial>smu_traffic_serial()||dev.vramBase>UINT64_MAX-kSMUDriverTableVRAMOffset)
        return kN48TableAddress;
    const uint64_t offset=dev.vramBase+kSMUDriverTableVRAMOffset;
    if(!dev.vramMcBase||!dev.vramSizeBytes||offset!=a.offset||
       offset>UINT64_MAX-kSMUDriverTableSize||dev.vramMcBase>UINT64_MAX-offset||
       a.mc!=dev.vramMcBase+offset||a.mc>UINT64_MAX-kSMUDriverTableSize||
       (offset&0xfffu)||(a.mc&0xfffu)||offset+kSMUDriverTableSize>dev.vramLimit||
       offset+kSMUDriverTableSize>dev.vramSizeBytes||
       offset+kSMUDriverTableSize>dev.bar0Size)
        return kN48TableAddress;
    if(!dev.bar0||!out->mapping_write_combined)return kN48TableMapping;
    return kN48TableNone;
}

uint32_t smu_ppsmc_table_copy(const DeviceContext&dev,Navi48PpsmcTableProbe*out,uint8_t*raw) {
    if(!out||!raw||!dal_ppsmc_table_sending()||!smu_query_probe_owned())return kN48TableOwner;
    const auto address=smu_ppsmc_table_address(dev,out);if(address)return address;
    const auto&m=out->messages[2];
    if(out->completed_queries!=3u||!out->transfer_acked||m.message!=0x12u||m.param!=1u||
       !m.sent||m.rc||m.response!=SMUResp::OK)return kN48TableTransport;
    auto unchanged=[&]() {
        if(smu_traffic_serial()!=out->serial_after)return false;
        uint32_t pp[3],dal[3];
        probe_mailbox_snapshot(dev,pp,n48dal::kPpsmcMsg,n48dal::kPpsmcArg,n48dal::kPpsmcResp);
        probe_mailbox_snapshot(dev,dal,n48dal::kRegMsg,n48dal::kRegArg,n48dal::kRegResp);
        for(unsigned i=0;i<3;++i)if(pp[i]!=m.ppsmc_after[i]||dal[i]!=m.dal_after[i])return false;
        return true;
    };
    if(!unchanged())return kN48TableInterference;
    // Linux SOC24/HDP7 has no invalidate_hdp callback; do not invent an HDP
    // flush or use MM_INDEX (which writes registers). This WC mapping is read
    // directly after the transfer acknowledgment. CPU fences order reads;
    // they are NOT proof that firmware produced fresh or valid table data.
    const volatile uint8_t*src=dev.bar0+out->vram_offset;
    __asm__ __volatile__("mfence" ::: "memory");
    for(uint32_t i=0;i<NAVI48_PPSMC_TABLE_BYTES;++i)raw[i]=src[i];
    out->cpu_copy_completed=1u;
    __asm__ __volatile__("mfence" ::: "memory");
    bool equal=true;
    for(uint32_t i=0;i<NAVI48_PPSMC_TABLE_BYTES;++i)equal&=raw[i]==src[i];
    __asm__ __volatile__("mfence" ::: "memory");
    out->copies_equal=equal?1u:0u;
    if(!unchanged())return kN48TableInterference;
    if(!equal)return kN48TableCopyChanged;
    out->raw_bytes=NAVI48_PPSMC_TABLE_BYTES;
    // IF33 is newer than the pinned public IF2e layout. Export raw only.
    out->layout_verified=0u;
    return kN48TableNone;
}

static __attribute__((noinline)) kern_return_t
smu_send_msg_with_param_body(const DeviceContext &dev,
                             uint32_t msgId, uint32_t param,
                             uint32_t *outReturn)
{
    // SMU mailbox registers `regMP1_SMN_C2PMSG_*` declare BASE_IDX 1 in
    // upstream mp_14_0_2_offset.h — NOT BASE_IDX 0. Using base[0] (the
    // historical default) routes the writes to a completely different
    // physical register and SMU never responds. Confirmed against
    // upstream `smu_v14_0_send_msg_with_param`.
    if (!dev.ip.isResolved(IPBlock::MP1, /*baseIdx=*/1)) {
        SMU_LOG("MP1 BASE_IDX 1 not resolved — SMU mailbox unreachable");
        return kIOReturnNotReady;
    }

    const uint32_t regMsg   = SOC15_REG_OFFSET_BIDX(dev, IPBlock::MP1, 1,
                                                    MP1Regs::C2PMSG_66);
    const uint32_t regParam = SOC15_REG_OFFSET_BIDX(dev, IPBlock::MP1, 1,
                                                    MP1Regs::C2PMSG_82);
    const uint32_t regResp  = SOC15_REG_OFFSET_BIDX(dev, IPBlock::MP1, 1,
                                                    MP1Regs::C2PMSG_90);

    // [DEVIATION 4] Our RREG32 answers 0xFFFFFFFF for a dword outside
    // the BAR5 mapping and WREG32 silently drops the write — the wait
    // loop below would then read a non-zero "response" that the SMU
    // never wrote. Refuse up front instead.
    uint32_t highDword = regMsg;
    if (regParam > highDword) highDword = regParam;
    if (regResp  > highDword) highDword = regResp;
    if (!dev.rmmio || ((size_t)highDword * 4 + 4) > dev.rmmioSize) {
        SMU_LOG("mailbox dwords out of BAR5 range (msg 0x%x param 0x%x resp 0x%x, rmmio %llu bytes)",
                regMsg, regParam, regResp, (unsigned long long)dev.rmmioSize);
        return kIOReturnNoDevice;
    }

    SMU_LOG("send msg=0x%02x (%s) param=0x%08x [regs msg=0x%05x param=0x%05x resp=0x%05x]",
            msgId, smu_msg_name(msgId), param, regMsg, regParam, regResp);

    if (__atomic_load_n(&gPpsmcEarlyPending, __ATOMIC_ACQUIRE)) {
        const uint32_t late = RREG32(dev, regResp);
        if (!late) {
            smu_boot_dpm_invalidate();
            SMU_LOG("msg=0x%x param=0x%x refused: early query still pending (resp=0); no write", msgId, param);
            return kIOReturnBusy;
        }
        __atomic_store_n(&gPpsmcEarlyPending, 0u, __ATOMIC_RELEASE);
        SMU_LOG("early pending query answered late resp=0x%x; mailbox released", late);
    }
    smu_boot_dpm_before_ppsmc(msgId, param);
    if(msgId==PPSMC::SetDriverDramAddrHigh||msgId==PPSMC::SetDriverDramAddrLow)
        gDriverTableBootAddress.acknowledged=false;
    smu_note_traffic();
    // 1. Clear any stale response.
    WREG32(dev, regResp, 0);
    // 2. Stage the parameter.
    WREG32(dev, regParam, param);
    // 3. Kick.
    WREG32(dev, regMsg, msgId);

    // 4. Wait for SMU to write a non-zero response.
    uint32_t resp = 0;
    if (!smu_wait_for_response(dev, &resp)) {
        smu_boot_dpm_invalidate();
        SMU_LOG("msg=0x%x param=0x%x timeout (no response)", msgId, param);
        return kIOReturnTimeout;
    }

    // 5. Read return value if caller asked. (Only then: the param
    //    register read is part of the reference's MMIO trace exactly
    //    when outReturn != nullptr, so the log below branches rather
    //    than issuing a read of its own.)
    if (outReturn != nullptr) {
        *outReturn = RREG32(dev, regParam);
        SMU_LOG("recv msg=0x%02x (%s) resp=0x%02x (%s) ret=0x%08x",
                msgId, smu_msg_name(msgId), resp, smu_resp_name(resp),
                *outReturn);
    } else {
        SMU_LOG("recv msg=0x%02x (%s) resp=0x%02x (%s)",
                msgId, smu_msg_name(msgId), resp, smu_resp_name(resp));
    }

    if (resp != SMUResp::OK) {
        smu_boot_dpm_invalidate();
        SMU_LOG("msg=0x%x param=0x%x resp=0x%x (not OK)", msgId, param, resp);
        // Translate to a useful errno-ish thing.
        switch (resp) {
        case SMUResp::Failed:           return kIOReturnError;
        case SMUResp::UnknownCmd:       return kIOReturnUnsupported;
        case SMUResp::CmdRejectedPrereq:return kIOReturnNotReady;
        case SMUResp::CmdRejectedBusy:  return kIOReturnBusy;
        default:                        return kIOReturnInternalError;
        }
    }
    return kIOReturnSuccess;
}

kern_return_t
smu_send_msg_with_param(const DeviceContext &dev,
                        uint32_t msgId, uint32_t param,
                        uint32_t *outReturn)
{
    SmuSeq seq;
    if (!seq.held) return kIOReturnNoResources;
    if (g704Initializing) return smu_704_send(dev,msgId,param,outReturn);
    // Never let a second power client silently replace the DP no-switch
    // policy. Boot behaviour is unchanged while no DP owner exists.
    if (smu_dp_policy_owned() || smu_query_probe_owned()) return kIOReturnNotPermitted;
    // The optional tools destination is fixed and boot-owned. Never permit a
    // later caller to replace either half through the legacy address wrapper.
    if (msgId==PPSMC::SetToolsDramAddrHigh || msgId==PPSMC::SetToolsDramAddrLow)
        return kIOReturnNotPermitted;
    // Mailbox liveness is not thermal qualification. Until full setup can
    // qualify the board, retain queries and table I/O plumbing only; no
    // clock, feature, power or table-policy mutation (including unknown IDs).
    switch (msgId) {
    case PPSMC::TestMessage:
    case PPSMC::GetSmuVersion:
    case PPSMC::GetDriverIfVersion:
    case PPSMC::GetRunningSmuFeaturesLow:
    case PPSMC::GetRunningSmuFeaturesHigh:
    case PPSMC::SetDriverDramAddrHigh:
    case PPSMC::SetDriverDramAddrLow:
    case PPSMC::TransferTableSmu2Dram:
    case 0x1fu: // PPSMC GetDpmFreqByIndex, not the DAL opcode.
        break;
    default:
        return kIOReturnNotReady;
    }
    return smu_send_msg_with_param_body(dev, msgId, param, outReturn);
}

// 687: the DP owner's PPSMC path. smu_send_msg_with_param refuses while the
// DP policy is owned, so this is the only PPSMC writer then. The caller holds
// the DP lease; this admits identity queries and the UCLK floor only,
// requires an idle mailbox, never retries, and latches an unanswered request
// so no later PPSMC write overwrites it.
kern_return_t
smu_dp_ppsmc_send(const DeviceContext &dev, uint32_t msgId, uint32_t param,
                  uint64_t budgetUs, uint32_t *outReturn, bool *sent)
{
    if (sent) *sent = false;
    const uint32_t clock = param >> 16, value = param & 0xffffu;
    const bool allowed = ((msgId == PPSMC::GetSmuVersion || msgId == PPSMC::GetDriverIfVersion) && !param) ||
        (msgId == 0x1bu && clock == 2u && value && value != 0xffffu) ||
        smu_dp_thermal_query_allowed(msgId,param);
    if (!allowed || !budgetUs || budgetUs > 1000000u) return kIOReturnNotPermitted;
    SmuSeq seq;
    if (!seq.held) return kIOReturnNoResources;
    if (smu_query_probe_owned()) return kIOReturnNotPermitted;
    if (!dev.smuOnline || !dev.ip.isResolved(IPBlock::MP1, 1)) return kIOReturnNotReady;
    // The known late UCLK handshake can hang with HDMI165 active. The160
    // trial must inherit the acknowledged boot1258 floor; never resend it.
    if (msgId == 0x1bu) return kIOReturnNotReady;
    const uint32_t regMsg  = SOC15_REG_OFFSET_BIDX(dev, IPBlock::MP1, 1, MP1Regs::C2PMSG_66);
    const uint32_t regArg  = SOC15_REG_OFFSET_BIDX(dev, IPBlock::MP1, 1, MP1Regs::C2PMSG_82);
    const uint32_t regResp = SOC15_REG_OFFSET_BIDX(dev, IPBlock::MP1, 1, MP1Regs::C2PMSG_90);
    if (regMsg != n48dal::kPpsmcMsg || regArg != n48dal::kPpsmcArg || regResp != n48dal::kPpsmcResp ||
        !dev.rmmio || (uint64_t)regResp * 4u + 4u > dev.rmmioSize) return kIOReturnNoDevice;
    if (__atomic_load_n(&gPpsmcEarlyPending, __ATOMIC_ACQUIRE) || RREG32(dev, regResp) != SMUResp::OK)
        return kIOReturnBusy;
    const uint64_t start = probe_now_us();
    smu_boot_dpm_before_ppsmc(msgId, param);
    smu_note_traffic();
    if (sent) *sent = true;
    WREG32(dev, regResp, 0);
    WREG32(dev, regArg, param);
    WREG32(dev, regMsg, msgId);
    uint32_t resp = 0;
    for (;;) {
        resp = RREG32(dev, regResp);
        if (resp || probe_now_us() - start >= budgetUs) break;
        IOSleep(1);
    }
    const uint32_t ret = RREG32(dev, regArg);
    SMU_LOG("DP-PPSMC msg=0x%x param=0x%x resp=0x%x ret=0x%x us=%llu",
            msgId, param, resp, ret, probe_now_us() - start);
    if (!resp) {
        __atomic_store_n(&gPpsmcEarlyPending, 1u, __ATOMIC_RELEASE);
        smu_boot_dpm_invalidate();
        return kIOReturnTimeout;
    }
    if (resp != SMUResp::OK) { smu_boot_dpm_invalidate(); return kIOReturnError; }
    if (outReturn) *outReturn = ret;
    return kIOReturnSuccess;
}

kern_return_t
smu_send_msg(const DeviceContext &dev, uint32_t msgId)
{
    return smu_send_msg_with_param(dev, msgId, 0, nullptr);
}

kern_return_t
smu_test_message(const DeviceContext &dev, uint32_t *outEcho)
{
    // SMU echoes back param+1.
    const uint32_t param = 0xABCD0001u;
    uint32_t echoed = 0;
    kern_return_t ret = smu_send_msg_with_param(dev, PPSMC::TestMessage,
                                                param, &echoed);
    if (outEcho) *outEcho = echoed;
    if (ret != kIOReturnSuccess) return ret;
    if (echoed != param + 1) {
        SMU_LOG("test_message: bad echo (sent 0x%x got 0x%x)",
                param, echoed);
        return kIOReturnInternalError;
    }
    SMU_LOG("test_message: ok (echo 0x%x)", echoed);
    return kIOReturnSuccess;
}

//
// SMU table-transfer wrappers — see amdgpu_smu.h for shape.
// Linux equivalents live in smu_v14_0.c (smu_v14_0_set_driver_table_location,
// smu_v14_0_set_tool_table_location, smu_v14_0_transfer_table_*).
//
kern_return_t
smu_set_driver_dram_addr(const DeviceContext &dev, uint64_t bus_addr)
{
    kern_return_t r = smu_send_msg_with_param(
        dev, PPSMCTable::SetDriverDramAddrHigh,
        static_cast<uint32_t>(bus_addr >> 32), nullptr);
    if (r != kIOReturnSuccess) return r;
    return smu_send_msg_with_param(
        dev, PPSMCTable::SetDriverDramAddrLow,
        static_cast<uint32_t>(bus_addr & 0xFFFFFFFFu), nullptr);
}

kern_return_t
smu_set_tools_dram_addr(const DeviceContext &dev, uint64_t bus_addr)
{
    kern_return_t r = smu_send_msg_with_param(
        dev, PPSMCTable::SetToolsDramAddrHigh,
        static_cast<uint32_t>(bus_addr >> 32), nullptr);
    if (r != kIOReturnSuccess) return r;
    return smu_send_msg_with_param(
        dev, PPSMCTable::SetToolsDramAddrLow,
        static_cast<uint32_t>(bus_addr & 0xFFFFFFFFu), nullptr);
}

kern_return_t
smu_transfer_table_dram_to_smu(const DeviceContext &dev, uint32_t table_id)
{
    return smu_send_msg_with_param(dev,
                                   PPSMCTable::TransferTableDram2Smu,
                                   table_id, nullptr);
}

kern_return_t
smu_transfer_table_smu_to_dram(const DeviceContext &dev, uint32_t table_id)
{
    return smu_send_msg_with_param(dev,
                                   PPSMCTable::TransferTableSmu2Dram,
                                   table_id, nullptr);
}

kern_return_t
smu_get_version(const DeviceContext &dev, uint32_t *outVer)
{
    uint32_t v = 0;
    kern_return_t ret = smu_send_msg_with_param(dev, PPSMC::GetSmuVersion,
                                                0, &v);
    if (outVer) *outVer = v;
    if (ret == kIOReturnSuccess) {
        SMU_LOG("smu_version: %u.%u.%u.%u",
                (v >> 24) & 0xFF, (v >> 16) & 0xFF,
                (v >>  8) & 0xFF,  v        & 0xFF);
    }
    return ret;
}

// [ADDED] The reference sends this message inline in smc_hw_setup;
// broken out so a read-only probe can ask for it too. Same message,
// same param, same handling (logged, never fatal to the caller unless
// the mailbox itself failed).
kern_return_t
smu_get_driver_if_version(const DeviceContext &dev, uint32_t *outVer)
{
    uint32_t v = 0;
    kern_return_t ret = smu_send_msg_with_param(dev, PPSMC::GetDriverIfVersion,
                                                0, &v);
    if (outVer) *outVer = v;
    if (ret == kIOReturnSuccess) {
        SMU_LOG("driver_if_version: 0x%x", v);
    }
    return ret;
}

//============================================================
// Driver-table VRAM slot. [DEVIATION 2/3] — see the file header
// and amdgpu_smu.h. Fixed offset because DeviceContext has no
// VRAMBumpAllocator and PSPContext does not exist in this kext yet.
//============================================================

uint64_t
smu_driver_table_mc(const DeviceContext &dev)
{
    // Refuse rather than guess when the context has no VRAM geometry —
    // a caller in that position must pass its own MC address.
    if (dev.vramMcBase == 0 || dev.vramLimit == 0) return 0;
    const uint64_t off = dev.vramBase + kSMUDriverTableVRAMOffset;
    if (off + kSMUDriverTableSize > dev.vramLimit) return 0;
    return dev.vramMC(off);
}

#include "kernel_smu_704_boot.inc"
#include "kernel_capture_legacy.inc"

void smu_metrics_invalidate(DeviceContext &dev)
{
    n48dm::observe_close({reinterpret_cast<uintptr_t>(&dev), __atomic_load_n(&dev.smuMetrics.generation, __ATOMIC_ACQUIRE)});
    auto &generation = dev.smuMetrics.generation;
    uint64_t current = __atomic_load_n(&generation, __ATOMIC_ACQUIRE);
    while (current != UINT64_MAX &&
           !__atomic_compare_exchange_n(&generation, &current, current + 1u, false,
                                        __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) {}
}

//============================================================
// smu_smc_hw_setup — metadata preflight only until thermal qualification.
// Board COMBO, fan/thermal policy and host alerts/shutdown are not qualified.
// Refuse before touching the table or policy; mailbox ACKs are not readiness.
// Keep the public arguments for callers, but a supplied table address cannot
// bypass this gate. No automatic retry, recovery or feature-disable is added.
//============================================================

kern_return_t
smu_smc_hw_setup(DeviceContext &dev, const SmuScpmPolicy &scpm,
                 uint64_t driver_table_mc, uint32_t pmfwVersion,
                 uint32_t driverIfVersion)
{
    smu_metrics_invalidate(dev);
    SmuSeq lifecycleSequence;
    dev.smuOnline = false;
    if (!lifecycleSequence.held) return kIOReturnNoResources;
    if (__atomic_load_n(&dev.smuMetrics.generation, __ATOMIC_ACQUIRE) == UINT64_MAX)
        return kIOReturnNotReady;
    smu_boot_dpm_invalidate();
    {
        SmuSeq provenanceSequence;
        if (!provenanceSequence.held) return kIOReturnNoResources;
        gDriverTableBootAddress.acknowledged = false;
    }
    SMU_LOG("smc_hw_setup: PMFW=%#x driver-IF=%#x SCPM read=%u raw=%#x requested_table=%#llx",
            pmfwVersion, driverIfVersion, (unsigned)scpm.entryRead, scpm.rawStatus,
            (unsigned long long)driver_table_mc);
    if (!scpm.entryRead || scpm.rawStatus > 2u) return kIOReturnNotReady;

    uint32_t if_ver = 0;
    kern_return_t r = smu_get_driver_if_version(dev, &if_ver);
    if (r != kIOReturnSuccess) return r;
    if (if_ver != kSMUDriverIfVersion_14_0_2 ||
        (driverIfVersion && driverIfVersion != if_ver)) return kIOReturnUnsupported;

    // There is no qualified thermal-ready path yet. Stop before table clearing,
    // address programming, PPTable/calibration or any feature/power policy change.
    SMU_LOG("smc_hw_setup: blocked before table/policy changes; thermal qualification missing");
    return kIOReturnNotReady;
}

//============================================================
// [ADDED] smu_hw_init — the SMU IP block's hw_init. Body ported from
// `case BringupStage::SMUInit` in the reference's amdgpu_init.cpp:785,
// which is not ported into this kext yet.
//
// Basic mode only queries the mailbox (as surveySMU does). Full mode calls
// the metadata preflight above and cannot report ready without qualification.
//============================================================

kern_return_t
smu_hw_init(DeviceContext &dev, bool runSmcHwSetup, const SmuScpmPolicy &scpm)
{
    smu_metrics_invalidate(dev);
    SmuSeq lifecycleSequence;
    dev.smuOnline = false;
    if (!lifecycleSequence.held) return kIOReturnNoResources;
    const bool compat = runSmcHwSetup && smu_704_requested(dev);
    Smu704InitAttempt attempt(dev,compat);
    if (compat && !attempt.admitted) return kIOReturnNotReady;
    const uint64_t generation = __atomic_load_n(&dev.smuMetrics.generation, __ATOMIC_ACQUIRE);
    if (generation == UINT64_MAX) return kIOReturnNotReady;
    n48dm::InitObservation displayMemory({reinterpret_cast<uintptr_t>(&dev),generation});
    smu_boot_dpm_invalidate();
    uint32_t echo = 0;
    kern_return_t r = smu_test_message(dev, &echo);
    if (r != kIOReturnSuccess) return r;
    uint32_t ver = 0, ifver = 0;
    r = smu_get_version(dev, &ver);
    if (r != kIOReturnSuccess) return r;
    r = smu_get_driver_if_version(dev, &ifver);
    if (r != kIOReturnSuccess) return r;
    if (runSmcHwSetup) {
        // The compatibility path does not re-invalidate the lifecycle
        // generation and never interprets the IF2e metrics structure.
        r = compat ? smu_704_setup(dev,scpm,ver,ifver) :
                     smu_smc_hw_setup(dev, scpm, 0, ver, ifver);
        if (r != kIOReturnSuccess) {
            SMU_LOG("hw_init: smc_hw_setup failed kr=0x%x; bring-up stopped", (unsigned)r);
            return r;
        }
    }
    if (__atomic_load_n(&dev.smuMetrics.generation, __ATOMIC_ACQUIRE) != generation)
        return kIOReturnNotReady;
    // A new explicit lifecycle starts without any trusted telemetry sample.
    dev.smuMetrics.counter = 0;
    dev.smuMetrics.hasBaseline = false;
    dev.smuMetrics.regressed = false;
    dev.smuMetrics.activeGeneration = generation;
    // Basic mode proves mailbox liveness only, never thermal readiness.
    dev.smuOnline = true;
    displayMemory.complete();
    SMU_LOG("hw_init: mailbox online (pmfw %#x, if %#x, full=%u)", ver, ifver, (unsigned)runSmcHwSetup);
    return kIOReturnSuccess;
}

//============================================================
// [ADDED] Feature control + GFXCLK clamps, ported from the
// reference's user-client handlers (dext/MacAMDGPU.cpp:1586 and
// :1608). Message ids, param encoding, order and the MHz table are
// unchanged; only the IOUserClient plumbing was dropped.
//============================================================

kern_return_t
smu_disable_all_features(const DeviceContext &dev)
{
    // v0.1.24 — turn DPM off via PMFW. Without a chip-specific
    // fan curve (smu_set_default_dpm_table), PMFW defaults fan to
    // MAX when DPM is enabled. Sending DisableAllSmuFeatures parks
    // it and the fan drops to idle. Reverse by re-running
    // smu_smc_hw_setup (which re-sends EnableAllSmuFeatures).
    if (!dev.smuOnline) return kIOReturnNotReady;
    kern_return_t r = smu_send_msg(dev, PPSMC::DisableAllSmuFeatures);
    SMU_LOG("disable_all_features: kr=0x%x", (unsigned)r);
    return r;
}

kern_return_t
smu_set_soft_freq_range(const DeviceContext &dev, uint32_t clk_id,
                        uint32_t min_mhz, uint32_t max_mhz)
{
    // Encoding per upstream smu_v14_0_set_soft_freq_limited_range
    // (smu_v14_0.c:1099): param = (clk_id << 16) | freq_mhz.
    if (!dev.smuOnline) return kIOReturnNotReady;
    kern_return_t firstErr = kIOReturnSuccess;

    // SetSoftMaxByFreq first (upstream order).
    if (max_mhz != 0) {
        uint32_t param = (clk_id << 16) | (max_mhz & 0xFFFFu);
        kern_return_t r = smu_send_msg_with_param(
            dev, PPSMC::SetSoftMaxByFreq, param, nullptr);
        SMU_LOG("set_soft_freq_range: SetSoftMaxByFreq(clk %u, %u MHz) kr=0x%x",
                clk_id, max_mhz, (unsigned)r);
        if (r != kIOReturnSuccess && firstErr == kIOReturnSuccess) firstErr = r;
    }
    // Then SetSoftMinByFreq. min_mhz == 0 is a meaningful value here
    // ("unclamp the lower bound"), so the caller decides by passing it;
    // smu_set_power_state() reproduces the reference's exact choices.
    {
        uint32_t param = (clk_id << 16) | (min_mhz & 0xFFFFu);
        kern_return_t r = smu_send_msg_with_param(
            dev, PPSMC::SetSoftMinByFreq, param, nullptr);
        SMU_LOG("set_soft_freq_range: SetSoftMinByFreq(clk %u, %u MHz) kr=0x%x",
                clk_id, min_mhz, (unsigned)r);
        if (r != kIOReturnSuccess && firstErr == kIOReturnSuccess) firstErr = r;
    }
    return firstErr;
}

kern_return_t
smu_set_power_state(const DeviceContext &dev, uint32_t state)
{
    // v0.1.29 — per-state GFXCLK soft-clamp via PMFW.
    //
    // Maps a coarse "power state" (auto / low / nominal / high / peak)
    // to a pair of SetSoftMin/MaxByFreq PMFW messages on PPCLK_GFXCLK
    // (clk_id=0 on v14).
    if (!dev.smuOnline) return kIOReturnNotReady;

    // Build (min_mhz, max_mhz). Zero means "skip that side".
    // 0xFFFF means "PMFW pick" (passed through unchanged into the
    // low 16 bits of the param).
    uint32_t min_mhz = 0, max_mhz = 0;
    bool sendMin = true;
    switch (state) {
    case SMUPowerState::Auto:
        min_mhz = 0;       // SetSoftMin(0)   → unclamp lower bound
        max_mhz = 0xFFFFu; // SetSoftMax(FFFF)→ PMFW pick
        break;
    case SMUPowerState::Low:
        min_mhz = 0;
        max_mhz = 200;
        break;
    case SMUPowerState::Nominal:
        // Same as auto.
        min_mhz = 0;
        max_mhz = 0xFFFFu;
        break;
    case SMUPowerState::High:
        min_mhz = 1500;
        max_mhz = 0;       // leave max alone
        break;
    case SMUPowerState::Peak:
        min_mhz = 2400;
        max_mhz = 2400;
        break;
    default:
        SMU_LOG("set_power_state: bad state=%u", state);
        return kIOReturnBadArgument;
    }
    // Reference gating: min is sent when it is non-zero, or for the two
    // states that deliberately clamp the lower bound back to zero.
    sendMin = (min_mhz != 0) ||
              (state == SMUPowerState::Auto) ||
              (state == SMUPowerState::Nominal);

    const uint32_t clk_id = PPCLK::GFXCLK;  // 0
    kern_return_t firstErr = kIOReturnSuccess;

    if (max_mhz != 0) {
        uint32_t param = (clk_id << 16) | (max_mhz & 0xFFFFu);
        kern_return_t r = smu_send_msg_with_param(
            dev, PPSMC::SetSoftMaxByFreq, param, nullptr);
        SMU_LOG("set_power_state: SetSoftMaxByFreq(GFXCLK,%u) kr=0x%x",
                max_mhz, (unsigned)r);
        if (r != kIOReturnSuccess && firstErr == kIOReturnSuccess) firstErr = r;
    }
    if (sendMin) {
        uint32_t param = (clk_id << 16) | (min_mhz & 0xFFFFu);
        kern_return_t r = smu_send_msg_with_param(
            dev, PPSMC::SetSoftMinByFreq, param, nullptr);
        SMU_LOG("set_power_state: SetSoftMinByFreq(GFXCLK,%u) kr=0x%x",
                min_mhz, (unsigned)r);
        if (r != kIOReturnSuccess && firstErr == kIOReturnSuccess) firstErr = r;
    }

    SMU_LOG("set_power_state: state=%u min=%u max=%u kr=0x%x",
            state, min_mhz, max_mhz, (unsigned)firstErr);
    return firstErr;
}


//=====================================================================
//  smu_read_metrics — TransferTableSmu2Dram(TABLE_SMU_METRICS) + copy
//=====================================================================
kern_return_t
smu_read_metrics(const DeviceContext &dev, SmuMetricsResult *out)
{
    if (out == nullptr) return kIOReturnBadArgument;
    *out = SmuMetricsResult{};
    SmuSeq metricsSequence;
    if (!metricsSequence.held) return kIOReturnNoResources;
    auto &history = dev.smuMetrics;
    const uint64_t generation = __atomic_load_n(&history.generation, __ATOMIC_ACQUIRE);
    if (!generation || generation == UINT64_MAX ||
        history.activeGeneration != generation || history.regressed)
        return kIOReturnNotReady;
    const auto current = [&]() {
        return __atomic_load_n(&history.generation, __ATOMIC_ACQUIRE) == generation;
    };
    kern_return_t r = smu_get_driver_if_version(dev, &out->if_version);
    if (r != kIOReturnSuccess) return r;
    out->layout_verified = out->if_version == kSMUDriverIfVersion_14_0_2;
    if (!out->layout_verified) return kIOReturnUnsupported;
    if (smu_driver_table_mc(dev) == 0 || !current()) return kIOReturnNotReady;
    r = smu_transfer_table_smu_to_dram(dev, kSMUTableMetrics);
    if (r != kIOReturnSuccess) return r;
    if (!current()) return kIOReturnNotReady;

    const uint64_t off = dev.vramBase + kSMUDriverTableVRAMOffset;
    constexpr uint64_t counterOffset = __builtin_offsetof(SmuMetrics, MetricsCounter);
    const uint32_t before = RVRAM32_via_mm(dev, off + counterOffset);
    SmuMetrics sample{};
    auto *dst = reinterpret_cast<uint32_t *>(&sample);
    for (uint32_t i = 0; i < sizeof(SmuMetrics) / 4; i++) {
        if (!current()) return kIOReturnNotReady;
        dst[i] = RVRAM32_via_mm(dev, off + i * 4);
    }
    if (!current()) return kIOReturnNotReady;
    const uint32_t after = RVRAM32_via_mm(dev, off + counterOffset);
    if (!current() || before != sample.MetricsCounter || after != before)
        return kIOReturnNotReady;

    const uint32_t gfx = sample.CurrClock[SMUClk::GFXCLK];
    const uint32_t mem = sample.CurrClock[SMUClk::UCLK];
    const uint32_t edge = sample.AvgTemperature[SMUTemp::EDGE];
    const uint32_t hot = sample.AvgTemperature[SMUTemp::HOTSPOT];
    const uint32_t memTemp = sample.AvgTemperature[SMUTemp::MEM];
    // Counter/metadata changes alone cannot turn an empty measurement into data.
    const bool plausible = (gfx || mem || edge || hot || memTemp) &&
        gfx <= 4000 && mem <= 4000 && edge <= 125 && hot <= 125 && hot >= edge &&
        memTemp <= 125 && sample.AvgFanPwm <= 100 &&
        sample.AverageGfxActivity <= 100 && sample.AverageUclkActivity <= 100;
    if (!plausible) return kIOReturnNotReady;
    if (!history.hasBaseline) {
        history.counter = after;
        history.hasBaseline = true;
        return kIOReturnNotReady;
    }
    // The published firmware header does not qualify rollover/reset semantics.
    // Reject regression until explicit init; do not guess modular ordering.
    if (after < history.counter) history.regressed = true;
    if (history.regressed || after == history.counter || !current())
        return kIOReturnNotReady;
    history.counter = after;
    out->metrics = sample;
    out->values_plausible = true;
    out->counter_advanced = true;
    return kIOReturnSuccess;
}

void
smu_log_metrics(const SmuMetricsResult &res)
{
    const SmuMetrics &m = res.metrics;
    if (!res.layout_verified) {
        SMU_LOG("metrics: PMFW driver-IF version %#x, this build's SmuMetrics layout "
                "is the %#x one (upstream pins that for SMU 14.0.2 and 14.0.3). The "
                "firmware is newer than any published header, so treat the decode "
                "below as UNVERIFIED: offset-0 fields are probably right, deeper "
                "ones may have shifted. Plausibility check: %s.",
                res.if_version, kSMUDriverIfVersion_14_0_2,
                res.values_plausible ? "passed" : "FAILED");
    }
    SMU_LOG("metrics: gfx %u MHz, soc %u MHz, mem %u MHz, fclk %u MHz (counter %u)",
            m.CurrClock[SMUClk::GFXCLK], m.CurrClock[SMUClk::SOCCLK],
            m.CurrClock[SMUClk::UCLK],   m.CurrClock[SMUClk::FCLK],
            m.MetricsCounter);
    SMU_LOG("metrics: temps edge %u C, hotspot %u C, mem %u C | fan %u rpm (%u%% pwm)",
            m.AvgTemperature[SMUTemp::EDGE], m.AvgTemperature[SMUTemp::HOTSPOT],
            m.AvgTemperature[SMUTemp::MEM], m.AvgFanRpm, m.AvgFanPwm);
    SMU_LOG("metrics: socket %u W, board %u W, gfx busy %u%%, mem busy %u%%, PCIe gen %u x%u",
            m.AverageSocketPower, m.AverageTotalBoardPower,
            m.AverageGfxActivity, m.AverageUclkActivity,
            m.PcieRate, m.PcieWidth);

    // Raw dump so the layout can be re-derived by eye against a known state.
    const uint32_t *w = reinterpret_cast<const uint32_t *>(&m);
    for (uint32_t i = 0; i < 32; i += 8) {
        SMU_LOG("metrics raw[%02u..%02u]: %08x %08x %08x %08x %08x %08x %08x %08x",
                i, i + 7, w[i], w[i+1], w[i+2], w[i+3], w[i+4], w[i+5], w[i+6], w[i+7]);
    }
}

#include "kernel_live_telemetry.inc"
#include "kernel_smu_dp_thermal.inc"
#include "kernel_smu_observe.inc"
} // namespace amdgpu

// Diagnostic extension: one fixed firmware-to-driver transfer, never a setter.
#include "smu_diag_pure.h"
namespace amdgpu {
kern_return_t smu_read_clock_diag(const DeviceContext &dev, Navi48ClockDiag *out) {
    if (!out) return kIOReturnBadArgument;
    *out = Navi48ClockDiag{};
    SmuSeq sequence;
    if (!sequence.held) return kIOReturnNoResources;
    // Serializes the capture and every PPSMC sender. No transfer is retried.
    static n48diag::State state{};
    if (!dev.smuOnline || !dev.ip.isResolved(IPBlock::MP1, 1) ||
        !smu_driver_table_mc(dev)) return kIOReturnNotReady;
    const uint64_t offset = dev.vramBase + kSMUDriverTableVRAMOffset;
    if (offset < dev.vramBase || offset + n48diag::kWords * 4 > dev.vramLimit)
        return kIOReturnNotReady;
    struct Transport {
        const DeviceContext &dev;
        uint64_t offset;
        kern_return_t last = kIOReturnSuccess;
        bool timed_out() { return last == kIOReturnTimeout; }
        uint64_t generation() { return __atomic_load_n(&gPpsmcGeneration, __ATOMIC_SEQ_CST); }
        uint32_t message() {
            return RREG32(dev, SOC15_REG_OFFSET_BIDX(dev, IPBlock::MP1, 1, MP1Regs::C2PMSG_66));
        }
        uint32_t response() {
            return RREG32(dev, SOC15_REG_OFFSET_BIDX(dev, IPBlock::MP1, 1, MP1Regs::C2PMSG_90));
        }
        bool send(uint32_t msg, uint32_t param, uint32_t &reply) {
            last = smu_send_msg_with_param(dev, msg, param, &reply);
            return last == kIOReturnSuccess;
        }
        bool read(uint32_t *words, uint32_t count) {
            for (uint32_t i = 0; i < count; ++i)
                words[i] = RVRAM32_via_mm(dev, offset + i * 4);
            return true;
        }
    } transport{dev, offset};
    const auto status = n48diag::capture(transport, state);
    out->version = 2;
    out->size = sizeof(*out);
    out->status = status;
    out->firmware = state.data.firmware;
    out->interface_version = state.data.interface_version;
    out->usable_vram_bytes = dev.vramSizeBytes;
    out->mapped_aperture_bytes = dev.bar0Size;
    // Raw layout remains unverified for IF 0x33 even after a completed transfer.
    if (status == n48diag::Ready) {
        out->layout_verified = state.data.interface_version == 0x2e;
        out->raw_bytes = sizeof(state.data.words);
        memcpy(out->raw_driver_info, state.data.words, sizeof(state.data.words));
    }
    return kIOReturnSuccess;
}
// 0.1.29 (S3 resume, NVRAM navi48-s3=1 boots only): after a system sleep the SMU is as at a cold power-on; the driver runs its start
// again, and every "attempted once this boot" latch of the SMU start goes back to its boot value (zero: these are file-scope statics
// that start at zero in every boot). The quarantine of a mailbox in doubt (g704Blocked) is cleared too: the firmware it was about
// was lost with the power. Called only from the resume path, before the ladder runs again.
template <class T> static void s3_pristine(T &g) { static const T kPristine{}; g = kPristine; }
void smu_resume_rearm()
{
    g704Attempted = 0; g704Blocked = 0; g704Initializing = false; g704PolicyAdmitted = false; g704Table = 0;
    g704ToolsAttempted = false; g704ToolsMC = 0; g704IdleClampAck = false; g704ClampWaived = false;
    g704FixedMemoryAttempted = false;
    gEarlyUclkAttempted = 0; gEarlyDalAttempted = 0; gEarlyDalBlocked = 0; s3_pristine(gEarlyDalState);
    gClockCaptureAttempted = 0; gClockCaptureBlocked = 0; gBootDpmPowerChanged = 0;
    gDisplayClockRefreshAttempted = 0;      // 0.1.31: the display clock refresh of the start is one attempt per start
    // 0.1.32: the reports of the start's table steps are "one per start" too (their functions refuse when the report is not Absent, which
    // stopped the 0.1.31 resume right after EnableAllSmuFeatures): fan / Zero RPM tables (so the user's fan curve is sent again), the
    // board probe, the fixed-memory record, the UCLK floor receipt and the clock capture.
    // 0.1.33: from static pristine copies, NOT from temporaries: the reports hold raw table bytes, and 0.1.32's "g = T{}" put 37 KiB of them
    // on the 16 KiB kernel stack (panic in this function's stack probe, one second after the wake).
    s3_pristine(gZeroRpmProbe); gZeroRpmProbePublished = 0; gZeroRpmKept = 0;
    s3_pristine(gZeroRpmOverride); gZeroRpmOverridePublished = 0;
    s3_pristine(gFanGeneric); gFanGenericPublished = 0;
    s3_pristine(gBoardBootReport); gBoardBootPublished = 0; s3_pristine(gBoardBootSeries); gBoardBootSeriesPublished = 0;
    s3_pristine(g704FixedMemoryState);
    gBootUclkFloorMhz = 0; s3_pristine(gBootUclkReceipt); gBootDpmReady = 0; gPpsmcEarlyPending = 0;
    gClockCapturePublished = 0; s3_pristine(gClockCaptureReport);
    extern uint32_t dal_dp_memory_owner_raw();
    SMU_LOG("s3resume: SMU start latches back to their boot values; reservations of this boot (ignored by the resume ladder): DP policy token %#x, query probe %u, live metrics fault %u, early UCLK blocked %u, VCN power %u",
            dal_dp_memory_owner_raw(), __atomic_load_n(&gQueryProbeOwned,__ATOMIC_ACQUIRE), __atomic_load_n(&gLiveMetricsFault,__ATOMIC_ACQUIRE),
            __atomic_load_n(&gEarlyUclkBlocked,__ATOMIC_ACQUIRE), n48vcnrt::powerReserved() ? 1u : 0u);
    __atomic_store_n(&gSmuResumeLadder, 1u, __ATOMIC_RELEASE);
}
void smu_resume_done()
{
    __atomic_store_n(&gSmuResumeLadder, 0u, __ATOMIC_RELEASE);
    SMU_LOG("s3resume: the ladder is over: the reservations of this boot count again (DP policy %u, query probe %u)", smu_dp_policy_owned() ? 1u : 0u, smu_query_probe_owned() ? 1u : 0u);
}
} // namespace amdgpu
