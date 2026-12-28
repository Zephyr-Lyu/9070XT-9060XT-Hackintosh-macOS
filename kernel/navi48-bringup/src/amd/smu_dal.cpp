// VCN50-BEGIN
#include "vcn50.h"
// VCN50-END
//
//  smu_dal.cpp - native step S2-DISPCLK (kext 0.0.604). See smu_dal.h for the shape, smu_dal_pure.h for every decision (allowlist, DID -> MHz,
//  verdict rules, the stop latch; host-tested by tests/native_s2_dal_test.cpp, which drives the same pure functions) and
//  an internal design note for the experiment.
//
//  What this file WRITES: the three DAL mailbox dwords (RESP 0x16274, ARG 0x16273, MSG 0x1628A) and nothing else - no clock register, no
//  display register. Everything it reads (CLK0 PLL_REQ / DFS_CNTL x2, DENTIST_DISPCLK_CNTL, the OTG frame counter through the scanout status
//  code) is read-only. It never sends a message the allowlist (allow_check) refuses, never sends with RESP == 0, never spins without an IOSleep,
//  and never runs from the interrupt handler or under a display lock (its only caller is the N48N selector 15 on a user-client thread).
//
// VCN43-BEGIN
#include "vcn_runtime.h"
// VCN43-END
#include <string.h>
#include <stddef.h>
#include <IOKit/IOLib.h>
#include <kern/clock.h>
#include <libkern/OSAtomic.h>
#include <pexpert/pexpert.h>

#include "smu_dal.h"
#include "smu_dp_thermal_api.h"
#include "smu_live_telemetry_api.h"
#include "smu_dal_pure.h"
#include "smu_dp_clock.h"
#include "smu_dp_shared_policy.h"
#include "navi48_dp_dto_io.hpp"
#include "navi48_dp_shared_clock_binding.h"
#include "hdmi_clock_reservation.h"
#include "dpm_query_pure.h"
#include "smu_late_dal.h"
#include "amdgpu_smu.h"
#include "display_memory_observer.h"
#include "smu_display_clock_api.h"
#include "smu_704_boot.h"
#include "amdgpu_log.h"
#include "native_s1b.h"
#include "../dcn/navi48_dcn.hpp"

#define DAL_LOG(fmt, ...) AMDGPU_LOG("dal", fmt, ##__VA_ARGS__)

namespace amdgpu {

using namespace n48dal;

// Per-boot state: what E1b recorded (the DPM maxima the allowlist bounds a hard-min by) and the sticky stop latch. Zero-initialised: nothing recorded, not stopped.
struct DalState { bool e1bOk; uint32_t max[2]; Latch latch; };
static DalState gDal;
// The mailbox OWNER word (was gBusy). 0 idle, 1 a DAL step runs, 2 the mode trial's clock hold (P4) holds the mailbox. dal_busy() is owner 1 ONLY, so the mode trial that owns a hold
// is not denied by its own hold (F9: mt_in_use() is true while dal_busy()); a DAL step and a hold refuse each other through the compare-and-swaps below.
static uint32_t gDalOwner;
static HdmiReservation gHdmiClockReservation;
static n48dpclock::Control gDpClock;
static n48dpmem::State gDpMemory;
static DeviceContext *gDpMemoryDev;
static bool gDpMemorySending;
static uint32_t gDpMemoryOwner;
static uint32_t gPpsmcProbeSending;
bool smu_dp_policy_owned(){return !__atomic_load_n(&gSmuResumeLadder,__ATOMIC_ACQUIRE)&&__atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE)!=0;}
uint32_t dal_dp_memory_owner_raw(){return __atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE);}   // For the resume (its log, s3RestFloorsFirstImpl)
bool dal_ppsmc_probe_sending(){
 return __atomic_load_n(&gPpsmcProbeSending,__ATOMIC_ACQUIRE)==1u&&
        __atomic_load_n(&gDalOwner,__ATOMIC_SEQ_CST)==kOwnerDal;
}
bool dal_ppsmc_table_sending(){
 return __atomic_load_n(&gPpsmcProbeSending,__ATOMIC_ACQUIRE)==2u&&
        __atomic_load_n(&gDalOwner,__ATOMIC_SEQ_CST)==kOwnerDal;
}
// Boot tables describe capability, not a current mailbox receipt. Their
// private epoch must survive until every owned policy/clock operation.
static bool dp_memory_capabilities_current(){
 return !gDpMemory.capabilityEpoch || (gDpMemoryDev &&
// REVIEW 934-BEGIN
  smu_boot_dpm_current_held(*gDpMemoryDev,gDpMemory.capabilityEpoch));
#if 0
// REVIEW 934-END
  smu_boot_dpm_current(*gDpMemoryDev,gDpMemory.capabilityEpoch));
