// VCN45-BEGIN
#pragma once
#include "vcn_runtime.h"
#include "vcn_runtime45_pure.h"
namespace amdgpu {struct VRAMAllocation;}
namespace n48vcnrt {
Code allocate(amdgpu::BringupContext&,amdgpu::VRAMAllocation*);
Code gartReserve(amdgpu::BringupContext&,uint64_t bytes,uint64_t*offset); // REVIEW 936
Code resources(amdgpu::BringupContext&,Report&);
Code prepare(amdgpu::BringupContext&,const uint8_t*,size_t,Report&,bool keepWorkspace=false/* 10 Dec: a restart under kept sessions */);
Code test(amdgpu::BringupContext&,bool,Report&);
bool retained();
void publish45(IOService&,Report&,uint64_t*);
}
// VCN45-END
