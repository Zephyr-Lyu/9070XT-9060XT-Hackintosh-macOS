#pragma once
#include <stddef.h>
#include <stdint.h>
class IOService;
namespace amdgpu { struct DeviceContext; struct PSPContext; struct BringupContext; }
namespace n48vcn {
void runStages(IOService &, unsigned stage, const uint8_t *discovery, size_t bytes,
               amdgpu::DeviceContext *, amdgpu::PSPContext *, bool displayEstablished,
               amdgpu::BringupContext *ctx=nullptr);   // 912: stage 3 needs the VRAM allocator and GB_ADDR_CONFIG
}