// REVIEW 934-BEGIN
#endif
// REVIEW 934-END
}
static bool dp_memory_held(uint32_t token){
 if(gDpMemory.phase!=n48dpmem::Phase::Held||gDpMemory.first!=n48dpmem::Fault::None||gDpMemory.token!=token)return false;
 if(!dp_memory_capabilities_current())return n48dpmem::fail(gDpMemory,n48dpmem::Fault::Interference);
 if(!dal_hdmi_owned(token))return n48dpmem::fail(gDpMemory,n48dpmem::Fault::Owner);
 if(smu_traffic_serial()!=gDpMemory.receipt)return n48dpmem::fail(gDpMemory,n48dpmem::Fault::Interference);
 return true;
}
// Tables originate either in this transaction's DAL queries or in the
// complete, still-current early boot snapshot. Fresh owned DAL qualification
// and policy ACKs are mandatory in both cases; no historical JSON/maxima.
static bool dp_clock_tables(uint32_t token){
 const auto&d=gDpMemory.disp;const auto&p=gDpMemory.dpp;
 return token&&dp_memory_capabilities_current()&&gDpMemory.token==token&&gDpMemory.phase==n48dpmem::Phase::Held&&
  gDpMemory.first==n48dpmem::Fault::None&&d.count&&d.count<=n48dpmem::MaxLevels&&
  p.count&&p.count<=n48dpmem::MaxLevels&&d.mhz[d.count-1]>=621u&&p.mhz[p.count-1]>=600u;
}
static bool dp_memory_message(uint32_t msg,uint32_t p){
 using namespace n48dpmem;
 const auto phase=gDpMemory.phase;
 if(phase==Phase::Querying){
  if(msg==GetVersion||msg==GetInterface||msg==GetHeader)return p==0;
  // Full early-table mode admits only fresh identity/status here. Never fall
  // back to a late GetDpm query after choosing the boot-capability path.
  if(gDpMemory.capabilityEpoch)return msg==Status&&p==0;
  return msg==GetDpm&&((p>>16)==Uclk||(p>>16)==Fclk||(p>>16)==Dispclk||(p>>16)==Dppclk)&&
   ((p&65535u)<MaxLevels||(p&65535u)==255);
 }
 if(phase==Phase::Floor||phase==Phase::IdleFloor){
  if(msg==Status)return p==0;
  if(!gDpMemory.u.count||gDpMemory.u.count>MaxLevels)return false;
  const auto u=gDpMemory.u.mhz[gDpMemory.u.count-1];
  if(!gDpMemory.idleDpm)return phase==Phase::Floor&&msg==HardMin&&p==((Uclk<<16)|u);
  if(!gDpMemory.f.count||gDpMemory.f.count>MaxLevels)return false;
  const auto f=gDpMemory.f.mhz[gDpMemory.f.count-1];
  return msg==(phase==Phase::Floor?Active:Idle)&&p==((f<<16)|u);
 }
 return phase==Phase::Pstate&&msg==AllowPstate&&p==0;
}
static DeviceContext *gDpClockDev;
static uint32_t gDpClockOperation;
static uint32_t gDpClockSendingToken;
static uint32_t gDpSharedClockSendingToken;
// (S3 resume) set only by dal_dp_s3_rest_floors, under the shared mailbox lock. While it is 1 exactly three DAL requests pass
// the admission without a DP owner: SetHardMinByFreq DISPCLK 600, SetHardMinByFreq DPPCLK 600 and ReturnHardMinStatus (read only).
static uint32_t gS3RestSending;
struct SharedClockSendScope {
 bool held=false;
 explicit SharedClockSendScope(uint32_t token){
  uint32_t none=0;
  held=token&&__atomic_compare_exchange_n(&gDpSharedClockSendingToken,&none,token,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
 }
 ~SharedClockSendScope(){if(held)__atomic_store_n(&gDpSharedClockSendingToken,0u,__ATOMIC_RELEASE);}
};
static uint32_t gDpClockHealthFault;
constexpr uint32_t kDpClockWriter=0x80000000u;
struct DpClockOperation {
 bool held;
 explicit DpClockOperation(uint32_t token):held(false){
  uint32_t expected=0;
  held=__atomic_compare_exchange_n(&gDpClockOperation,&expected,kDpClockWriter,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
  if(held)__atomic_store_n(&gDpClockSendingToken,token,__ATOMIC_RELEASE);
 }
 ~DpClockOperation(){if(held){__atomic_store_n(&gDpClockSendingToken,0u,__ATOMIC_RELEASE);__atomic_store_n(&gDpClockOperation,0u,__ATOMIC_RELEASE);}}
};
// Present, Status, watchdog and IH can all inspect the clock concurrently.
// Readers never sleep and never take the mailbox lock under the scan/IH lock.
// Only a real firmware/clock mutation excludes them; another reader does not.
struct DpClockRead {
 bool held=false;
 DpClockRead(){
  auto value=__atomic_load_n(&gDpClockOperation,__ATOMIC_ACQUIRE);
  while(!(value&kDpClockWriter)&&value<kDpClockWriter-1u){
   if(__atomic_compare_exchange_n(&gDpClockOperation,&value,value+1u,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE)){held=true;break;}
  }
 }
 ~DpClockRead(){if(held)__atomic_fetch_sub(&gDpClockOperation,1u,__ATOMIC_RELEASE);}
};
static bool dp_clock_health_fault(n48dpclock::Result why){
// VCN50-BEGIN
 if(n48vcn50::window()||vcn50Closing())n48vcn50::requestFault(uint32_t(why));
// VCN50-END
 uint32_t none=0;
 __atomic_compare_exchange_n(&gDpClockHealthFault,&none,(uint32_t)why,false,__ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE);
 return false;
}
bool dal_hdmi_acquire(uint32_t token){return !smu_query_probe_owned()&&gHdmiClockReservation.acquire(gDalOwner,token);}
bool dal_hdmi_owned(uint32_t token){return gHdmiClockReservation.owns(gDalOwner,token);}
bool dal_hdmi_release(uint32_t token){
 DpClockOperation op(token);if(!op.held)return false;
 if(gDpMemory.token==token&&gDpMemory.attempted)return false;
 if(gDpClock.token==token&&gDpClock.attempted&&gDpClock.state!=n48dpclock::Restored)return false;
 return gHdmiClockReservation.release(gDalOwner,token);
}
// VCN45-BEGIN
static bool owner_cas(uint32_t from,uint32_t to) {
 if(to!=kOwnerIdle&&!n48psp::allowOuter(n48psp::Outer::Dal))return false;
 return __atomic_compare_exchange_n(&gDalOwner,&from,to,false,__ATOMIC_SEQ_CST,__ATOMIC_SEQ_CST);
}
#if 0
// VCN45-END
static bool owner_cas(uint32_t from, uint32_t to) { return __atomic_compare_exchange_n(&gDalOwner, &from, to, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); }
// VCN45-BEGIN
#endif
// VCN45-END
// VCN43-BEGIN
#include "vcn_runtime_dal.inc"
// VCN43-END
// Called with the VCN turn held. The normal VCN power bracket already owns
// DAL. Otherwise claim idle DAL just for the duration of the TABLE5 copy.
void dal_n44_sensors(const DeviceContext &dev, const n48captureboot::ReadTicket &ticket,
                     Navi48LiveTelemetry &out) {
    SmuTrySeq sequence;
    if (!sequence.held || smu_dp_policy_owned() || __atomic_load_n(&gSmuResumeLadder, __ATOMIC_ACQUIRE)) return;
    const bool video = n48vcnrt::powerReserved();
    if (video ? !vcnrtOwnerHeld() : !owner_cas(kOwnerIdle, kOwnerDal)) return;
    struct Release {
        bool acquired;
        ~Release() { if (acquired) owner_cas(kOwnerDal, kOwnerIdle); }
    } release{!video};
    if (n48dcn::modeTrialBusy() || gDal.latch.stopped || smu_dp_policy_owned()) return;
    smu_n44_sensors_locked(dev, ticket, out);
}

// 0.1.199: the same bracket for one change of the undervolt / power limit / fan curve (no DisplayPort owner is kept in this session).
void dal_tune_live(const DeviceContext &dev, const n48captureboot::ReadTicket &ticket, const n48tunelive::Want &want, n48tunelive::Report &r) {
    SmuTrySeq sequence;
    if (!sequence.held || smu_dp_policy_owned() || __atomic_load_n(&gSmuResumeLadder, __ATOMIC_ACQUIRE)) return;
    const bool video = n48vcnrt::powerReserved();
    if (video ? !vcnrtOwnerHeld() : !owner_cas(kOwnerIdle, kOwnerDal)) return;
    struct Release {
        bool acquired;
        ~Release() { if (acquired) owner_cas(kOwnerDal, kOwnerIdle); }
    } release{!video};
    if (n48dcn::modeTrialBusy() || gDal.latch.stopped || smu_dp_policy_owned()) return;
    smu_tune_live_locked(dev, ticket, 0u, want, r);
}

static n48n_scan_status gSt;             // file-scope: the stack stays small; used only while gDalOwner is 1
static n48n_scan_query gQ;

static uint64_t now_us() {
    uint64_t t = 0, ns = 0;
    clock_get_uptime(&t);
    absolutetime_to_nanoseconds(t, &ns);
    return ns / 1000ull;
}
static uint32_t us32(uint64_t v) { return v > 0xFFFFFFFFull ? 0xFFFFFFFFu : (uint32_t)v; }

// ---- the gate --------------------------------------------------------------------------------------------------------------------------
static bool native_gate_ok() {
    const NativeS1bState &s = native_s1b_state();
    return s.gate == n48native::kGateOn && s.positivePass;
}
static uint32_t boot_arg_level() {
    uint32_t v = 0;
    if (!PE_parse_boot_argn("navi48-dalsmc", &v, sizeof(v))) return 0u;
    return v;
}
uint32_t dal_gated_level() {
    if (!native_gate_ok()) return 0u;
    const uint32_t v = boot_arg_level();
    return (v >= 1u && v <= kMaxLevel) ? v : 0u;
}

// ---- the sender ------------------------------------------------------------------------------------------------------------------------
static kern_return_t resp_to_rc(uint32_t resp) {
    switch (resp) {
    case 0u:                  return kIOReturnTimeout;
    case 0xFFFFFFFFu:         return kIOReturnNoDevice;
    case kRespOk:             return kIOReturnSuccess;
    case kRespFailed:         return kIOReturnError;
    case kRespUnknownCmd:     return kIOReturnUnsupported;
    case kRespRejectedPrereq: return kIOReturnNotReady;
    case kRespRejectedBusy:   return kIOReturnBusy;
    default:                  return kIOReturnInternalError;
    }
}

namespace { static bool dp_shared_thermal_return(uint32_t token); static bool dp_shared_thermal_return_param(uint32_t token,uint32_t param); }
static n48fixed::State gDpFixedPolicy;
static DeviceContext*gDpFixedDevice;
static uint32_t gDpFixedSendingToken;
static bool dp160_memory_transition_policy_ready(const DeviceContext&,uint32_t);
static void dp_observe_memory_preflight(DeviceContext&,const n48dpmem::BootTables&,bool);
bool dal_display_clock_owned(uint32_t token){
    return token&&dal_hdmi_owned(token)&&
        __atomic_load_n(&gDpClockOperation,__ATOMIC_ACQUIRE)==kDpClockWriter&&
        __atomic_load_n(&gDpClockSendingToken,__ATOMIC_ACQUIRE)==token&&
        !gDal.latch.stopped&&!smu_dp_policy_owned()&&!gDpMemory.token&&!gDpClock.token&&
        !gDpFixedPolicy.owner.token&&
        !__atomic_load_n(&gDpSharedClockSendingToken,__ATOMIC_ACQUIRE);
}
bool dal_display_clock_refresh(DeviceContext&dev,uint32_t token,const DisplayClockLease&lease,
    n48refresh::Capture*out,n48refresh::Report*report,n48refresh::Observation*observation){
    if(out)out->reset();if(report)*report={};if(observation)observation->reset();
    if(!out||!report||!token||!dev.smuOnline||dal_gated_level()!=1||
       !dal_hdmi_owned(token)||smu_query_probe_owned())return false;
    // Same order as the existing DP memory path. No scan/display lock is held
    // while waiting for firmware. The explicit diagnostic is the only new caller.
    DpClockOperation operation(token);if(!operation.held)return false;
    SmuTrySeq sequence;if(!sequence.held||!dal_display_clock_owned(token))return false;
    DisplayClockCoverage coverage{};
    if(!lease.snapshot(coverage)||!coverage.allPhysical||coverage.owner!=token||
       !lease.hardwareCurrent())return false;
    // The admission/preflight itself is single-use too. A busy old mailbox
    // must not turn a later call into an implicit retry after a late reply.
    static uint32_t refreshAdmission=0;uint32_t fresh=0;
    if(!__atomic_compare_exchange_n(&refreshAdmission,&fresh,1u,false,
                                   __ATOMIC_ACQ_REL,__ATOMIC_ACQUIRE))return false;
    static n48dpmem::BootTables prior{};
    memset(&prior, 0, sizeof(prior));
    if(!smu_boot_dpm_prepare_transition(dev)||!smu_boot_dpm_copy(dev,&prior))return false;
    dp_observe_memory_preflight(dev,prior,
        RREG32(dev,kRegResp)==kRespOk&&RREG32(dev,kPpsmcResp)==kRespOk);
    return smu_display_clock_refresh_locked(dev,token,lease,out,report,observation);
}
static kern_return_t dal_send_checked(const DeviceContext &dev, uint32_t msg, uint32_t param, DalMsg *m, bool diagnostic, uint64_t deadline, uint32_t dpToken=0, bool memory=false) {
    DalMsg local;
    DalMsg *o = m != nullptr ? m : &local;
    memset(o, 0, sizeof(*o));
    // 1. The allowlist, before anything else. Level 0 (no boot-arg, or not a native boot with S1b POSITIVE PASS) refuses everything.
    const bool dpOwned=dpToken&&__atomic_load_n(&gDpClockOperation,__ATOMIC_ACQUIRE)==kDpClockWriter&&
        __atomic_load_n(&gDpClockSendingToken,__ATOMIC_ACQUIRE)==dpToken&&dal_hdmi_owned(dpToken);
    const bool sharedSending=dpToken&&__atomic_load_n(&gDpSharedClockSendingToken,__ATOMIC_ACQUIRE)==dpToken;
    const bool thermalQuery=dpOwned&&!memory&&!diagnostic&&msg==0x1cu&&!param&&
        dal_gated_level()==1&&smu_dp_thermal_channel_query_owned(dev,dpToken);
    const bool fixedSending=dpOwned&&!memory&&!diagnostic&&gDpFixedDevice==&dev&&
        dal_dp_fixed_policy_sending()&&gDpFixedSendingToken==dpToken&&dal_gated_level()==1&&
        gDpFixedPolicy.phase==n48fixed::Phase::Pinning&&
        ((msg==9u&&param==((9u<<16)|720u))||(msg==0x15u&&!param)||(msg==0xdu&&param==720u));
    const bool s3Rest=!dpToken&&!memory&&!diagnostic&&__atomic_load_n(&gS3RestSending,__ATOMIC_ACQUIRE)==1u&&
        ((msg==kMsgSetHardMinByFreq&&(param==param_hardmin(kClkDispclk,600)||param==param_hardmin(kClkDppclk,600)))||
         (msg==kMsgReturnHardMinStatus&&param==0));
    const bool dpMessage=sharedSending||(msg==kMsgReturnHardMinStatus&&param==0)||
        (msg==kMsgSetHardMinByFreq&&(param==param_hardmin(kClkDispclk,620)||param==param_hardmin(kClkDispclk,kRestoreMhz)));
    const bool memoryAllowed=memory&&dpOwned&&gDpMemorySending&&gDpMemory.token==dpToken&&
        !diagnostic&&dal_gated_level()==1&&dp_memory_message(msg,param);
    const uint32_t memoryOwner=__atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE);
    const bool dpTables=dp_clock_tables(dpToken);
    const uint32_t dpMax6=dpTables?gDpMemory.disp.mhz[gDpMemory.disp.count-1]:0u;
    const uint32_t dpMax7=dpTables?gDpMemory.dpp.mhz[gDpMemory.dpp.count-1]:0u;
    const uint32_t clockShape=sharedSending?
        n48sharedpolicy::allow(dal_gated_level(),msg,param,dpMax6,dpMax7,dpTables,gDpMemory.firmware,gDpMemory.driverIf,dal_dp4k_tier2_armed()):
        n48dpclock::allow_owned_step(dal_gated_level(),msg,param,dpMax6,dpMax7,dpTables);
    const uint32_t why = s3Rest ? (memoryOwner ? kRefMsg : kAllow) : memoryOwner&&dpToken!=memoryOwner ? kRefMsg : (thermalQuery||fixedSending) ? kAllow : memory ? (memoryAllowed?kAllow:kRefMsg) : dpToken ? (!dpOwned||diagnostic||!dpMessage||memoryOwner!=dpToken ? kRefMsg : clockShape)
        : diagnostic ? (n48dpm::allowed(dal_gated_level(), msg, param) ? kAllow : kRefMsg) : allow_check(dal_gated_level(), msg, param, gDal.max[0], gDal.max[1]);
    if (why != kAllow) {
        o->refuse = why; o->rc = (uint32_t)kIOReturnNotPermitted;
        DAL_LOG("send REFUSED msg=0x%02x param=0x%08x reason=%u (nothing sent)", msg, param, why);
        return (kern_return_t)o->rc;
    }
    // Only the private bounded trial can consume a fresh two-sample thermal
    // receipt AND the current owned memory/DCF policy. Only the dedicated
    // policy operation may pin DCF before that receipt exists. A completed
    // healthy60 return may lower to600 after the entry receipt has expired.
    if (msg == kMsgSetHardMinByFreq || msg == 0xdu || msg == n48dpmem::Active ||
        msg == n48dpmem::Idle || msg == n48dpmem::AllowPstate) {
        const bool trial=dpOwned&&(sharedSending||fixedSending);
        const bool returning=sharedSending&&msg==kMsgSetHardMinByFreq&&
            dp_shared_thermal_return_param(dpToken,param);
        if(!s3Rest&&(!trial||(!returning&&((!fixedSending&&!dp160_memory_transition_policy_ready(dev,dpToken))||!smu_dp_thermal_current(dev,dpToken))))){
            o->refuse = kRefMsg; o->rc = (uint32_t)kIOReturnNotReady;
            return (kern_return_t)o->rc;
        }
    }
    // 2. The three dwords must be inside the BAR5 mapping (RREG32 answers all-ones outside it and WREG32 silently drops the write).
    if (!dev.rmmio || ((size_t)kRegMsg * 4u + 4u) > dev.rmmioSize || ((size_t)kRegArg * 4u + 4u) > dev.rmmioSize || ((size_t)kRegResp * 4u + 4u) > dev.rmmioSize) {
        o->refuse = kRefNoDevice; o->rc = (uint32_t)kIOReturnNoDevice;
        DAL_LOG("send REFUSED msg=0x%02x: the DAL mailbox dwords are outside the BAR5 mapping (rmmio %llu bytes)", msg, (unsigned long long)dev.rmmioSize);
        return (kern_return_t)o->rc;
    }
    // 3. The shared mailbox lock (PPSMC and DAL). No lock -> no send.
    SmuSeq seq;
    if (!seq.held) {
        o->refuse = kRefNoLock; o->rc = (uint32_t)kIOReturnNoResources;
        DAL_LOG("send REFUSED msg=0x%02x: the shared mailbox lock is unavailable", msg);
        return (kern_return_t)o->rc;
    }
    if(smu_query_probe_owned()) {
        o->refuse=kRefMsg;o->rc=(uint32_t)kIOReturnNotPermitted;
        return (kern_return_t)o->rc;
    }
    // Fresh DP queries need the same cross-mailbox evidence as selector20.
    // A query is still firmware traffic; no acknowledgement/reset is written
    // to PPSMC, and no timed-out request is replayed.
    const bool observeQuery = thermalQuery || fixedSending || diagnostic || (memory && gDpMemory.phase==n48dpmem::Phase::Querying);
    const bool observeClock = (dpToken || s3Rest) && !memory && msg==kMsgSetHardMinByFreq;
    if (observeQuery && (now_us() >= deadline || RREG32(dev, kPpsmcResp) != kRespOk || RREG32(dev, kRegResp) != kRespOk)) {
        o->refuse = kRefRespZero; o->rc = (uint32_t)kIOReturnNotReady;
        return (kern_return_t)o->rc;
    }
    // 4. RESP must be non-zero BEFORE the send (Linux polls for it; a zero here means a message is in flight or the mailbox is unhealthy).
    const uint32_t pre = RREG32(dev, kRegResp);
    o->preResp = pre;
    if (resp_pre_check(pre) != kAllow) {
        o->refuse = kRefRespZero; o->rc = (uint32_t)kIOReturnNotReady;
        DAL_LOG("send REFUSED msg=0x%02x param=0x%08x: RESP=0x%x before the send (nothing sent)", msg, param, pre);
        return (kern_return_t)o->rc;
    }
    // 5. The Linux sequence: RESP = 0, ARG = param, MSG = id, then poll RESP != 0. Bounded by kRespWaitUs (the wake's
    // rest floors: kS3RestRespWaitUs), IOSleep between reads.
    // The lock serializes this driver's callers, not another kext or firmware
    // client. Record the other mailbox to distinguish observed interference
    // from a silent DAL timeout. These reads never acknowledge/reset it.
    // Equal snapshots cannot exclude traffic that restored the same values.
    uint32_t ppMsg=0, ppArg=0, ppResp=0;
    uint32_t clockBefore[4]={};
    if (observeQuery || observeClock) {
        ppMsg=RREG32(dev,kPpsmcMsg); ppArg=RREG32(dev,kPpsmcArg); ppResp=RREG32(dev,kPpsmcResp);
        if(ppResp!=kRespOk) {
            o->refuse=kRefRespZero; o->rc=(uint32_t)kIOReturnNotReady;
            return (kern_return_t)o->rc;
        }
    }
    if(observeClock){
        clockBefore[0]=RREG32(dev,kRegPllReq);clockBefore[1]=RREG32(dev,kRegDfs0);
        clockBefore[2]=RREG32(dev,kRegDfs1);clockBefore[3]=RREG32(dev,kRegDentist);
    }
    const uint64_t t0 = now_us();
    // Revalidate AFTER the mailbox lock, immediately before the first write.
    // A legacy sender may have passed its allowlist before this DP policy
    // acquired the shared lock. It must not write after waiting behind it.
    if (smu_early_dal_blocked()) {
        o->refuse=kRefRespZero; o->rc=(uint32_t)kIOReturnNotReady;
        DAL_LOG("send REFUSED msg=0x%02x: early DAL diagnostic failed this boot; no write or retry",msg);
        return (kern_return_t)o->rc;
    }
    const auto retainedOwner=__atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE);
    if(smu_query_probe_owned()||(retainedOwner&&dpToken!=retainedOwner)){
        o->refuse=kRefMsg;o->rc=(uint32_t)kIOReturnNotPermitted;return (kern_return_t)o->rc;
    }
    if(dpToken&&(!dal_hdmi_owned(dpToken)||now_us()>=deadline||
       __atomic_load_n(&gDpClockSendingToken,__ATOMIC_ACQUIRE)!=dpToken)){
        o->refuse=kRefNoLock;o->rc=(uint32_t)kIOReturnNotReady;return (kern_return_t)o->rc;
    }
    if(dpToken&&!dp_memory_capabilities_current()){
        o->refuse=kRefMsg;o->rc=(uint32_t)kIOReturnNotPermitted;return (kern_return_t)o->rc;
    }
    if(!s3Rest&&(msg==kMsgSetHardMinByFreq||msg==0xdu||msg==n48dpmem::Active||msg==n48dpmem::Idle||msg==n48dpmem::AllowPstate)&&
       !(sharedSending&&msg==kMsgSetHardMinByFreq&&dp_shared_thermal_return_param(dpToken,param))&&
       ((!fixedSending&&!dp160_memory_transition_policy_ready(dev,dpToken))||!smu_dp_thermal_current(dev,dpToken))){
        o->refuse=kRefMsg;o->rc=(uint32_t)kIOReturnNotReady;return (kern_return_t)o->rc;
    }
    if(thermalQuery&&!smu_dp_thermal_channel_query_owned(dev,dpToken)){
        o->refuse=kRefMsg;o->rc=(uint32_t)kIOReturnNotReady;return (kern_return_t)o->rc;
    }
    smu_boot_dpm_before_dal(msg,param);
    smu_note_traffic();
    WREG32(dev, kRegResp, 0u);
    WREG32(dev, kRegArg, param);
    WREG32(dev, kRegMsg, msg);
    uint32_t resp = 0;
    for (;;) {
        resp = RREG32(dev, kRegResp);
        if (resp != 0u) break;
        if (now_us() - t0 >= (s3Rest ? kS3RestRespWaitUs : kRespWaitUs) || ((diagnostic||dpToken) && now_us() >= deadline)) break;
        IOSleep(1);
    }
    o->us = us32(now_us() - t0);
    o->resp = resp;
    o->arg = RREG32(dev, kRegArg);
    o->rc = (uint32_t)resp_to_rc(resp);
    if(observeClock){
        // Read-only evidence even on timeout: never infer unchanged clocks
        // from a missing ACK, and never clear/replay either mailbox here.
        const uint32_t pll=RREG32(dev,kRegPllReq),dfs0=RREG32(dev,kRegDfs0),
                       dfs1=RREG32(dev,kRegDfs1),dentist=RREG32(dev,kRegDentist);
        DAL_LOG("DP clock evidence: DAL msg=0x%x requested=0x%x observed=0x%x resp=0x%x budget_us=%llu PPSMC before=%x/%x/%x after=%x/%x/%x clocks PLL/DFS0/DFS1/DENTIST before=%x/%x/%x/%x after=%x/%x/%x/%x; read-only no retry",
            msg,param,RREG32(dev,kRegMsg),resp,(unsigned long long)(deadline>t0?deadline-t0:0),
            ppMsg,ppArg,ppResp,RREG32(dev,kPpsmcMsg),RREG32(dev,kPpsmcArg),RREG32(dev,kPpsmcResp),
            clockBefore[0],clockBefore[1],clockBefore[2],clockBefore[3],pll,dfs0,dfs1,dentist);
    }
    if (observeQuery) {
        const uint32_t afterMsg=RREG32(dev,kPpsmcMsg), afterArg=RREG32(dev,kPpsmcArg), afterResp=RREG32(dev,kPpsmcResp);
        const uint32_t dalMsg=RREG32(dev,kRegMsg);
        const bool changed=ppMsg!=afterMsg || ppArg!=afterArg || ppResp!=afterResp;
        DAL_LOG("query evidence: PPSMC before=%x/%x/%x after=%x/%x/%x changed=%u DAL requested=%x/%x observed=%x/%x resp=%x us=%u",
            ppMsg,ppArg,ppResp,afterMsg,afterArg,afterResp,changed?1u:0u,msg,param,dalMsg,o->arg,resp,o->us);
        // An OK reply after observed interference is not our qualification.
        // A zero response remains a timeout; equal snapshots cannot exclude
        // an external sender that restored the same values.
        if(changed && o->rc==(uint32_t)kIOReturnSuccess)o->rc=(uint32_t)kIOReturnBusy;
    }
    // A later failed/uncertain transaction must not leave old capabilities
    // eligible for a new owner, even if RESP is subsequently changed elsewhere.
    if(o->rc!=(uint32_t)kIOReturnSuccess || ((diagnostic||dpToken)&&now_us()>=deadline))
        smu_boot_dpm_invalidate();
    DAL_LOG("msg=0x%02x param=0x%08x preresp=0x%x resp=0x%x (%s) arg=0x%08x us=%u", msg, param, pre, resp, resp_name(resp), o->arg, o->us);
    // d15 (S3 wake, wake13.txt): an answer that took more than 100 ms (every one before the sleep took about 1 ms) is logged with
    // the read-only p-state / DMUB / mailbox watch: which display-side state PMFW was waiting on.
    if (o->us > 100000u) n48dcn::vcn50PstateWatch("dal-slow", ((uint64_t)msg << 32) | o->us);
    return (kern_return_t)o->rc;
}

