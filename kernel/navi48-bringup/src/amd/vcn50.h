// VCN50-BEGIN
#pragma once
// VCN60-BEGIN
#include "vcn60_pure.h"
#include "vcn_hint_pure.h"   // REVIEW 960
// VCN60-END
#include "vcn_runtime.h"
#include "vcn50_pure.h"
// VCN55-BEGIN
#include "vcn55_pure.h"
// VCN55-END
// VCN56-BEGIN
#include "vcn56_pure.h"
// VCN56-END
namespace n48vcn50 {
// VCN55-BEGIN
uint32_t replyFlags(); // atomic core runtime flags, including early native refusals
// VCN55-END
struct Evidence {
// VCN57-BEGIN
 uint32_t entryDid57,landedDid57,heldDid57;
 uint64_t clockReceipt57;
// VCN57-END
// VCN60-BEGIN
 uint32_t predicate60,raw60,lastPredicate60,lastRaw60,strictPredicate60,strictRaw60,rechecks60,outcome60;
// VCN60-END
 uint32_t token,epoch,generation,event,reason,sent,response,flags;
 uint64_t timeUs,requestUs,capabilityEpoch,receiptBefore,serialBefore,receiptAfter,serialAfter;
// VCN56-BEGIN
 uint32_t steadyDid,steadyKHz,powerCycleProven;
// VCN56-END
 uint32_t did,khz,odm0,odm2,frames0,frames2,elapsedUs;
// VCN55-BEGIN
 uint32_t layout,secondaryPipe,secondaryToken,secondaryGeneration,secondarySession,frames1;
// VCN55-END
};
bool mode2();void latchMode(uint32_t);
uint32_t epoch();uint32_t token();bool window();
void requestFault(uint32_t);bool requested();
bool pspEnter();void pspExit();
bool fenceExpired();bool flightBegin();void flightEnd();
bool cancelled(); // service cancellation, never mailbox IO
void publish(IOService&,const Evidence&);
}
namespace amdgpu {
// VCN57-BEGIN
void vcn57Evidence(n48vcn50::Evidence&);
// VCN57-END
// VCN60-BEGIN
// VCN60-BEGIN
// VCN60-BEGIN
// VCN60-BEGIN
void vcn60CancelUnsent(uint32_t,uint32_t);
// VCN60-END
void vcn60Released();
// VCN60-END
bool vcn60Drained();bool vcn60Close();
// VCN60-END
bool vcn60Active();void vcn60Reset();bool vcn60NoSend();bool vcn60Pending();bool vcn60Aborting();
void vcn60Recheck();bool vcn60Abandon();void vcn60Stop();
bool vcn60Defer(uint32_t,uint32_t);void vcn60Evidence(n48vcn50::Evidence&);
bool vcn60Identity(n48vcn60::Failure&);
// VCN60-END
void vcn50RecordFault();bool vcn50Closing();
bool vcn50OwnerHeld();
bool vcn50Prepare(DeviceContext&,uint32_t,uint32_t,uint64_t);
bool vcn50ClockHeld(uint32_t);
bool vcn50Owned(const DeviceContext&);
bool vcn50Close();
n48vcnrt::Code vcn50Power(const DeviceContext&,bool,n48vcn50::Evidence&);
n48vcnrt::Code vcn50Transport(const DeviceContext&,bool,uint32_t&,uint32_t&);
// REVIEW 960: the power hints of the VCN power transaction (vcn_hint_pure.h; vcn50_smu.inc). Set: the request list (an entry that
// fails its check is no request); they take effect at the NEXT power-up. Describe: the request and the firmware's last answers.
void vcn50HintSet(const uint32_t*words,unsigned count);   // 0.0.961: a list of up to n48vhint::kMaxHints entries
void vcn50HintDescribe(char*,size_t);
}
namespace n48dcn {
// VCN55-BEGIN
// VCN60-BEGIN
bool vcn60Pipe1Generation(uint32_t);
bool vcn60Candidate();bool vcn60DisplayOwned(uint32_t,n48vcn60::Failure&);
bool vcn60RegistersHeld(uint32_t,n48vcn60::Failure&);void vcn60Health();
// VCN60-END
bool vcn55Pipe1Retained();
bool vcn55Pipe1Settled();uint32_t vcn55ParkedBits();uint32_t vcn50RefuseInfo();   // v5 (vcn55_dcn.inc / vcn50_dcn.inc)
bool vcn55RegistersHeld(uint32_t reference);
uint32_t vcn55Layout();
// VCN55-END
bool vcn50Candidate();
n48vcnrt::Code vcn50DisplayAcquire(uint32_t&,uint32_t&,uint64_t&);
void vcn50DisplayRelease();
bool vcn50DisplayOwned(uint32_t);
bool vcn50Sample(n48vcn50::Evidence&,bool);
// VCNYIELD-BEGIN (hot-plug design, hotplug-hp1.md section 13): vcnHoldsDisplay() = a VCN power bracket holds the display owner
// right now; vcnDisplayYield(true) asks the VCN to end its bracket through its ordinary power-down path (the DCLK / DF hints are
// taken back there) even with video sessions open, and refuses new brackets while on; vcnDisplayYield(false) allows them again
// (the first DECODE afterwards powers up and replays its session). The VCN side also lets a forgotten yield expire after 15 s.
bool vcnHoldsDisplay();void vcnDisplayYield(bool on);
// VCNYIELD-END
}
// VCN50-END
