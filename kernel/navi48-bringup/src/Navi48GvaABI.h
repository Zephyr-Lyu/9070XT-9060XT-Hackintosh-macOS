// VTGVA-BEGIN (whole file)
// Navi48 VideoToolbox step 1: accel action 112 publishes / removes the three AppleGVA discovery properties on Navi48Accelerator
// (IOGVACodec, IODVDBundleName, IOVARendererID: read directly on the Metal device's accelerator service by AppleGVA, which then
// dlopens /Library/GPUBundles/<IODVDBundleName>.bundle). Registry properties only: no register, no SMU, no VCN, no display IO.
// Publishing needs NVRAM navi48-gva=1 (latched at start); removing is always allowed. Pure decision, host-testable.
#pragma once
#include <stdint.h>
namespace n48gva {
constexpr uint32_t Action = 112u;
constexpr uint32_t kRendererId = 0x01020002u;   // AppleGVA's accepted AMD family (0x01020000 / 2 / 4)
enum : uint32_t { OpStatus = 0u, OpPublish = 1u, OpRemove = 2u };
enum : uint32_t { RcOk = 0u, RcOff = 1u, RcBadOp = 2u, RcNoService = 3u };
static inline uint32_t decide(bool latched, uint32_t op) {
	if (op > OpRemove) return RcBadOp;
	if (op == OpPublish && !latched) return RcOff;
	return RcOk;
}
}
// VTGVA-END