kern_return_t smu_dal_send(const DeviceContext &dev, uint32_t msg, uint32_t param, DalMsg *m) {
    return dal_send_checked(dev,msg,param,m,false,0);
}

// A separate one-shot query diagnostic. It never qualifies gDpMemory, closes
// presentation admission, reserves scanout, or invokes a mode coordinator.
// op0 and repeated op1 copy this boot's cached report without hardware IO.
IOReturn dal_ppsmc_uclk_probe(const DeviceContext&dev,uint32_t op,Navi48PpsmcUclkProbe*out) {
    static_assert(sizeof(Navi48PpsmcProbeMessage)==76,"PPSMC message ABI");
    static_assert(sizeof(Navi48PpsmcUclkProbe)==376,"PPSMC probe ABI");
    static_assert(offsetof(Navi48PpsmcUclkProbe,serial_before)==56,"PPSMC serial ABI");
    static_assert(offsetof(Navi48PpsmcUclkProbe,messages)==72,"PPSMC rows ABI");
    if(!out||op>1u)return kIOReturnBadArgument;
    *out=Navi48PpsmcUclkProbe{};
    SmuSeq sequence;
    if(!sequence.held)return kIOReturnNoResources;
    static bool used=false;
    static Navi48PpsmcUclkProbe cached{};
    if(!cached.version){cached.version=1;cached.size=sizeof(cached);}
    if(op==0u||used){*out=cached;return kIOReturnSuccess;}
    used=true; // Even an unsent refusal cannot turn into an automatic retry.
    cached.status=1u;
    cached.serial_before=cached.serial_after=smu_traffic_serial();
    auto finish=[&](PpsmcProbeReason why) {
        cached.reason=(uint32_t)why;
        cached.retained=smu_query_probe_owned()?1u:0u;
        cached.status=why==PpsmcProbeReason::None?2u:(cached.attempted?3u:1u);
        cached.serial_after=smu_traffic_serial();
        *out=cached;return kIOReturnSuccess;
    };
    uint32_t optIn=0;
    if(!PE_parse_boot_argn("navi48-ppsmc-uclk-probe",&optIn,sizeof(optIn))||optIn!=1u)
        return finish(PpsmcProbeReason::OptIn);
    if(dal_gated_level()!=1u)return finish(PpsmcProbeReason::Gate);
    const auto&gc=dev.ip.version[(int)IPBlock::GC];
    if(!dev.smuOnline||!dev.ip.isResolved(IPBlock::MP1,1)||
       gc.major!=12u||gc.minor!=0u||gc.rev!=1u)
        return finish(PpsmcProbeReason::Device);
    if(smu_dp_policy_owned()||smu_query_probe_owned()||!owner_cas(kOwnerIdle,kOwnerDal))
        return finish(PpsmcProbeReason::Owner);
    struct ReleaseUnsent {
        ~ReleaseUnsent(){
            __atomic_store_n(&gPpsmcProbeSending,0u,__ATOMIC_RELEASE);
            if(!smu_query_probe_owned())owner_cas(kOwnerDal,kOwnerIdle);
        }
    } releaseUnsent;
    // Pair the owner CAS with the mode trial's SC busy claim / dal_busy read.
    if(n48dcn::modeTrialBusy())return finish(PpsmcProbeReason::ModeBusy);
    if(gDal.latch.stopped)return finish(PpsmcProbeReason::Mailbox);
    const uint64_t begin=now_us();
    if(begin>UINT64_MAX-1000000ull)return finish(PpsmcProbeReason::Deadline);
    const uint64_t deadline=begin+1000000ull;
    __atomic_store_n(&gPpsmcProbeSending,1u,__ATOMIC_RELEASE);
    constexpr uint32_t messages[4]={2u,3u,0xcu,0x1fu};
    constexpr uint32_t params[4]={0u,0u,0u,0x000200ffu};
    for(unsigned n=0;n<4;++n) {
        if(now_us()>=deadline)return finish(PpsmcProbeReason::Deadline);
        const uint64_t before=smu_traffic_serial();
        auto&m=cached.messages[n];
        const auto rc=smu_ppsmc_probe_query(dev,messages[n],params[n],deadline,&m,
                                          n?&cached.messages[n-1]:nullptr);
        cached.attempted|=m.sent;
        cached.serial_after=smu_traffic_serial();
        if(m.sent) {
            bool changed=false;
            for(unsigned i=0;i<3;++i)changed|=m.dal_before[i]!=m.dal_after[i];
            const bool ours=m.ppsmc_after[0]==m.message&&m.ppsmc_after[1]==m.reply&&
                            m.ppsmc_after[2]==m.response;
            if(before==UINT64_MAX||cached.serial_after!=before+1ull||changed||!ours)
                return finish(PpsmcProbeReason::Interference);
        }else if(cached.serial_after!=before)return finish(PpsmcProbeReason::Interference);
        if(rc!=kIOReturnSuccess||!m.sent) {
            if(!m.sent&&rc==kIOReturnBusy)return finish(PpsmcProbeReason::Interference);
            if(!m.sent&&rc==kIOReturnNotReady)return finish(PpsmcProbeReason::Mailbox);
            if(!m.sent&&rc==kIOReturnNoResources)return finish(PpsmcProbeReason::NoLock);
            if(!m.sent&&rc==kIOReturnNoDevice)return finish(PpsmcProbeReason::Device);
            if(!m.sent&&rc==kIOReturnTimeout)return finish(PpsmcProbeReason::Deadline);
            return finish(PpsmcProbeReason::Transport);
        }
        ++cached.completed_queries;
        if(n==0u) {
            cached.firmware=m.reply;
            if(m.reply!=0x00685000u)return finish(PpsmcProbeReason::Identity);
        }else if(n==1u) {
            cached.interface_version=m.reply;
            if(m.reply!=0x33u)return finish(PpsmcProbeReason::Identity);
        }else if(n==2u) {
            cached.features_low=m.reply;
            if(!(m.reply&(1u<<3)))return finish(PpsmcProbeReason::Feature);
        }else {
            cached.descriptor=m.reply;cached.fine_grained=m.reply>>31;
            cached.count=m.reply&0x7fffffffu;
            if(!cached.count||cached.count>16u)return finish(PpsmcProbeReason::Descriptor);
        }
    }
    return finish(PpsmcProbeReason::None);
}

