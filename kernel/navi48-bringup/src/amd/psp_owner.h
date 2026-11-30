// VCN45-BEGIN
#pragma once
#include "psp_owner_pure.h"
#include <mach/kern_return.h>
namespace amdgpu {struct DeviceContext;struct PSPContext;}
namespace n48psp {
bool enabled();
bool acquire(bool runtime=false);
void release();
bool held();
bool poisoned();
void poison();
bool allowOuter(Outer);
struct Guard {
 bool active,held;
 explicit Guard(bool runtime=false):active(enabled()),held(!active||acquire(runtime)){}
 ~Guard(){if(active&&held)release();}
 Guard(const Guard&)=delete;Guard&operator=(const Guard&)=delete;
};
// Use around mailbox protocols outside GPCOM. Arm immediately before IO;
// any failure exit after arming poisons the shared owner, including at boot.
struct Completion {
 bool pending=false;
 ~Completion(){if(pending)poison();}
};
Evidence evidence(); // only while held; returns zero otherwise
kern_return_t submit(amdgpu::DeviceContext&,amdgpu::PSPContext&,const void*,uint32_t,uint32_t*);
}
// VCN45-END
