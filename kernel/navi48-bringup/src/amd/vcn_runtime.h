#pragma once
#include "vcn_runtime_pure.h"
// VCN45-BEGIN
#include "psp_owner.h"
// VCN45-END
#include <stddef.h>
class IOService;
namespace amdgpu { struct DeviceContext; struct BringupContext; }
namespace n48vcnrt {
void latch(bool);
bool enabled();
// VCN48-BEGIN
// reserved(): display transition only. powerReserved(): persistent SMU owner.
bool powerReserved();
// REVIEW 934-BEGIN
// REVIEW 934: the reservation made by the mode-2 kept-owner bracket (blocked == 2). The held display owner made it in its own
// transaction; its own health checks must not read it as a foreign SMU owner (932 / 933 froze the desktop on exactly that).
bool keptOwnerReservation();
// REVIEW 934-END
// VCN48-END
bool reserved();
bool close();
void yieldSet(bool on);   // VCNYIELD (vcn_runtime.cpp)
void yieldWait(uint32_t op);   // VCNYIELD v3 (vcn_service_runtime.inc): a call that meets a display change waits, no lock held
void control(IOService &, amdgpu::BringupContext &, const uint8_t *,size_t,uint64_t,uint64_t *);
}
namespace n48dcn {
n48vcnrt::Code vcnrtDisplayAcquire();
// VCN48-BEGIN
bool vcnrtDisplayHeld();
// VCN48-END
void vcnrtDisplayRelease();
n48vcnrt::Code vcnrtDisplaySample(n48vcnrt::Snapshot &,bool);
void vcnrtPstateTrial(uint32_t bits);            // 0.1.104 (vcn_runtime_dcn.inc): NVRAM navi48-n44vcn
uint32_t vcnrtPstateBegin();
void vcnrtPstateEnd(uint32_t token);
void vcnrtPstateReport(char *out,size_t n);
}
namespace amdgpu {
bool vcnrtOwnerAcquire();
void vcnrtOwnerRelease();
bool vcnrtOwnerHeld();
n48vcnrt::Code vcnrtSend(const DeviceContext &,bool,uint32_t &,uint32_t &);
void vcnrtSendLast(uint32_t &msg,uint32_t &resp,uint32_t &us);   // 0.1.102
}