// A separate fresh-boot one-shot. No old probe is replayed, no descriptor
// request precedes it, and successful raw capture never qualifies gDpMemory.
static bool gTableProbeUsed;
static Navi48PpsmcTableProbe gTableProbe{};
static uint8_t gTableProbeRaw[NAVI48_PPSMC_TABLE_BYTES];
IOReturn dal_ppsmc_table_probe(const DeviceContext&dev,uint32_t op,Navi48PpsmcTableProbe*out) {
    static_assert(sizeof(Navi48PpsmcTableProbe)==360,"COMBO report ABI");
    static_assert(offsetof(Navi48PpsmcTableProbe,serial_before)==72,"COMBO serial ABI");
    static_assert(offsetof(Navi48PpsmcTableProbe,messages)==128,"COMBO message ABI");
    if(!out||op>1u)return kIOReturnBadArgument;
    *out=Navi48PpsmcTableProbe{};
    SmuSeq sequence;if(!sequence.held)return kIOReturnNoResources;
    auto&cached=gTableProbe;
    if(!cached.version){
        cached.version=1u;cached.size=sizeof(cached);
        cached.table_id=1u;cached.transfer_bytes=NAVI48_PPSMC_TABLE_BYTES;
    }
    if(op==0u||gTableProbeUsed){*out=cached;return kIOReturnSuccess;}
    gTableProbeUsed=true; // Every admission attempt is consumed, even unsent.
    cached.status=1u;
    cached.serial_before=cached.serial_after=smu_traffic_serial();
    auto finish=[&](uint32_t why) {
        cached.reason=why;cached.retained=smu_query_probe_owned()?1u:0u;
        cached.status=why==kN48TableNone?2u:(cached.attempted?3u:1u);
        cached.serial_after=smu_traffic_serial();
        if(why!=kN48TableNone)cached.raw_bytes=0u;
        *out=cached;return kIOReturnSuccess;
    };
    uint32_t optIn=0;
    if(!PE_parse_boot_argn("navi48-ppsmc-table-probe",&optIn,sizeof(optIn))||optIn!=1u)
        return finish(kN48TableOptIn);
    if(dal_gated_level()!=1u)return finish(kN48TableGate);
    const auto&gc=dev.ip.version[(int)IPBlock::GC];
    if(!dev.smuOnline||!dev.ip.isResolved(IPBlock::MP1,1)||
       gc.major!=12u||gc.minor!=0u||gc.rev!=1u)return finish(kN48TableDevice);
    if(smu_dp_policy_owned()||smu_query_probe_owned()||!owner_cas(kOwnerIdle,kOwnerDal))
        return finish(kN48TableOwner);
    struct ReleaseUnsent {
        ~ReleaseUnsent(){
            __atomic_store_n(&gPpsmcProbeSending,0u,__ATOMIC_RELEASE);
            if(!smu_query_probe_owned())owner_cas(kOwnerDal,kOwnerIdle);
        }
    } releaseUnsent;
    if(n48dcn::modeTrialBusy())return finish(kN48TableModeBusy);
    if(gDal.latch.stopped)return finish(kN48TableMailbox);
    const auto address=smu_ppsmc_table_address(dev,&cached);
    if(address)return finish(address); // No request before proven boot slot.
    const uint64_t begin=now_us();
    if(begin>UINT64_MAX-1000000ull)return finish(kN48TableDeadline);
    const uint64_t deadline=begin+1000000ull;
    __atomic_store_n(&gPpsmcProbeSending,2u,__ATOMIC_RELEASE);
    constexpr uint32_t messages[3]={2u,3u,0x12u};
    constexpr uint32_t params[3]={0u,0u,1u};
    for(unsigned n=0;n<3u;++n) {
        if(now_us()>=deadline)return finish(kN48TableDeadline);
        const uint64_t before=smu_traffic_serial();
        auto&m=cached.messages[n];
        const auto rc=smu_ppsmc_table_query(dev,messages[n],params[n],deadline,&m,
                                          n?&cached.messages[n-1]:nullptr);
        cached.attempted|=m.sent;cached.serial_after=smu_traffic_serial();
        if(m.sent) {
            bool changed=false;
            for(unsigned i=0;i<3;++i)changed|=m.dal_before[i]!=m.dal_after[i];
            const bool ours=m.ppsmc_after[0]==m.message&&m.ppsmc_after[1]==m.reply&&
                            m.ppsmc_after[2]==m.response;
            if(before==UINT64_MAX||cached.serial_after!=before+1ull||changed||!ours)
                return finish(kN48TableInterference);
        }else if(cached.serial_after!=before)return finish(kN48TableInterference);
        if(rc!=kIOReturnSuccess||!m.sent) {
            if(!m.sent&&rc==kIOReturnBusy)return finish(kN48TableInterference);
            if(!m.sent&&rc==kIOReturnNotReady)return finish(kN48TableMailbox);
            if(!m.sent&&rc==kIOReturnNoResources)return finish(kN48TableNoLock);
            if(!m.sent&&rc==kIOReturnNoDevice)return finish(kN48TableDevice);
            if(!m.sent&&rc==kIOReturnTimeout)return finish(kN48TableDeadline);
            return finish(kN48TableTransport);
        }
        ++cached.completed_queries;
        if(n==0u) {
            cached.firmware=m.reply;
            if(m.reply!=0x00685000u)return finish(kN48TableIdentity);
        }else if(n==1u) {
            cached.interface_version=m.reply;
            if(m.reply!=0x33u)return finish(kN48TableIdentity);
        }else cached.transfer_acked=1u;
    }
    return finish(smu_ppsmc_table_copy(dev,&cached,gTableProbeRaw));
}

IOReturn dal_ppsmc_table_chunk(uint32_t offset,void*out,size_t size) {
    if(!out||size!=NAVI48_PPSMC_TABLE_CHUNK_BYTES||
       offset%NAVI48_PPSMC_TABLE_CHUNK_BYTES||
       offset>NAVI48_PPSMC_TABLE_BYTES-NAVI48_PPSMC_TABLE_CHUNK_BYTES)
        return kIOReturnBadArgument;
    SmuSeq sequence;if(!sequence.held)return kIOReturnNoResources;
    if(!gTableProbeUsed||gTableProbe.status!=2u||gTableProbe.reason||
       gTableProbe.raw_bytes!=NAVI48_PPSMC_TABLE_BYTES||
       !gTableProbe.cpu_copy_completed||!gTableProbe.copies_equal)
        return kIOReturnNotReady;
    // Copies only immutable CPU cache; no firmware/VRAM access on op2.
    memcpy(out,gTableProbeRaw+offset,NAVI48_PPSMC_TABLE_CHUNK_BYTES);
    return kIOReturnSuccess;
}

IOReturn dal_read_dpm_diag(const DeviceContext &dev, Navi48DpmDiag *out) {
    if (!out) return kIOReturnBadArgument;
    *out = Navi48DpmDiag{};
    if (dal_gated_level()!=1 || !dev.smuOnline) return kIOReturnNotPermitted;
    // Share ownership with existing DAL steps and clock holds. No HELD guard is relaxed.
    if (!owner_cas(kOwnerIdle,kOwnerDal)) return kIOReturnBusy;
    struct Release { ~Release() { owner_cas(kOwnerDal,kOwnerIdle); } } release;
    SmuSeq sequence;
    if (!sequence.held) return kIOReturnNoResources;
    static bool attempted=false;
    static Navi48DpmDiag cached{};
    if (attempted) { *out=cached; return kIOReturnSuccess; }
    if (gDal.latch.stopped || !dev.rmmio || dev.rmmioSize < (kPpsmcResp+1ull)*4ull ||
        RREG32(dev,kPpsmcResp)!=kRespOk || RREG32(dev,kRegResp)!=kRespOk) return kIOReturnNotReady;
    cached.version=1; cached.size=sizeof(cached); cached.status=2;
    attempted=true; // A failed request is never retried this boot.
    struct IO {
        const DeviceContext &dev; Navi48DpmDiag &result; uint64_t deadline;
        bool authorized() { return dal_gated_level()==1; }
        bool idle() { return RREG32(dev,kPpsmcResp)==kRespOk && RREG32(dev,kRegResp)==kRespOk; }
        uint64_t milliseconds() { return now_us()/1000u; }
        bool query(uint32_t msg,uint32_t param,uint32_t &reply) {
            DalMsg m{};
            auto rc=dal_send_checked(dev,msg,param,&m,true,deadline);
            if(rc!=kIOReturnSuccess) {
                result.rc=(uint32_t)rc; result.fail_message=msg; result.fail_param=param; result.response=m.resp;
                gDal.latch.stopped=true;
                return false;
            }
            reply=m.arg; return true;
        }
    } io{dev,cached,now_us()+10000000ull};
    n48dpm::Capture raw{};
    if (n48dpm::collect(io,raw)) {
        cached.status=0; cached.channels=raw.channels;
        static_assert(sizeof(cached.rows)==sizeof(raw.rows),"DPM rows ABI");
        memcpy(cached.rows,raw.rows,sizeof(raw.rows));
    } else if(!cached.rc) cached.rc=(uint32_t)kIOReturnError;
    *out=cached;
    return kIOReturnSuccess;
}

// ---- one experiment run ----------------------------------------------------------------------------------------------------------------
struct Run {
    DeviceContext *dev;
    n48n_dal_result *r;
    uint32_t verdict;        // the verdict so far (kVNone until decided)
    bool sentAny;            // at least one DAL message went out in THIS step
    bool timedOut;           // the mailbox stopped answering: no further send, no restore
    uint32_t raisedMask;     // bit clk: a hard-min raise of that clock was acknowledged (the restore covers exactly these)
    bool hardMinSent;        // a SetHardMinByFreq went out in this step (a timeout after that leaves the clock state unknown)
};
static Run gRun;

static Decoded read_decoded() {
    const DeviceContext &d = *gRun.dev;
    return decode_clocks(RREG32(d, kRegPllReq), RREG32(d, kRegDfs0), RREG32(d, kRegDfs1), RREG32(d, kRegDentist));
}

// Send one message on behalf of the running step. Returns 0 when the reply was OK. Otherwise records the failure (first one only), sets the
// verdict and returns non-zero.
static uint32_t dal_msg(uint32_t msg, uint32_t param, uint32_t *arg) {
    DalMsg m;
    const kern_return_t rc = smu_dal_send(*gRun.dev, msg, param, &m);
    n48n_dal_result *r = gRun.r;
    if (m.refuse == 0u) { r->nmsg++; gRun.sentAny = true; r->last_resp = m.resp; r->last_arg = m.arg; r->last_us = m.us; }
    if (arg != nullptr) *arg = m.arg;
    if (rc == kIOReturnSuccess) return 0u;
    if (r->rc == 0u) { r->rc = (uint32_t)rc; r->fail_msg = msg; r->refuse = m.refuse; }
    if (m.refuse != 0u) {
        // Nothing was sent. Before the first message of the step that is a plain denial (no latch); after it, the state is uncertain: a stop.
        gRun.verdict = gRun.sentAny ? kRefused : kDenied;
    } else if (rc == kIOReturnTimeout) { gRun.verdict = kTimeout; gRun.timedOut = true; }
    else if (rc == kIOReturnNoDevice) gRun.verdict = kGlitch;
    else gRun.verdict = kRefused;
    return 1u;
}

// A query whose non-OK reply is RECORDED but does not stop the step (E1b's DISPCLK GetDcModeMaxDpmFreq). A mailbox timeout or a refusal still stops it
// (through dal_msg's rules): only a well-formed non-OK reply from a live mailbox is soft. Returns the raw RESP (0 = not answered).
static uint32_t dal_msg_soft(uint32_t msg, uint32_t param, uint32_t *arg, uint32_t *resp) {
    DalMsg m;
    const kern_return_t rc = smu_dal_send(*gRun.dev, msg, param, &m);
    n48n_dal_result *r = gRun.r;
    if (m.refuse == 0u) { r->nmsg++; gRun.sentAny = true; r->last_resp = m.resp; r->last_arg = m.arg; r->last_us = m.us; }
    if (arg != nullptr) *arg = m.arg;
    if (resp != nullptr) *resp = m.resp;
    if (rc == kIOReturnSuccess) return 0u;
    const bool soft = m.refuse == 0u && m.resp != 0u && m.resp != 0xFFFFFFFFu;   // answered, but not OK
    if (soft) return 0u;
    if (r->rc == 0u) { r->rc = (uint32_t)rc; r->fail_msg = msg; r->refuse = m.refuse; }
    if (m.refuse != 0u) gRun.verdict = gRun.sentAny ? kRefused : kDenied;
    else if (rc == kIOReturnTimeout) { gRun.verdict = kTimeout; gRun.timedOut = true; }
    else gRun.verdict = kGlitch;
    return 1u;
}

// SetHardMinByFreq then ReturnHardMinStatus polled every 1 ms for at most 1 s until bit `clk` is set. Returns 0 = acknowledged and reported done,
// 1 = a message failed (dal_msg recorded it; a MAILBOX timeout also sets gRun.timedOut), 2 = the poll ran out its 1 s while every message was answered
// (the mailbox is alive: verdict TIMEOUT, flag POLL_TIMEOUT, gRun.timedOut stays clear so the restore is still attempted).
static uint32_t hard_min(uint32_t clk, uint32_t mhz, bool isRaise) {
    uint32_t arg = 0;
    const uint32_t nBefore = gRun.r->nmsg;
    const uint32_t rc9 = dal_msg(kMsgSetHardMinByFreq, param_hardmin(clk, mhz), &arg);
    if (gRun.r->nmsg != nBefore && isRaise) gRun.hardMinSent = true;   // it went out (whatever the reply)
    if (rc9 != 0u) return 1u;
    if (isRaise) gRun.raisedMask |= 1u << clk;   // acknowledged: from here the clock may be up, whatever the poll says
    if (isRaise) gRun.r->grant_reply[clk - kClkDispclk] = arg;   // the raise's reply; the restore's does not overwrite it
    const uint64_t t0 = now_us();
    for (;;) {
        if (dal_msg(kMsgReturnHardMinStatus, 0u, &arg) != 0u) return 1u;
        if ((arg & (1u << clk)) != 0u) break;
        if (now_us() - t0 >= kHardMinPollUs) {
            gRun.r->hardmin_poll_us = us32(now_us() - t0);
            if (gRun.r->rc == 0u) { gRun.r->rc = (uint32_t)kIOReturnTimeout; gRun.r->fail_msg = kMsgReturnHardMinStatus; }
            gRun.verdict = kTimeout; gRun.r->flags |= N48N_DAL_F_POLL_TIMEOUT;   // NOT gRun.timedOut: the mailbox answered every poll
            DAL_LOG("hard-min clk %u: ReturnHardMinStatus never reported done in %u us", clk, gRun.r->hardmin_poll_us);
            return 2u;
        }
        IOSleep(1);
    }
    gRun.r->hardmin_poll_us = us32(now_us() - t0);
    return 0u;
}

// The OTG frame counter (24 bits) through the S2a scanout status code (a read; needs the display layer bound, which the client did).
static bool frame_now(uint32_t *fc) {
    if (n48dcn::scanStatus(&gSt) != 0u) return false;
    *fc = (uint32_t)(gSt.frame_count & 0xFFFFFFull);
    return true;
}

static void fill_before(const Decoded &b) {
    n48n_dal_result *r = gRun.r;
    r->vco_khz = b.vcoKhz;
    r->dfs_before[0] = RREG32(*gRun.dev, kRegDfs0); r->dfs_before[1] = RREG32(*gRun.dev, kRegDfs1);
    r->khz_before[0] = b.dispKhz; r->khz_before[1] = b.dppKhz;
    r->pll_req = RREG32(*gRun.dev, kRegPllReq);
    r->dentist_before = RREG32(*gRun.dev, kRegDentist);
}
static void fill_after(const Decoded &a, uint32_t *khz) {
    khz[0] = a.dispKhz; khz[1] = a.dppKhz;
}

// E1b: the level-1 queries. Records the DPM tables and the maxima the allowlist will bound a hard-min by.
static void step_e1b(const Decoded &b0) {
    n48n_dal_result *r = gRun.r;
    uint32_t arg = 0;
    uint32_t nlev[2] = { 0, 0 }, mx[2] = { 0, 0 };
    if (dal_msg(kMsgGetSmuVersion, 0u, &arg) != 0u) return;    r->smu_version = arg;
    if (dal_msg(kMsgGetDriverIfVersion, 0u, &arg) != 0u) return; r->if_version = arg;
    if (dal_msg(kMsgGetMsgHeaderVersion, 0u, &arg) != 0u) return; r->header_version = arg;
    for (uint32_t i = 0; i < 2u; i++) {
        const uint32_t clk = kClkDispclk + i;
        if (dal_msg(kMsgGetDpmFreqByIndex, (clk << 16) | kIndexAll, &arg) != 0u) return;
        // The level count exactly as dcn401_init_single_clock reads it: bit 31 = fine-grained (2 levels: min and max), else the low 8 bits.
        const uint32_t cnt = level_count(arg);
        if (level_fine_grained(arg)) r->flags |= N48N_DAL_F_FINE_GRAINED;
        if (cnt == 0u || cnt > kDpmMaxLevels) {   // the message failed (0), or a table this build cannot hold
            gRun.verdict = kGlitch; r->rc = r->rc ? r->rc : (uint32_t)kIOReturnBadArgument; r->fail_msg = kMsgGetDpmFreqByIndex;
            DAL_LOG("E1b: clk %u level-count reply 0x%08x = %u levels (1..%u expected)", clk, arg, cnt, kDpmMaxLevels);
            return;
        }
        nlev[i] = cnt;
        for (uint32_t l = 0; l < nlev[i]; l++) {
            if (dal_msg(kMsgGetDpmFreqByIndex, (clk << 16) | l, &arg) != 0u) return;
            const uint32_t mhz = level_mhz(arg);   // & 0xFFFF, as Linux; no kHz guessing on this message
            r->dpm_mhz[i][l] = (uint16_t)mhz;
            if (mhz > mx[i]) mx[i] = mhz;
        }
        // GetDcModeMaxDpmFreq: DISPCLK only (Linux never asks DPPCLK); a non-OK reply is recorded and the step goes on.
        if (clk == kClkDispclk) {
            uint32_t resp = 0;
            if (dal_msg_soft(kMsgGetDcModeMaxDpmFreq, clk << 16, &arg, &resp) != 0u) return;
            r->dc_max_resp = resp;
            if (resp == kRespOk) {
                if (arg >= 20000u) r->flags |= N48N_DAL_F_UNIT_KHZ_SEEN;
                r->dc_max_mhz[i] = norm_mhz(arg);
            }
        }
        r->dpm_count[i] = nlev[i]; r->dpm_max_mhz[i] = mx[i];
    }
    // The queries must not have moved a clock.
    const Decoded a = read_decoded();
    if (!a.ok || a.dispDid != b0.dispDid || a.dppDid != b0.dppDid) { gRun.verdict = kGlitch; DAL_LOG("E1b: a clock moved during the queries"); return; }
    gRun.verdict = judge_e1b(nlev[0], mx[0]);
    if (mx[0] < kE1bPassMaxMhz) r->flags |= N48N_DAL_F_LOW_MAX;
    if (mx[0] < kE1bOdmMaxMhz) r->flags |= N48N_DAL_F_ODM;
    if (e1b_enables(nlev[0], mx[0], mx[1])) {
        gDal.max[0] = mx[0]; gDal.max[1] = mx[1]; gDal.e1bOk = true;
        r->flags |= N48N_DAL_F_E1B_DONE;
    }
}

// E2 / E3 / E4: raise, settle, dwell, restore.
static void step_raise(uint32_t step, const Decoded &b0) {
    n48n_dal_result *r = gRun.r;
    const Plan plan = plan_for(step);
    // Baseline: a state the experiment may start from.
    if (!baseline_ok(b0)) { gRun.verdict = kDenied; r->deny = kDenyBaseline; DAL_LOG("%s: baseline refused (disp %u kHz did 0x%x, dpp %u kHz did 0x%x, dentist agree %d chg_done %d)",
                            step == kE2 ? "E2" : step == kE3 ? "E3" : "E4", b0.dispKhz, b0.dispDid, b0.dppKhz, b0.dppDid, b0.dentAgree ? 1 : 0, b0.chgDone ? 1 : 0); return; }
    // Pre-flight: the OTG is lit and its frame counter runs; a 2 s window gives the reference rate the dwell is judged against.
    uint32_t f0 = 0, f1 = 0;
    if (n48dcn::scanQuery(&gQ) == 0u && (gQ.flags & N48N_SCANQ_ACQUIRED) != 0u) { gRun.verdict = kDenied; r->deny = kDenyAcquired; DAL_LOG("dal-step: the scanout plane is acquired (a client is presenting): refused"); return; }
    if (n48dcn::scanQuery(&gQ) != 0u || (gQ.flags & N48N_SCANQ_LIT) == 0u || !frame_now(&f0)) { gRun.verdict = kDenied; r->deny = kDenyFrames; DAL_LOG("dal-step: pre-flight: the OTG is not lit or unreadable"); return; }
    const uint64_t tr0 = now_us();
    IOSleep(2000);
    if (!frame_now(&f1)) { gRun.verdict = kDenied; r->deny = kDenyFrames; return; }
    const uint32_t refFrames = frame_delta(f0, f1), refMs = us32((now_us() - tr0) / 1000ull);
    if (refFrames < 20u || refMs == 0u) { gRun.verdict = kDenied; r->deny = kDenyFrames; DAL_LOG("dal-step: pre-flight: %u frames in %u ms: the scanout is not running", refFrames, refMs); return; }
    r->target_mhz[0] = 0; r->target_mhz[1] = 0;
    for (uint32_t i = 0; i < plan.nRaise; i++) r->target_mhz[plan.raise[i].clk - kClkDispclk] = plan.raise[i].mhz;

    // ---- raise (E4: DISPCLK first, then DPPCLK, as Linux's block sequence) ----
    for (uint32_t i = 0; i < plan.nRaise; i++)
        if (hard_min(plan.raise[i].clk, plan.raise[i].mhz, true) != 0u) break;
    Decoded a = read_decoded();
    if (gRun.verdict == kVNone) {
        // Settle: the DFS may take a moment to follow the granted floor. Up to 300 ms, every 5 ms, until the reading passes.
        uint32_t j = judge_reading(plan, b0, a);
        for (uint32_t k = 0; j != kPass && k < 60u; k++) { IOSleep(5); a = read_decoded(); j = judge_reading(plan, b0, a); }
        if (j != kPass) gRun.verdict = j;
    }
    r->dentist_after = RREG32(*gRun.dev, kRegDentist);
    r->dfs_after[0] = RREG32(*gRun.dev, kRegDfs0); r->dfs_after[1] = RREG32(*gRun.dev, kRegDfs1);
    fill_after(a, r->khz_after);
    // ---- dwell ----
    if (gRun.verdict == kVNone) {
        uint32_t fs = 0, fl = 0, fe = 0;
        if (!frame_now(&fs)) gRun.verdict = kGlitch;
        else {
            fl = fs; r->frame_before = fs;
            const uint64_t ts = now_us();
            uint64_t tAdv = ts;
            while (gRun.verdict == kVNone && now_us() - ts < (uint64_t)plan.dwellMs * 1000ull) {
                IOSleep(100);
                uint32_t fc = 0;
                if (!frame_now(&fc)) { gRun.verdict = kGlitch; break; }
                if (frame_delta(fl, fc) != 0u) tAdv = now_us();
                fl = fc;
                if (now_us() - tAdv >= (uint64_t)kStallMs * 1000ull) { gRun.verdict = kGlitch; DAL_LOG("dwell: the OTG frame counter stalled for %u ms", kStallMs); break; }
                const uint32_t j = judge_dwell(plan, b0, read_decoded());
                if (j != kPass) { gRun.verdict = j; break; }
            }
            fe = fl;
            const uint32_t dwellMs = us32((now_us() - ts) / 1000ull);
            r->frame_after = fe; r->dwell_ms = dwellMs;
            if (gRun.verdict == kVNone && !rate_ok(refFrames, refMs, frame_delta(fs, fe), dwellMs)) {
                gRun.verdict = kGlitch;
                DAL_LOG("dwell: %u frames in %u ms against the reference %u in %u ms", frame_delta(fs, fe), dwellMs, refFrames, refMs);
            }
            if (gRun.verdict == kVNone) gRun.verdict = kPass;
        }
    }
    // ---- restore (never after a MAILBOX timeout: the mailbox is not answering; a poll timeout still restores) ----
    // The clocks to restore: every acknowledged raise, plus any clock that now reads below its start value (a regression can hit a clock the step never raised).
    const Decoded zb = read_decoded();
    const uint32_t mask = restore_mask(gRun.raisedMask, b0, zb);
    if (gRun.timedOut && gRun.hardMinSent) {
        // The mailbox stopped answering after a hard-min went out: the clock may be up and no message can restore it.
        r->flags |= N48N_DAL_F_RESTORE_FAILED;
        DAL_LOG("RESTORE NOT ATTEMPTED: the DAL mailbox stopped answering; cold power cycle required");
    } else if (mask != 0u && !gRun.timedOut) {
        {
            const uint32_t savedVerdict = gRun.verdict, savedRc = r->rc, savedMsg = r->fail_msg, savedRefuse = r->refuse;
            bool restoreBad = false;
            uint32_t restoreVerdict = kVNone, done = 0u;
            // Reverse of the raise order first, then any clock below its start that the step never raised.
            uint32_t order[4], n = 0;
            for (uint32_t i = plan.nRaise; i-- > 0u; ) order[n++] = plan.raise[i].clk;
            order[n++] = kClkDispclk; order[n++] = kClkDppclk;
            for (uint32_t k = 0; k < n; k++) {
                const uint32_t clk = order[k];
                if ((mask & (1u << clk)) == 0u || (done & (1u << clk)) != 0u) continue;   // only clocks that were raised or are below their start, once each
                done |= 1u << clk;
                gRun.verdict = kVNone;
                const uint32_t hr = hard_min(clk, kRestoreMhz, false);
                if (hr == 1u) {
                    restoreBad = true;
                    if (restoreVerdict == kVNone) restoreVerdict = gRun.verdict;
                    if (gRun.timedOut) break;
                }
                // hr == 2 (a poll timeout): the readback below decides whether the clock came back.
            }
            // Keep the first failure's numbers; a restore failure only shows when nothing failed before it.
            if (savedRc != 0u) { r->rc = savedRc; r->fail_msg = savedMsg; r->refuse = savedRefuse; }
            gRun.verdict = savedVerdict;
            Decoded z = read_decoded();
            for (uint32_t k = 0; !restoreBad && !restored_ok(b0, z) && k < 100u; k++) { IOSleep(5); z = read_decoded(); }
            fill_after(z, r->khz_restored);
            if (restoreBad || !restored_ok(b0, z)) {
                r->flags |= N48N_DAL_F_RESTORE_FAILED;
                if (gRun.verdict == kPass) gRun.verdict = restoreBad ? (restoreVerdict != kVNone ? restoreVerdict : kRefused) : kRegressed;
                DAL_LOG("RESTORE DID NOT VERIFY (disp %u kHz, dpp %u kHz, start %u / %u): cold power cycle required", z.dispKhz, z.dppKhz, b0.dispKhz, b0.dppKhz);
            } else {
                r->flags |= N48N_DAL_F_RESTORED;
                r->flags |= at_start(b0, z) ? N48N_DAL_F_AT_START : N48N_DAL_F_ABOVE_START;   // back at the start, or a floor still holding it above
            }
        }
    }
}

// VCN48-BEGIN
bool dal_busy() { return __atomic_load_n(&gDalOwner, __ATOMIC_SEQ_CST) == kOwnerDal &&
    (!vcnrtOwnerHeld() || n48vcnrt::reserved()); }
#if 0
// VCN48-END
bool dal_busy() { return __atomic_load_n(&gDalOwner, __ATOMIC_SEQ_CST) == kOwnerDal; }
// VCN48-BEGIN
#endif
// VCN48-END

IOReturn dal_run_step(DeviceContext &dev, uint32_t step, n48n_dal_result *out) {
    if (out == nullptr || step < kE1b || step > kStepLast) return kIOReturnBadArgument;
    memset(out, 0, sizeof(*out));
    out->step = step;
    out->underflow = N48N_DAL_UNDERFLOW_NA;
    out->flags = N48N_DAL_F_UNDERFLOW_UNREAD | N48N_DAL_F_VUPDATE_UNCOUNTED;
    out->level = boot_arg_level();
    // The DAL step and the mode trial refuse each other. Each sets its own flag FIRST (sequentially consistent) and then reads the other's, so at least one of the two sees the other.
    const bool gotBusy = owner_cas(kOwnerIdle, kOwnerDal);   // (owner 2 = a clock hold is up: the step is DENIED busy)
    const bool busy = !gotBusy || n48dcn::modeTrialBusy();
    const uint32_t gated = dal_gated_level();
    const uint32_t deny = pre_gate(native_gate_ok(), gated, step, gDal.e1bOk, gDal.latch.stopped, busy);
    if (deny != kDenyNone) {
        out->verdict = kDenied; out->deny = deny; out->rc = (uint32_t)kIOReturnNotPermitted;
        out->latched = gDal.latch.stopped ? 1u : 0u;
        if (gDal.latch.stopped) out->flags |= N48N_DAL_F_LATCHED;
        if (gDal.e1bOk) out->flags |= N48N_DAL_F_E1B_DONE;
        DAL_LOG("dal-step %u: DENIED (reason %u; boot-arg level %u, gated level %u, latched %d, e1b %d, busy %d)", step, deny, out->level, gated,
                gDal.latch.stopped ? 1 : 0, gDal.e1bOk ? 1 : 0, busy ? 1 : 0);
        if (gotBusy) owner_cas(kOwnerDal, kOwnerIdle);
        return kIOReturnSuccess;
    }
    memset(&gRun, 0, sizeof(gRun));
    gRun.dev = &dev; gRun.r = out;
    if (step == kE1b) gDal.e1bOk = false;         // a failed re-run leaves E1b un-done

    const Decoded b0 = read_decoded();
    fill_before(b0);
    if (!b0.ok) { gRun.verdict = kDenied; out->deny = kDenyBaseline; DAL_LOG("dal-step %u: the clock registers are unreadable", step); }
    else if (step == kE1b) step_e1b(b0);
    else step_raise(step, b0);

    if (gRun.verdict == kVNone) gRun.verdict = kGlitch;   // a path that decided nothing is not a pass
    out->verdict = gRun.verdict;
    gDal.latch = latch_apply(gDal.latch, step, gRun.verdict);
    out->latched = gDal.latch.stopped ? 1u : 0u;
    if (gDal.latch.stopped) out->flags |= N48N_DAL_F_LATCHED;
    if (gDal.e1bOk) out->flags |= N48N_DAL_F_E1B_DONE;
    if (out->dentist_after == 0u) out->dentist_after = RREG32(dev, kRegDentist);
    DAL_LOG("dal-step E%s verdict=%s(%u) rc=0x%x failmsg=0x%x nmsg=%u latched=%u flags=0x%x khz before %u/%u after %u/%u restored %u/%u frames %u..%u dwell %u ms",
            step == kE1b ? "1b" : step == kE2 ? "2" : step == kE3 ? "3" : "4", verdict_name(out->verdict), out->verdict, out->rc, out->fail_msg, out->nmsg,
            out->latched, out->flags, out->khz_before[0], out->khz_before[1], out->khz_after[0], out->khz_after[1], out->khz_restored[0], out->khz_restored[1],
            out->frame_before, out->frame_after, out->dwell_ms);
    owner_cas(kOwnerDal, kOwnerIdle);
    return kIOReturnSuccess;
}

// ---- 0.0.607, P4: the clock hold. The orchestration and every decision are in smu_dal_pure.h (hold_raise / hold_release, driven by the host tests); this is the hardware
// half. Callers: the mode trial's trial thread (raise before the first display write; release after the 60 Hz restore verified), `dcnmode 0` and the kext stop (release after a verified golden restore).
// NEVER the watchdog, never the interrupt handler, never under gMtLock or the scanout lock: it sleeps and waits on the PMFW.
static HoldCtl gHold = { kHsIdle, &gDalOwner, Decoded{}, 0u, { 0u, 0u } };
static DeviceContext *gHoldDev;
static uint32_t hold_io_hard_min(void *, uint32_t clk, uint32_t mhz, bool *acked) {
    *acked = false;
    DalMsg m;
    kern_return_t rc = smu_dal_send(*gHoldDev, kMsgSetHardMinByFreq, param_hardmin(clk, mhz), &m);
    if (rc != kIOReturnSuccess) return (m.refuse == 0u && (rc == kIOReturnTimeout || rc == kIOReturnNoDevice)) ? kHmMailbox : kHmFailed;
    *acked = true;
    const uint64_t t0 = now_us();
    for (;;) {
        rc = smu_dal_send(*gHoldDev, kMsgReturnHardMinStatus, 0u, &m);
        if (rc != kIOReturnSuccess) return (m.refuse == 0u && (rc == kIOReturnTimeout || rc == kIOReturnNoDevice)) ? kHmMailbox : kHmFailed;
        if ((m.arg & (1u << clk)) != 0u) return kHmOk;
        if (now_us() - t0 >= kHardMinPollUs) return kHmPollTimeout;
        IOSleep(1);
    }
}
static bool hold_io_decode(void *, Decoded *d) {
    const DeviceContext &dv = *gHoldDev;
    *d = decode_clocks(RREG32(dv, kRegPllReq), RREG32(dv, kRegDfs0), RREG32(dv, kRegDfs1), RREG32(dv, kRegDentist));
    return true;
}
static void hold_io_sleep(void *, uint32_t ms) { IOSleep(ms); }
static uint64_t hold_io_now(void *) { return now_us(); }
static void hold_io_latch(void *) { gDal.latch = latch_apply(gDal.latch, kE4, kRegressed); }
static void hold_io_log(void *, uint32_t code, uint32_t a, uint32_t b, uint32_t c) {
    switch (code) {
    case kHlRaiseBegin:   DAL_LOG("hold: raise begins (need %u / %u kHz, target %u MHz)", a, b, kHoldMhz); break;
    case kHlHardMin:      DAL_LOG("hold: hard-min clk %u -> code %u acked %u", a, b, c); break;
    case kHlRaised:       DAL_LOG("hold: HELD (DISPCLK %u kHz, DPPCLK %u kHz, %u ms)", a, b, c); break;
    case kHlUnwind:       DAL_LOG("hold: raise failed: unwinding (acked mask %#x, mailbox lost %u)", a, b); break;
    case kHlReleaseBegin: DAL_LOG("hold: release begins (single claim)"); break;
    case kHlReleased:     DAL_LOG("hold: RELEASED (DISPCLK %u kHz, DPPCLK %u kHz, %u ms)", a, b, c); break;
    case kHlStuck:        DAL_LOG("hold: *** STUCK (%s; rc %u): the clocks may stay raised - harmless at 60 Hz; cold power cycle *** (DAL steps latched)", a == 1u ? "the 60 Hz restore did NOT verify: never released" : a == 2u ? "the release did not verify" : "the raise could not be undone", b); break;
    case kHlRefused:      DAL_LOG("hold: refused before any message (pre-check %u)", a); break;
    default: break;
    }
}
static HoldIo hold_io() { return HoldIo{ nullptr, hold_io_hard_min, hold_io_decode, hold_io_sleep, hold_io_now, hold_io_latch, hold_io_log }; }

uint32_t dal_hold_pre() { return hold_pre_check(dal_gated_level(), gDal.e1bOk, gDal.latch.stopped, hold_state_now(gHold), hold_owner_now(gHold)); }
uint32_t dal_hold_state() { return hold_state_now(gHold); }
uint32_t dal_hold_raise(DeviceContext &dev, uint32_t needDispKhz, uint32_t needDppKhz, HoldRep *rep, Decoded *after) {
    HoldRep local;
    HoldRep *r = rep != nullptr ? rep : &local;
    gHoldDev = &dev;
    const HoldIo io = hold_io();
    return hold_raise(io, gHold, *r, dal_gated_level(), gDal.e1bOk, gDal.latch.stopped, needDispKhz, needDppKhz, after);
}
uint32_t dal_hold_release(DeviceContext &dev, bool restoreBad, HoldRep *rep) {
    HoldRep local;
    HoldRep *r = rep != nullptr ? rep : &local;
    gHoldDev = &dev;
    const HoldIo io = hold_io();
    return hold_release(io, gHold, *r, restoreBad);
}

namespace {
struct DpClockIo {
 DeviceContext &dev;uint32_t token;
 static bool owns(void*p,uint32_t t){auto&e=*static_cast<DpClockIo*>(p);return t==e.token&&dal_hdmi_owned(t)&&native_gate_ok()&&dp_memory_capabilities_current();}
 static bool decode(void*p,Decoded*out){
  auto&e=*static_cast<DpClockIo*>(p);if(!owns(p,e.token))return false;
  *out=decode_clocks(RREG32(e.dev,kRegPllReq),RREG32(e.dev,kRegDfs0),RREG32(e.dev,kRegDfs1),RREG32(e.dev,kRegDentist));
  return owns(p,e.token);
 }
 static bool hardmin(void*p,uint32_t mhz,uint64_t end,bool*sent){
  auto&e=*static_cast<DpClockIo*>(p);*sent=false;
  if(!owns(p,e.token)||(mhz!=620&&mhz!=kRestoreMhz)||now_us()>=end)return false;
  SmuSeq sequence;if(!sequence.held||!dp_memory_held(e.token))return false;
  // UCLK policy transport does not select the display-clock mailbox.
  // DCN401 uses DAL hard-min + completion for DISPCLK, even when the
  // retained UCLK floor was set through PPSMC. Keep the existing refusal
  // of manual release for that policy; this change only fixes the raise.
  if(gDpMemory.ppsmc&&mhz!=620)return false;
  DalMsg m{};
  auto rc=dal_send_checked(e.dev,kMsgSetHardMinByFreq,param_hardmin(kClkDispclk,mhz),&m,false,end,e.token);
  *sent=m.refuse==0;
  if(rc!=kIOReturnSuccess)return false;
  const auto statusBegin=now_us();
  if(statusBegin>=end||statusBegin>UINT64_MAX-n48dpclock::kCompletionBudgetUs)return false;
  const auto statusLimit=statusBegin+n48dpclock::kCompletionBudgetUs;
  const auto statusEnd=end<statusLimit?end:statusLimit;
  for(unsigned n=0;n<501;++n){
   if(!owns(p,e.token)||now_us()>=statusEnd)return false;
   rc=dal_send_checked(e.dev,kMsgReturnHardMinStatus,0,&m,false,statusEnd,e.token);
   if(rc!=kIOReturnSuccess)return false;
   if(m.arg&(1u<<kClkDispclk)){
    if(!owns(p,e.token)||now_us()>=statusEnd)return false;
    gDpMemory.receipt=smu_traffic_serial();return true;
   }
   IOSleep(1);
  }return false;
 }
 static uint64_t now(void*){return now_us();}
 static void sleep(void*,uint32_t ms){IOSleep(ms);}
 n48dpclock::Io io(){return {this,owns,decode,hardmin,now,sleep};}
};

}
// CPU-only observer of prerequisites already checked by dp_memory_step.
// ObservedReady is a diagnostic phase, never permission to send NumOfDisplays.
static void dp_observe_memory_preflight(DeviceContext&dev,const n48dpmem::BootTables&bootTables,bool sequenceOwned){
 n48dm::Record observed{};n48dpmem::BootFloor floor{};
 if(!n48dm::snapshot(observed))return;
 const bool validFloor=smu_boot_uclk_receipt(dev,&floor);
 n48dm::Proof proof{};
 proof.scope={reinterpret_cast<uintptr_t>(&dev),__atomic_load_n(&dev.smuMetrics.generation,__ATOMIC_ACQUIRE)};
 proof.displayGeneration=observed.generation;proof.epoch=bootTables.epoch;
 proof.floorEpoch=floor.epoch;proof.floorSerial=floor.serial;proof.serial=smu_traffic_serial();
 proof.sequenceOwned=sequenceOwned;proof.mailboxesIdle=true; // caller's existing response checks
 proof.quarantined=smu_704_boot_blocked()||smu_early_dal_blocked();
 proof.memoryValid=validFloor&&smu_boot_dpm_current(dev,bootTables.epoch);
 n48dm::observe_qualification(proof);
}
static bool dp_memory_step(DeviceContext&dev,uint32_t token,n48dpmem::State*out,uint64_t deadline,bool query){
 // Preserve the caller's already-earned qualification evidence if policy
 // acquisition refuses before it can safely snapshot the global owner.
 if(!out)return false;
 if(!token||!dev.smuOnline||dal_gated_level()!=1||!dal_hdmi_owned(token)||now_us()>=deadline)return false;
 DpClockOperation op(token);if(!op.held)return false;
 SmuSeq sequence;if(!sequence.held)return false;
 *out=gDpMemory;
 if(gDal.latch.stopped||smu_query_probe_owned())return false;
 n48dpmem::BootTables bootTables{};
 const bool useBootTables=query&&smu_boot_dpm_enabled();
 if(query){
  if(gDpMemory.phase!=n48dpmem::Phase::Empty||smu_dp_policy_owned())return false;
  // 686: power notification readiness belongs to the DP transition, never
  // to early SMU table capture. This uses the existing sequence lock and
  // sends no firmware request; a refusal leaves presentation untouched.
  if(useBootTables&&!smu_boot_dpm_prepare_transition(dev)){
   DAL_LOG("DP memory refused before query: power-notifier or early-table readiness; no fallback");
   n48dpmem::fail(*out,n48dpmem::Fault::Table);return false;
  }
  // Copy only the private snapshot produced in this load's early SMU setup.
  // Missing/invalid data refuses before any query or presentation pause.
  if(useBootTables&&!smu_boot_dpm_copy(dev,&bootTables)){
   DAL_LOG("DP memory refused before query: early tables unavailable or invalidated; no fallback");
   n48dpmem::fail(*out,n48dpmem::Fault::Table);return false;
  }
 }else if(gDpMemory.phase!=n48dpmem::Phase::Qualified||
          __atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE)!=token)return false;
 if(!dev.rmmio||dev.rmmioSize<(kPpsmcResp+1ull)*4ull||
    RREG32(dev,kPpsmcResp)!=kRespOk||RREG32(dev,kRegResp)!=kRespOk)return false;
 if(useBootTables)dp_observe_memory_preflight(dev,bootTables,sequence.held);
 struct Env {
  DeviceContext&dev;uint32_t token;
  static bool owns(void*p,uint32_t t){auto&e=*(Env*)p;return e.token==t&&dal_hdmi_owned(t)&&native_gate_ok();}
  static uint64_t serial(void*){return smu_traffic_serial();}
  static uint64_t now(void*){return now_us();}
  static void sleep(void*,uint32_t us){IOSleep((us+999u)/1000u);}
  static bool capabilitiesCurrent(void*p,uint64_t epoch){
   return smu_boot_dpm_current(static_cast<Env*>(p)->dev,epoch);
  }
  static n48dpmem::Reply message(void*p,uint32_t msg,uint32_t arg,uint64_t end){
   auto&e=*(Env*)p;n48dpmem::Reply r;
   if(!owns(p,e.token)||now_us()>=end)return r;
   // Both mailboxes must be idle immediately before every operation.
   if(RREG32(e.dev,kPpsmcResp)!=kRespOk||RREG32(e.dev,kRegResp)!=kRespOk)return r;
   if(gDpMemory.ppsmc){
    const auto now=now_us();bool sent=false;uint32_t value=0;
    const auto rc=smu_dp_ppsmc_send(e.dev,msg,arg,end-now,&value,&sent);
    r.sent=sent;r.ok=rc==kIOReturnSuccess;r.value=value;return r;
   }
   DalMsg m{};gDpMemorySending=true;
   const auto rc=dal_send_checked(e.dev,msg,arg,&m,false,end,e.token,true);
   gDpMemorySending=false;r.sent=m.refuse==0;r.ok=rc==kIOReturnSuccess;r.value=m.arg;return r;
  }
 } env{dev,token};
 const auto&v=dev.ip.version[(int)IPBlock::GC];
 n48dpmem::Io io{&env,Env::owns,Env::serial,Env::message,Env::now,Env::sleep,Env::capabilitiesCurrent};
 if(query){gDpMemoryDev=&dev;__atomic_store_n(&gDpMemoryOwner,token,__ATOMIC_RELEASE);}
 const auto gc=(uint32_t(v.major)<<16)|(uint32_t(v.minor)<<8)|v.rev;
 const bool ok=query?(useBootTables?n48dpmem::qualify_boot_ppsmc(io,gDpMemory,token,gc,bootTables,deadline):
                                  n48dpmem::qualify(io,gDpMemory,token,gc,deadline)):
                     (gDpMemory.ppsmc?n48dpmem::acquire_ppsmc(io,gDpMemory,token,gc,deadline,smu_boot_uclk_floor_mhz()):
                                      n48dpmem::acquire(io,gDpMemory,token,gc,deadline));
 if(useBootTables||gDpMemory.ppsmc){
  uint32_t changed=0,message=0,flags=0,from=0,to=0,ignored=0;
  smu_boot_dpm_power_report(&changed,&message,&flags,&from,&to,&ignored);
  DAL_LOG("DP memory %s (PPSMC): ok=%u phase=%u first=%u sent=%u policy=%u step=%u capabilities-current=%u power-changed=%u message=0x%x notice flags=0x%x from=0x%x to=0x%x ignored=%u boot-floor=%u",
   query?"query":"acquire",(unsigned)ok,(unsigned)gDpMemory.phase,(unsigned)gDpMemory.first,(unsigned)gDpMemory.attempted,
   (unsigned)gDpMemory.policyAttempted,gDpMemory.step,(unsigned)dp_memory_capabilities_current(),changed,message,flags,from,to,ignored,smu_boot_uclk_floor_mhz());
 }
 if(query&&useBootTables)DAL_LOG("DP early-table qualification (PPSMC): ok=%u epoch=%llu boot-serial=%llu live-receipt=%llu phase=%u first=%u sent=%u; no late GetDpm",
  (unsigned)ok,bootTables.epoch,bootTables.serial,gDpMemory.receipt,
  (unsigned)gDpMemory.phase,(unsigned)gDpMemory.first,(unsigned)gDpMemory.attempted);
 *out=gDpMemory;
 if(query&&!gDpMemory.attempted){
  // No packet reached firmware. Preserve the refusal in the caller's report,
  // then release only CPU query state so untouched cancellation stays honest.
  // A sent query (successful or failed) can NEVER take this path.
  gDpMemory={};gDpMemoryDev=nullptr;__atomic_store_n(&gDpMemoryOwner,0u,__ATOMIC_RELEASE);
 }
 return ok;
}
// Private thermal sampler: DpClockOperation -> SmuSeq, never from scan IRQ.
// It may update the traffic receipt only for a complete acknowledged export.
bool dal_dp_thermal_owned(const DeviceContext&dev,uint32_t token){
 return token && gDpMemoryDev==&dev && gDpMemory.token==token && gDpMemory.ppsmc &&
  gDpMemory.capabilityEpoch && n48thermalmodel::uclkFloor(smu_boot_uclk_floor_mhz()) &&
  __atomic_load_n(&gDpClockOperation,__ATOMIC_ACQUIRE)==kDpClockWriter &&
  __atomic_load_n(&gDpClockSendingToken,__ATOMIC_ACQUIRE)==token &&
  __atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE)==token && dal_hdmi_owned(token) &&
  gDpMemory.first==n48dpmem::Fault::None && gDpMemory.phase!=n48dpmem::Phase::Empty &&
  gDpMemory.phase!=n48dpmem::Phase::Failed && dp_memory_capabilities_current() &&
  native_gate_ok() && dal_gated_level()==1 && !gDal.latch.stopped;
}
// (issue #27 diagnostics) the first term of dal_dp_thermal_owned that is false, in its own order; 0 = all hold.
uint32_t dal_dp_thermal_owned_why(const DeviceContext&dev,uint32_t token){
 if(!token)return 1;
 if(gDpMemoryDev!=&dev)return 2;
 if(gDpMemory.token!=token)return 3;
 if(!gDpMemory.ppsmc)return 4;
 if(!gDpMemory.capabilityEpoch)return 5;
 if(!n48thermalmodel::uclkFloor(smu_boot_uclk_floor_mhz()))return 6;
 if(__atomic_load_n(&gDpClockOperation,__ATOMIC_ACQUIRE)!=kDpClockWriter)return 7;
 if(__atomic_load_n(&gDpClockSendingToken,__ATOMIC_ACQUIRE)!=token)return 8;
 if(__atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE)!=token)return 9;
 if(!dal_hdmi_owned(token))return 10;
 if(gDpMemory.first!=n48dpmem::Fault::None)return 11;
 if(gDpMemory.phase==n48dpmem::Phase::Empty||gDpMemory.phase==n48dpmem::Phase::Failed)return 12;
 if(!dp_memory_capabilities_current())return 13;
 if(!native_gate_ok())return 14;
 if(dal_gated_level()!=1)return 15;
 if(gDal.latch.stopped)return 16;
 return 0;
}
uint32_t dal_dp_thermal_token(const DeviceContext&dev){
 const auto token=__atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE);
 return dal_dp_thermal_owned(dev,token)?token:0;
}
// S3 display code runs outside the DAL. The low-level thermal copy requires
// the same clock owner and SMU serialization as an observation, even though
// this path sends no messages and never changes the sample's validity period.
bool dal_dp_wake_thermal_copy(const DeviceContext&dev,uint32_t token,uint64_t issued,n48thermal::State*out){
 if(!out||!token||!issued)return false;
 DpClockOperation operation(token);
 if(!operation.held)return false;
 SmuSeq sequence;
 if(!sequence.held||!dal_dp_thermal_owned(dev,token)||
    gDpMemory.phase!=n48dpmem::Phase::Held||smu_traffic_serial()!=gDpMemory.receipt)return false;
 n48thermal::State snapshot{};
 if(!smu_dp_thermal_copy(dev,token,&snapshot)||snapshot.lastUs!=issued||
    snapshot.samples!=2||snapshot.bootSeeded||snapshot.owner.token!=token)return false;
 *out=snapshot;
 return true;
}
bool dal_dp_thermal_observe(DeviceContext&dev,uint32_t token,n48thermal::State*out,uint64_t end){
 if(!out)return false;
 DpClockOperation operation(token);if(!operation.held)return false;
 SmuSeq sequence;if(!sequence.held||!dal_dp_thermal_owned(dev,token)||
   now_us()>=end||smu_traffic_serial()!=gDpMemory.receipt||
   (gDpMemory.phase!=n48dpmem::Phase::Qualified&&gDpMemory.phase!=n48dpmem::Phase::Held))return false;
 const auto before=smu_traffic_serial();
 const bool ready=smu_dp_thermal_capture(dev,token,out,end);
 const auto after=smu_traffic_serial();
 if(after!=before){
  const uint64_t expected=smu_dp_thermal_boot_seed_age_us()?3u:4u;   // E8: no export message
  if(before>UINT64_MAX-4||after!=before+expected||out->reason==n48thermal::Reason::Transport||
     !dal_dp_thermal_owned(dev,token))return dp_clock_health_fault(n48dpclock::Ownership);
  gDpMemory.receipt=after;
 }
 return ready;
}
// roadmap-4k160 885: a READING under the owner the boot kept (no new owner, no new policy). Refusals send nothing. The receipt
// moves with the three messages like every owned transaction, so the held predicates (serial == receipt) stay true.
static uint32_t gDpThermalMonitorEpoch;   // 886: odd while a reading runs
uint32_t dal_dp_thermal_monitor_epoch(){return __atomic_load_n(&gDpThermalMonitorEpoch,__ATOMIC_SEQ_CST);}
bool dal_dp_thermal_monitor(DeviceContext&dev,n48tmon::Reading*out,uint64_t end,uint64_t*serialOut,uint64_t*receiptOut){
 if(!out)return false;
 *out={};
 auto refuse=[&](n48tmon::Refusal r){out->refusal=static_cast<uint32_t>(r);return false;};
// VCN50-BEGIN
 if(n48vcn50::window()||vcn50Closing())return refuse(n48tmon::Refusal::Busy);
// VCN50-END
 const auto token=__atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE);
 if(!token)return refuse(n48tmon::Refusal::NoOwner);
 // 886: announced BEFORE the lock is taken and withdrawn AFTER it is released (this object is destroyed after `operation` and
 // `sequence`, and the receipt is moved before any destructor runs): every moment in which the scan path's clock check can answer
 // "no" because of this reading lies inside the odd epoch.
 struct Announce{Announce(){__atomic_add_fetch(&gDpThermalMonitorEpoch,1u,__ATOMIC_SEQ_CST);}
                 ~Announce(){__atomic_add_fetch(&gDpThermalMonitorEpoch,1u,__ATOMIC_SEQ_CST);}}announce;
 DpClockOperation operation(token);if(!operation.held)return refuse(n48tmon::Refusal::Busy);
// VCN60-BEGIN
 // Close the check-before-lock race with VCN60 admission (which opens its
 // epoch while holding DpClockRead). Mode 1/off/HDMI retain their old path.
 if(vcn60Active()&&(n48vcn50::window()||vcn50Closing()))return refuse(n48tmon::Refusal::Busy);
// VCN60-END
 SmuSeq sequence;
 if(!sequence.held||!dal_dp_thermal_owned(dev,token)||now_us()>=end||
   (gDpMemory.phase!=n48dpmem::Phase::Qualified&&gDpMemory.phase!=n48dpmem::Phase::Held))return refuse(n48tmon::Refusal::Owner);
 const auto before=smu_traffic_serial();
 if(serialOut)*serialOut=before;
 if(receiptOut)*receiptOut=gDpMemory.receipt;
 if(before!=gDpMemory.receipt)return refuse(n48tmon::Refusal::Interference);
 const bool ok=smu_dp_thermal_monitor(dev,token,out,end);
 const auto after=smu_traffic_serial();
 if(after!=before){
  if(!n48tmon::serial_ok(before,after,true)||out->refusal==static_cast<uint32_t>(n48tmon::Refusal::Transport)||
     !dal_dp_thermal_owned(dev,token))return dp_clock_health_fault(n48dpclock::Ownership);
  gDpMemory.receipt=after;
 }
 return ok;
}
// 0.1.199: one change of the undervolt / power limit / fan curve under the kept DisplayPort owner: the reading's bracket above, message for
// message (announced epoch, clock operation, mailbox lock, receipt moved by exactly the messages that were answered).
bool dal_dp_tune_live(DeviceContext&dev,const n48captureboot::ReadTicket&ticket,const n48tunelive::Want&want,n48tunelive::Report&r){
 r=n48tunelive::Report{};r.outcome=n48tunelive::Outcome::Busy;r.why=n48tunelive::Why::Owner;
 if(n48vcn50::window()||vcn50Closing())return false;
 const auto token=__atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE);
 if(!token)return false;
 struct Announce{Announce(){__atomic_add_fetch(&gDpThermalMonitorEpoch,1u,__ATOMIC_SEQ_CST);}
                 ~Announce(){__atomic_add_fetch(&gDpThermalMonitorEpoch,1u,__ATOMIC_SEQ_CST);}}announce;
 DpClockOperation operation(token);if(!operation.held)return false;
 if(vcn60Active()&&(n48vcn50::window()||vcn50Closing()))return false;
 SmuSeq sequence;
 if(!sequence.held||!dal_dp_thermal_owned(dev,token)||
   (gDpMemory.phase!=n48dpmem::Phase::Qualified&&gDpMemory.phase!=n48dpmem::Phase::Held))return false;
 const auto before=smu_traffic_serial();
 if(before!=gDpMemory.receipt)return false;
 smu_tune_live_locked(dev,ticket,token,want,r);
 const auto after=smu_traffic_serial();
 if(after!=before){
  if(r.outcome==n48tunelive::Outcome::Fault||after<before||after-before!=r.messages||!dal_dp_thermal_owned(dev,token))return dp_clock_health_fault(n48dpclock::Ownership);
  gDpMemory.receipt=after;
 }
 return true;
}
bool dal_dp_thermal_channels(const DeviceContext&dev,uint32_t token,uint32_t*out,uint64_t end){
 if(!out||!smu_dp_thermal_channel_query_owned(dev,token))return false;
 DalMsg message{};
 if(dal_send_checked(dev,0x1cu,0,&message,false,end,token)!=kIOReturnSuccess||
    message.resp!=1||!smu_dp_thermal_channel_query_owned(dev,token))return false;
 *out=message.arg;return true;
}
bool dal_dp_memory_qualify(DeviceContext&dev,uint32_t token,n48dpmem::State*out,uint64_t deadline){
 return dp_memory_step(dev,token,out,deadline,true);
}
bool dal_dp_memory_acquire(DeviceContext&dev,uint32_t token,n48dpmem::State*out,uint64_t deadline){
 return dp_memory_step(dev,token,out,deadline,false);
}
// 689: the floor is held from before preflight until the clock step. CPU
// only: owner, lease, current capabilities and no PPSMC/DAL traffic since.
bool dal_dp_memory_held_ready(uint32_t token){
 DpClockRead read;if(!read.held)return false;
 return token&&dp_memory_capabilities_current()&&gDpMemory.token==token&&
  gDpMemory.phase==n48dpmem::Phase::Held&&gDpMemory.first==n48dpmem::Fault::None&&
  __atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE)==token&&dal_hdmi_owned(token)&&
  smu_traffic_serial()==gDpMemory.receipt;
}
// (S3 resume) the memory hold, its owner and the fixed DCF policy of round 1 described the SMU before the sleep. The firmware
// lost them in S3 and the resume ladder's traffic invalidated every receipt (fault Interference, sticky): a later round can never
// adopt them (round status kPolicyHeld). Back to the empty state of a fresh boot, so that s3PolicyReacquire can run the boot round's
// own sequence (qualify, acquire, two thermal samples, pin DCF) on the new SMU epoch. Called once, at the end of a successful resume.
void smu_s3_dp_policy_reset(){
 DAL_LOG("s3resume: DP policy reset: memory phase %u first %u token %u owner %u, fixed policy phase %u, clock health fault %u -> empty",
  (unsigned)gDpMemory.phase,(unsigned)gDpMemory.first,gDpMemory.token,__atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE),
  (unsigned)gDpFixedPolicy.phase,__atomic_load_n(&gDpClockHealthFault,__ATOMIC_ACQUIRE));
 gDpMemory={};gDpMemoryDev=nullptr;__atomic_store_n(&gDpMemoryOwner,0u,__ATOMIC_RELEASE);
 gDpFixedPolicy={};__atomic_store_n(&gDpClockHealthFault,0u,__ATOMIC_RELEASE);
}
bool dal_dp_memory_ready(uint32_t token){
 DpClockRead read;if(!read.held)return false;
 return token&&dp_memory_capabilities_current()&&gDpMemory.token==token&&gDpMemory.phase==n48dpmem::Phase::Qualified&&
  gDpMemory.first==n48dpmem::Fault::None&&!gDpMemory.policyAttempted&&
  __atomic_load_n(&gDpMemoryOwner,__ATOMIC_ACQUIRE)==token&&dal_hdmi_owned(token)&&
  now_us()<gDpMemory.qualifiedUntil&&smu_traffic_serial()==gDpMemory.receipt;
}
n48dpclock::Qualification dal_dp_clock_preflight(DeviceContext&dev,uint32_t token){
 if(!token||!dal_hdmi_owned(token))return n48dpclock::NoOwner;
 DpClockOperation op(token);if(!op.held)return n48dpclock::NoOwner;
 DpClockIo env{dev,token};Decoded current{};
 if(!env.decode(&env,&current)||n48dispstep::start_check(current)!=n48dispstep::kSrOk)return n48dpclock::BadStartClock;
 // Same CLK0 VCO as the decoded display slices. The fixed plan uses720MHz
 // DPREFCLK and DCFCLK (DID25), not merely the old237.88MHz bandwidth floor.
 if(RREG32(dev,0x16e6fu)!=25u)return n48dpclock::BadReferenceClock;
 if(RREG32(dev,0x16e72u)!=25u)return n48dpclock::BadDcfClock;
 if(!env.owns(&env,token))return n48dpclock::NoOwner;
 // Only this boot's acknowledged, still-owned memory policy qualifies.
 return dp_memory_held(token)&&dp_clock_tables(token)?n48dpclock::Ready:n48dpclock::MemoryPolicyMissing;
}
uint32_t dal_dp_clock_raise(DeviceContext&dev,uint32_t token,bool qualified,n48dpclock::Report*out,uint64_t deadline){
 n48dpclock::Report local{};auto&r=out?*out:local;r={};
 if(!qualified||__atomic_load_n(&gDpClockHealthFault,__ATOMIC_ACQUIRE)||now_us()>=deadline||dal_dp_clock_preflight(dev,token)!=n48dpclock::Ready)return n48dpclock::Refused;
 DpClockOperation op(token);if(!op.held)return n48dpclock::Refused;
 gDpClockDev=&dev;
 DpClockIo env{dev,token};
 const bool fresh=dp_memory_held(token)&&dp_clock_tables(token);
 const auto max6=fresh?gDpMemory.disp.mhz[gDpMemory.disp.count-1]:0u;
 const auto max7=fresh?gDpMemory.dpp.mhz[gDpMemory.dpp.count-1]:0u;
 (void)max6;(void)max7;
 // DisplayID 4K120 at the live 600 MHz: hold, never request (n48dpclock::hold_live).
 return n48dpclock::hold_live(env.io(),gDpClock,r,token,fresh&&!gDal.latch.stopped,deadline);
}
uint32_t dal_dp_clock_manual_release(DeviceContext&dev,uint32_t token,bool verified60,n48dpclock::Report*out){
 return dal_dp_clock_manual_release_until(dev,token,verified60,out,UINT64_MAX);
}
uint32_t dal_dp_clock_manual_release_until(DeviceContext&dev,uint32_t token,bool verified60,n48dpclock::Report*out,uint64_t deadline){
 n48dpclock::Report local{};auto&r=out?*out:local;r={};
 if(!dal_hdmi_owned(token))return n48dpclock::Refused;
 DpClockOperation op(token);if(!op.held)return n48dpclock::Refused;
 DpClockIo env{dev,token};return n48dpclock::manual_release_until(env.io(),gDpClock,r,token,verified60,deadline);
}
namespace {
static bool dp_shared_clock_applies(uint32_t token);
static bool dp_shared_clock_verify_held();
}
bool dal_dp_clock_held(uint32_t token){
// VCN50-BEGIN
 if(n48vcn50::window())return vcn50ClockHeld(token);
// VCN50-END
 DpClockRead read;if(!read.held)return false;
 if(dp_shared_clock_applies(token))return dp_shared_clock_verify_held();
 if(!gDpClockDev||__atomic_load_n(&gDpClockHealthFault,__ATOMIC_ACQUIRE))return false;
 if(!token||gDpClock.token!=token||!(gDpClock.attempted||gDpClock.live)||gDpClock.state!=n48dpclock::Held)return false;
 // Shared readers do not mutate either controller. A true fault has one
 // atomic sticky record, checked again before declaring this sample healthy.
 if(gDpMemory.phase!=n48dpmem::Phase::Held||gDpMemory.first!=n48dpmem::Fault::None||
    gDpMemory.token!=token||!dal_hdmi_owned(token)||!dp_memory_capabilities_current()||smu_traffic_serial()!=gDpMemory.receipt)
  return dp_clock_health_fault(n48dpclock::Ownership);
 DpClockIo env{*gDpClockDev,token};
 auto control=gDpClock;
 if(!n48dpclock::verify_held(env.io(),control,token))
  return dp_clock_health_fault(control.first==n48dpclock::Ok?n48dpclock::Readback:control.first);
 if(RREG32(*gDpClockDev,0x16e6fu)!=25u||RREG32(*gDpClockDev,0x16e72u)!=25u){
  return dp_clock_health_fault(n48dpclock::Readback);
 }
 if(!env.owns(&env,token)){
  return dp_clock_health_fault(n48dpclock::Ownership);
 }
 return __atomic_load_n(&gDpClockHealthFault,__ATOMIC_ACQUIRE)==0u;
}
#include "smu_late_dal.inc"
#include "smu_dp_shared_clock.inc"
#include "smu_dp_fixed_policy.inc"
// VCN50-BEGIN
#include "vcn50_dal.inc"
// VCN50-END
}  // namespace amdgpu
// VCN50-BEGIN
namespace n48vcn50 {
uint32_t epoch(){return amdgpu::vcn50Epoch();}
uint32_t token(){return amdgpu::vcn50Token();}
bool window(){return mode2()&&(epoch()&1u);}
}
// VCN50-END
